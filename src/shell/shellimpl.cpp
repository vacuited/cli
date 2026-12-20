#include <qdeadlinetimer.h>
#include <qdir.h>
#include <qfile.h>
#include <qfileinfo.h>
#include <qjsonarray.h>
#include <qjsondocument.h>
#include <qjsonobject.h>
#include <qmap.h>
#include <qprocess.h>
#include <qstandardpaths.h>
#include <qtextstream.h>
#include <qthread.h>

#include <sys/types.h>

#include <csignal> // IWYU pragma: keep (for ::kill)
#include <limits>
#include <optional>
#include <utility>

#include "common/error.hpp"
#include "common/output.hpp"
#include "shell.hpp"

namespace caelestia::cli::shell {

using Qt::StringLiterals::operator""_s;

namespace {

constexpr int k_exitTimeoutMs = 3000;
constexpr int k_killTimeoutMs = 2000;
constexpr int k_pollIntervalMs = 100;

QStringList qsArgs(const QStringList& args) {
    return QStringList{ u"-c"_s, u"caelestia"_s } + args;
}

int run(const QStringList& args, const parser::Context& context) {
    const auto exit = QProcess::execute(u"qs"_s, qsArgs(args));
    if (exit < 0)
        return common::printError(u"Failed to run qs"_s, context.json);
    return exit;
}

std::optional<QList<pid_t>> instancePids(const parser::Context& context) {
    QProcess proc;
    proc.start(u"qs"_s, qsArgs({ u"list"_s, u"-j"_s }), QIODevice::ReadOnly);
    if (!proc.waitForFinished(-1)) {
        common::printError(u"Failed to list shell instances: %1"_s.arg(proc.errorString()), context.json);
        return std::nullopt;
    }

    const auto out = proc.readAllStandardOutput().trimmed();
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        const auto err = proc.readAllStandardError().trimmed();
        common::printError(
            u"Failed to list shell instances: %1"_s.arg(QString::fromUtf8(err.isEmpty() ? out : err)), context.json);
        return std::nullopt;
    }

    // qs prints a plain text notice instead of JSON when there are no instances
    if (out.startsWith("No running instances"))
        return QList<pid_t>{};

    const auto parseError = [&] {
        common::printError(u"Failed to parse shell instance list: %1"_s.arg(QString::fromUtf8(out)), context.json);
        return std::nullopt;
    };

    QJsonParseError jsonError;
    const auto doc = QJsonDocument::fromJson(out, &jsonError);
    if (jsonError.error != QJsonParseError::NoError || !doc.isArray())
        return parseError();

