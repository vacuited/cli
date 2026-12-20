#include <qdir.h>
#include <qfile.h>
#include <qfileinfo.h>
#include <qjsonarray.h>
#include <qjsondocument.h>
#include <qprocess.h>
#include <qregularexpression.h>
#include <qstandardpaths.h>
#include <qtextstream.h>

#include <cmath>
#include <csignal>

#include "common/error.hpp"
#include "common/output.hpp"
#include "hardware.hpp"

namespace caelestia::cli::hardware {

using Qt::StringLiterals::operator""_s;

namespace {

std::optional<QString> readText(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return std::nullopt;
    return QString::fromUtf8(file.readAll()).trimmed();
}

bool writeText(const QString& path, const QString& value) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        return false;
    const auto bytes = value.toUtf8();
    return file.write(bytes) == bytes.size() && file.flush();
}

QString mapPowerProfile(const QString& profile) {
    if (profile == u"quiet"_s)
        return u"power-saver"_s;
    if (profile == u"balanced"_s)
        return u"balanced"_s;
    if (profile == u"performance"_s)
        return u"performance"_s;
    return {};
}

void signalCavaUsr2() {
    const auto entries = QDir(u"/proc"_s).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const auto& entry : entries) {
        bool ok = false;
        const auto pid = entry.toInt(&ok);
        if (!ok || pid <= 0)
            continue;
        if (readText(u"/proc/%1/comm"_s.arg(entry)) == u"cava"_s)
            ::kill(pid, SIGUSR2);
    }
}

void setErr(QString* out, const QString& msg) {
    if (out)
        *out = msg;
}

} // namespace

HardwareManager::HardwareManager(HardwarePaths paths)
    : m_paths(std::move(paths)) {}

QString HardwareManager::findHpHwmon() const {
    const QDir base(m_paths.hpHwmonBase);
    if (!base.exists())
        return {};

    const auto entries = base.entryInfoList({ u"hwmon*"_s }, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const auto& entry : entries) {
        const auto dir = entry.absoluteFilePath();
        if (QFileInfo::exists(dir + u"/pwm1_enable"_s))
            return dir;
    }
    return {};
}

bool HardwareManager::isSupported() const {
    const auto hwmon = findHpHwmon();
    if (hwmon.isEmpty())
        return false;

    if (!QFileInfo::exists(hwmon + u"/fan1_input"_s) || !QFileInfo::exists(hwmon + u"/fan2_input"_s))
        return false;

    if (!QFileInfo::exists(m_paths.profileChoicesPath))
        return false;
    if (!profileChoices().contains(u"cool"_s))
        return false;

    const auto product = readText(m_paths.dmiProductPath).value_or(QString{}).toLower();
    return product.contains(u"victus"_s) || product.contains(u"omen"_s);
}

QStringList HardwareManager::profileChoices() const {
    if (const auto raw = readText(m_paths.profileChoicesPath)) {
        const auto list = raw->split(QRegularExpression(u"\\s+"_s), Qt::SkipEmptyParts);
        if (!list.isEmpty())
            return list;
    }
    return { u"quiet"_s, u"cool"_s, u"balanced"_s, u"performance"_s };
}

QString HardwareManager::profile() const {
    if (const auto raw = readText(m_paths.profilePath); raw && !raw->isEmpty())
        return *raw;
    return u"unknown"_s;
}

bool HardwareManager::writeSysfsOrHelper(const QString& path, const QString& value, const QStringList& helperArgs,
    const QString& failMessage, QString* error) const {
    if (writeText(path, value))
        return true;

    if (!QFileInfo::exists(m_paths.helperPath)) {
        setErr(error,
            u"Hardware helper not found at %1. Re-run shell/install.sh --hardware."_s.arg(m_paths.helperPath));
        return false;
    }

    QStringList args{ m_paths.helperPath };
    args += helperArgs;
    const auto exit = QProcess::execute(u"pkexec"_s, args);
    if (exit != 0) {
        setErr(error, failMessage);
        return false;
    }
    return true;
}

bool HardwareManager::setProfile(const QString& target, QString* error) const {
    const auto choices = profileChoices();
    if (!choices.contains(target)) {
        setErr(error, u"Invalid profile '%1'. Supported: %2"_s.arg(target, choices.join(u", "_s)));
        return false;
    }

    const auto mapped = mapPowerProfile(target);
    if (!mapped.isEmpty())
        QProcess::execute(u"powerprofilesctl"_s, { u"set"_s, mapped });

    if (readText(m_paths.profilePath) == target)
        return true;

    if (!writeSysfsOrHelper(m_paths.profilePath, target, { u"set-profile"_s, target },
            u"Failed to set platform profile to %1."_s.arg(target), error)) {
        return false;
    }

    if (!mapped.isEmpty())
        QProcess::execute(u"powerprofilesctl"_s, { u"set"_s, mapped });
    return true;
}

QString HardwareManager::fanMode() const {
    const auto hwmon = findHpHwmon();
    if (!hwmon.isEmpty()) {
        if (const auto val = readText(hwmon + u"/pwm1_enable"_s); val == u"0"_s)
            return u"max"_s;
    }
    return u"auto"_s;
}

bool HardwareManager::setFanMode(const QString& mode, QString* error) const {
    if (mode != u"auto"_s && mode != u"max"_s) {
        setErr(error, u"Invalid fan mode '%1'. Valid modes: auto, max"_s.arg(mode));
        return false;
    }

    const auto hwmon = findHpHwmon();
    if (hwmon.isEmpty()) {
        setErr(error, u"hp-wmi hwmon device not found."_s);
        return false;
    }

    const auto value = mode == u"max"_s ? u"0"_s : u"2"_s;
    return writeSysfsOrHelper(hwmon + u"/pwm1_enable"_s, value, { u"set-fan"_s, mode },
        u"Failed to set fan mode to %1."_s.arg(mode), error);
}

std::pair<int, int> HardwareManager::fanRpms() const {
    const auto hwmon = findHpHwmon();
    if (hwmon.isEmpty())
        return { 0, 0 };

    const auto readInt = [](const QString& path) -> int {
        bool ok = false;
        const auto val = readText(path).value_or(QString{}).toInt(&ok);
        return ok ? val : 0;
    };
    return { readInt(hwmon + u"/fan1_input"_s), readInt(hwmon + u"/fan2_input"_s) };
}

int HardwareManager::refreshRate() const {
    {
        QProcess proc;
        proc.start(u"hyprctl"_s, { u"monitors"_s, u"-j"_s }, QIODevice::ReadOnly);
        if (proc.waitForFinished(3000) && proc.exitCode() == 0) {
            const auto doc = QJsonDocument::fromJson(proc.readAllStandardOutput());
            const auto arr = doc.array();
            if (!arr.isEmpty()) {
                const auto raw = arr.first().toObject().value(u"refreshRate").toDouble(60.0);
                return static_cast<int>(std::lround(raw));
            }
        }
    }

    {
        QProcess proc;
        proc.start(u"wlr-randr"_s, {}, QIODevice::ReadOnly);
        if (proc.waitForFinished(3000) && proc.exitCode() == 0) {
            static const QRegularExpression re(uR"(\b(\d+(?:\.\d+)?)\s*Hz\s*\(current\))"_s);
            const auto match = re.match(QString::fromUtf8(proc.readAllStandardOutput()));
            if (match.hasMatch())
                return static_cast<int>(std::lround(match.captured(1).toDouble()));
        }
    }

    return 60;
}

bool HardwareManager::setRefreshRate(int hz, QString* error) const {
    if (hz != 60 && hz != 144) {
        setErr(error, u"Unsupported refresh rate %1. Valid: 60, 144"_s.arg(hz));
        return false;
    }

    QString output = u"eDP-1"_s;
    {
        QProcess proc;
        proc.start(u"wlr-randr"_s, {}, QIODevice::ReadOnly);
        if (proc.waitForFinished(3000) && proc.exitCode() == 0) {
            static const QRegularExpression re(uR"(^([a-zA-Z0-9_-]+)\s+\")"_s, QRegularExpression::MultilineOption);
            const auto match = re.match(QString::fromUtf8(proc.readAllStandardOutput()));
            if (match.hasMatch())
                output = match.captured(1);
        }
    }

    {
        QProcess proc;
        proc.start(u"wlr-randr"_s, { u"--output"_s, output }, QIODevice::ReadOnly);
        if (proc.waitForFinished(3000) && proc.exitCode() == 0) {
            const QRegularExpression re(
                uR"(^\s+(\d+x\d+)\s+px,\s+.*\b(%1\.\d+)\s*Hz)"_s.arg(hz), QRegularExpression::MultilineOption);
            const auto match = re.match(QString::fromUtf8(proc.readAllStandardOutput()));
            if (match.hasMatch()) {
                const auto mode = u"%1@%2Hz"_s.arg(match.captured(1), match.captured(2));
                QProcess::execute(u"wlr-randr"_s, { u"--output"_s, output, u"--mode"_s, mode });
            } else if (hz == 144) {
                QProcess::execute(u"wlr-randr"_s, { u"--output"_s, output, u"--preferred"_s });
            }
        }
    }

    const auto cfgDir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (!cfgDir.isEmpty()) {
        const auto cavaConf = cfgDir + u"/cava/config"_s;
        if (const auto raw = readText(cavaConf)) {
            static const QRegularExpression re(uR"(^framerate = .*)"_s, QRegularExpression::MultilineOption);
            auto updated = *raw;
            updated.replace(re, u"framerate = %1"_s.arg(hz));
            if (writeText(cavaConf, updated + u'\n'))
                signalCavaUsr2();
        }
    }

    return true;
}