    QList<pid_t> pids;
    const auto instances = doc.array();
    for (const auto& instance : instances) {
        const auto pid = instance.toObject().value(u"pid").toInteger();
        // 0 and negative pids address process groups when signalled
        if (pid <= 0 || pid > std::numeric_limits<pid_t>::max())
            return parseError();
        pids << static_cast<pid_t>(pid);
    }
    return pids;
}

std::optional<QList<pid_t>> remainingAfter(int timeoutMs, const parser::Context& context) {
    const QDeadlineTimer deadline(timeoutMs);
    while (true) {
        auto pids = instancePids(context);
        if (!pids || pids->isEmpty() || deadline.hasExpired())
            return pids;

        QThread::msleep(k_pollIntervalMs);
    }
}

std::optional<QString> findCaelestiaQmlDir() {
    QStringList candidates;
    for (const char* envKey : { "QML_IMPORT_PATH", "QML2_IMPORT_PATH" }) {
        const auto raw = qEnvironmentVariable(envKey);
        for (const auto& part : raw.split(u':', Qt::SkipEmptyParts))
            candidates << part;
    }
    candidates << u"/usr/lib/qt6/qml"_s << u"/usr/lib64/qt6/qml"_s;

    for (const auto& base : std::as_const(candidates)) {
        const auto dir = base + u"/Caelestia"_s;
        if (QFileInfo::exists(dir + u"/qmldir"_s))
            return dir;
    }

    const QStringList probes = { u"qtpaths6"_s, u"qtpaths-qt6"_s, u"/usr/lib/qt6/bin/qtpaths6"_s,
        u"/usr/lib64/qt6/bin/qtpaths6"_s };
    for (const auto& probe : probes) {
        const auto exe = probe.contains(u'/') ? (QFileInfo(probe).isExecutable() ? probe : QString{})
                                              : QStandardPaths::findExecutable(probe);
        if (exe.isEmpty())
            continue;
        QProcess proc;
        proc.start(exe, { u"--query"_s, u"QT_INSTALL_QML"_s }, QIODevice::ReadOnly);
        if (proc.waitForFinished(3000) && proc.exitCode() == 0) {
            const auto out = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
            const auto dir = out + u"/Caelestia"_s;
            if (!out.isEmpty() && QFileInfo::exists(dir + u"/qmldir"_s))
                return dir;
        }
        break;
    }

    return std::nullopt;
}

void preflightCheck() {
    const auto cfgDir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (cfgDir.isEmpty())
        return;

    const auto qsRoot = cfgDir + u"/quickshell"_s;
    const auto rootQml = qsRoot + u"/shell.qml"_s;
    if (QFileInfo::exists(rootQml) || QFileInfo(rootQml).isSymLink()) {
        common::output::warn(
            u"Found %1; Quickshell treats root shell.qml as default and ignores 'quickshell/caelestia'."_s.arg(
                rootQml));
    }

    const auto qsDir = qsRoot + u"/caelestia"_s;
    if (!QFileInfo::exists(qsDir))
        return;

    bool isVacuitedQml = QFileInfo::exists(qsDir + u"/services/Skwd.qml"_s);
    if (!isVacuitedQml) {
        QFile shellQml(qsDir + u"/shell.qml"_s);
        if (shellQml.open(QIODevice::ReadOnly | QIODevice::Text))
            isVacuitedQml = shellQml.readAll().contains("vacuited/shell");
    }
    if (!isVacuitedQml)
        return;

    const auto pluginDir = findCaelestiaQmlDir();
    if (!pluginDir) {
        common::output::warn(
            u"Caelestia C++ QML plugin not found. Re-run ./install.sh from your vacuited/shell repo."_s);
        return;
    }

    if (!QFileInfo::exists(*pluginDir + u"/.vacuited-plugin"_s) &&
        !QFileInfo::exists(*pluginDir + u"/Images/qmldir"_s)) {
        common::output::warn(
            u"Plugin mismatch (split-brain): %1 has vacuited-shell QML, but %2 appears to be upstream caelestia-shell. "
            "Re-run vacuited/shell ./install.sh to rebuild the plugin, or remove %1 to use upstream."_s.arg(
                qsDir, *pluginDir));
        return;
    }

    const auto lddBin = QStandardPaths::findExecutable(u"ldd"_s);
    if (lddBin.isEmpty())
        return;

    QStringList sos;
    const QStringList subdirs = { *pluginDir + u"/lib"_s };
    for (const auto& sub : subdirs) {
        const auto entries = QDir(sub).entryInfoList({ u"*.so"_s }, QDir::Files, QDir::Name);
        for (const auto& entry : entries)
            sos << entry.absoluteFilePath();
    }
    const auto nestedDirs = QDir(*pluginDir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const auto& nd : nestedDirs) {
        if (nd.fileName() == u"lib"_s)
            continue;
        const auto entries = QDir(nd.absoluteFilePath()).entryInfoList({ u"*.so"_s }, QDir::Files, QDir::Name);
        for (const auto& entry : entries)
            sos << entry.absoluteFilePath();
    }
    if (sos.isEmpty())
        return;

    QProcess proc;
    proc.start(lddBin, sos, QIODevice::ReadOnly);
    if (!proc.waitForFinished(5000))
        return;

    QMap<QString, QStringList> coreMissing;
    QStringList qsMissing;
    QString currentSo = sos.size() == 1 ? QFileInfo(sos.first()).fileName() : QString{};

    const auto lines = QString::fromUtf8(proc.readAllStandardOutput()).split(u'\n');
    for (const auto& line : lines) {
        const auto stripped = line.trimmed();
        if (stripped.endsWith(u':') && stripped.startsWith(u'/')) {
            currentSo = QFileInfo(stripped.chopped(1)).fileName();
            continue;
        }
        if (stripped.contains(u"=> not found"_s)) {
            const auto soname = stripped.section(u"=>"_s, 0, 0).trimmed();
            if (currentSo.contains(u"quickshare"_s, Qt::CaseInsensitive)) {
                if (!qsMissing.contains(soname))
                    qsMissing << soname;
            } else {
                const auto key = currentSo.isEmpty() ? u"plugin"_s : currentSo;
                if (!coreMissing[key].contains(soname))
                    coreMissing[key] << soname;
            }
        }
    }

    if (!coreMissing.isEmpty()) {
        QStringList parts;
        bool needLibcava = false;
        for (auto it = coreMissing.cbegin(); it != coreMissing.cend(); ++it) {
            parts << u"%1: %2"_s.arg(it.key(), it.value().join(u", "_s));
            for (const auto& lib : it.value()) {
                if (lib.contains(u"libcava"_s) || lib.contains(u"libsndio"_s))
                    needLibcava = true;
            }
        }
        const auto hint = needLibcava
                              ? u"Rebuild libcava first (e.g. 'paru -S --rebuild libcava'), then re-run vacuited/shell ./install.sh."_s
                              : u"Re-run ./install.sh from your vacuited/shell repo to rebuild the plugin."_s;
        common::output::warn(
            u"Missing shared library dependency in Caelestia plugin (%1). %2"_s.arg(parts.join(u"; "_s), hint));
    }

    if (!qsMissing.isEmpty()) {
        common::output::warn(
            u"Optional Quick Share plugin missing %1; Quick Share will stay disabled until vacuited/shell ./install.sh is re-run."_s
                .arg(qsMissing.join(u", "_s)));
    }
}

void injectShellEnv() {
    QString hwDecoder = u"none"_s;
    const auto cacheDir = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    if (!cacheDir.isEmpty()) {
        QFile file(cacheDir + u"/caelestia/hwDecoder.txt"_s);
        if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const auto raw = QString::fromUtf8(file.readAll()).trimmed().toLower();
            if (!raw.isEmpty())
                hwDecoder = raw;
        }
    }