int HardwareManager::cpuTemp() const {
    const QDir base(m_paths.hwmonBase);
    if (!base.exists())
        return 0;

    const auto entries = base.entryInfoList({ u"hwmon*"_s }, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const auto& entry : entries) {
        const auto dir = entry.absoluteFilePath();
        if (readText(dir + u"/name"_s) != u"coretemp"_s)
            continue;

        const auto labels = QDir(dir).entryInfoList({ u"temp*_label"_s }, QDir::Files, QDir::Name);
        for (const auto& labelInfo : labels) {
            if (readText(labelInfo.absoluteFilePath()).value_or(QString{}).contains(u"Package"_s)) {
                auto inputName = labelInfo.fileName();
                inputName.replace(u"_label"_s, u"_input"_s);
                bool ok = false;
                const auto raw = readText(dir + u'/' + inputName).value_or(QString{}).toInt(&ok);
                if (ok)
                    return static_cast<int>(std::lround(raw / 1000.0));
            }
        }

        bool ok = false;
        const auto raw = readText(dir + u"/temp1_input"_s).value_or(QString{}).toInt(&ok);
        if (ok)
            return static_cast<int>(std::lround(raw / 1000.0));
    }

    return 0;
}

GpuTelemetry HardwareManager::gpuTelemetry() const {
    QProcess proc;
    proc.start(u"nvidia-smi"_s,
        { u"--query-gpu=temperature.gpu,power.draw,pstate"_s, u"--format=csv,noheader,nounits"_s },
        QIODevice::ReadOnly);
    if (proc.waitForFinished(3000) && proc.exitCode() == 0) {
        const auto out = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
        if (!out.isEmpty()) {
            const auto parts = out.split(u',');
            bool tempOk = false;
            const int temp = parts.size() > 0 ? parts[0].trimmed().toInt(&tempOk) : 0;
            bool pwrOk = false;
            const double power = parts.size() > 1 ? parts[1].trimmed().toDouble(&pwrOk) : 0.0;
            const auto pstate = parts.size() > 2 ? parts[2].trimmed() : QString{};
            const auto state = (pstate == u"P8"_s && (pwrOk ? power : 0.0) < 5.0) ? u"D3 Sleep"_s : u"Active"_s;
            return {
                .temp = tempOk ? temp : 0,
                .power = pwrOk ? power : 0.0,
                .state = state,
            };
        }
    }
    return {};
}

bool HardwareManager::turbo() const {
    if (const auto raw = readText(m_paths.noTurboPath))
        return *raw == u"0"_s;
    return true;
}

bool HardwareManager::setTurbo(bool enabled, QString* error) const {
    const auto value = enabled ? u"0"_s : u"1"_s;
    const auto state = enabled ? u"on"_s : u"off"_s;
    return writeSysfsOrHelper(
        m_paths.noTurboPath, value, { u"set-turbo"_s, state }, u"Failed to set turbo state to %1."_s.arg(state), error);
}

QJsonObject HardwareManager::statusJson() const {
    const auto [fan1, fan2] = fanRpms();
    const auto gpu = gpuTelemetry();
    return {
        { u"supported"_s, isSupported() },
        { u"profile"_s, profile() },
        { u"fanMode"_s, fanMode() },
        { u"fan1Rpm"_s, fan1 },
        { u"fan2Rpm"_s, fan2 },
        { u"refreshRate"_s, refreshRate() },
        { u"cpuTemp"_s, cpuTemp() },
        { u"gpuTemp"_s, gpu.temp },
        { u"gpuPower"_s, gpu.power },
        { u"gpuState"_s, gpu.state },
        { u"turbo"_s, turbo() },
    };
}

} // namespace caelestia::cli::hardware