    QString ffmpegTypes;
    if (hwDecoder == u"none"_s)
        ffmpegTypes = u","_s;
    else if (hwDecoder == u"auto"_s)
        ffmpegTypes = u"vaapi,cuda,vdpau,vulkan,drm"_s;
    else
        ffmpegTypes = hwDecoder;

    if (!qEnvironmentVariableIsSet("QT_FFMPEG_DECODING_HW_DEVICE_TYPES"))
        qputenv("QT_FFMPEG_DECODING_HW_DEVICE_TYPES", ffmpegTypes.toUtf8());
    if (!qEnvironmentVariableIsSet("DISABLE_MANGOHUD"))
        qputenv("DISABLE_MANGOHUD", "1");
    if (!qEnvironmentVariableIsSet("MALLOC_CONF"))
        qputenv("MALLOC_CONF", "narenas:4,background_thread:true,dirty_decay_ms:2000,muzzy_decay_ms:0,thp:never");
}

} // namespace

int start(const StartArgs& args, const parser::Context& context) {
    preflightCheck();
    injectShellEnv();

    QStringList qs{ u"-n"_s };
    if (args.logRules)
        qs << u"--log-rules"_s << *args.logRules;

    if (args.daemon)
        qs << u"-d"_s;
    return run(qs, context);
}

int restart(const StartArgs& args, const parser::Context& context) {
    // qs -n silently skips the launch while an old instance is still alive
    if (const auto exit = stop(context); exit != 0)
        return exit;
    return start(args, context);
}

int stop(const parser::Context& context) {
    const auto pids = instancePids(context);
    if (!pids)
        return 1;

    // Without --pid, qs kill only kills one instance
    for (const auto pid : *pids) {
        QProcess kill;
        kill.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        kill.setStandardOutputFile(QProcess::nullDevice());
        kill.start(u"qs"_s, qsArgs({ u"kill"_s, u"--pid"_s, QString::number(pid) }));
        kill.waitForFinished(-1);
    }

    auto remaining = remainingAfter(k_exitTimeoutMs, context);
    if (!remaining)
        return 1;
    if (remaining->isEmpty())
        return 0;

    QTextStream(stderr) << u"Shell did not exit gracefully, killing\n"_s;
    for (const auto pid : std::as_const(*remaining))
        ::kill(pid, SIGKILL);

    remaining = remainingAfter(k_killTimeoutMs, context);
    if (!remaining)
        return 1;
    if (!remaining->isEmpty())
        return common::printError(u"An instance of the shell is still running"_s, context.json);
    return 0;
}

int log(const LogArgs& args, const parser::Context& context) {
    QStringList qs{ u"log"_s };
    if (args.logRules)
        qs << u"-r"_s << *args.logRules;
    return run(qs, context);
}

int ipc(const IpcArgs& args, const parser::Context& context) {
    QStringList qs{ u"ipc"_s };
    if (args.message.isEmpty() || args.message.first() == u"show") {
        qs << u"show"_s;
    } else if (args.message.first() == u"call") {
        qs += args.message;
    } else {
        qs << u"call"_s;
        qs += args.message;
    }
    return run(qs, context);
}

} // namespace caelestia::cli::shell
