#include <qfileinfo.h>
#include <qjsonarray.h>
#include <qjsondocument.h>
#include <qjsonobject.h>
#include <qprocess.h>
#include <qtextstream.h>
#include <qurl.h>

#include <caelestia/ipc/client.hpp>

#include "common/error.hpp"
#include "common/notify.hpp"
#include "search.hpp"

namespace caelestia::cli::search {

using Qt::StringLiterals::operator""_s;

namespace {

constexpr auto k_userAgent = "caelestia-cli/2.0";
constexpr auto k_lensUploadByUrl = "https://lens.google.com/uploadbyurl?url=";

QString runCurl(const QStringList& args) {
    QStringList fullArgs{ u"-sS"_s, u"--fail"_s, u"--connect-timeout"_s, u"5"_s, u"--max-time"_s, u"15"_s };
    fullArgs += args;

    QProcess proc;
    proc.start(u"curl"_s, fullArgs, QIODevice::ReadOnly);
    if (!proc.waitForFinished(20000) || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0)
        return {};
    return QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
}

UploadResult uploadSxcu(const QString& imagePath, const QString& suffix) {
    const auto raw = runCurl({
        u"-A"_s,
        QString::fromLatin1(k_userAgent),
        u"-F"_s,
        u"file=@%1"_s.arg(imagePath),
        u"https://sxcu.net/api/files/create"_s,
    });
    return parseSxcuResponse(raw, suffix);
}

UploadResult uploadPomf(const QString& imagePath, const QString& endpoint) {
    const auto raw = runCurl({ u"-F"_s, u"files[]=@%1"_s.arg(imagePath), endpoint });
    return parsePomfResponse(raw);
}

UploadResult uploadLitterbox(const QString& imagePath) {
    const auto raw = runCurl({
        u"-F"_s,
        u"reqtype=fileupload"_s,
        u"-F"_s,
        u"time=1h"_s,
        u"-F"_s,
        u"fileToUpload=@%1"_s.arg(imagePath),
        u"https://litterbox.catbox.moe/resources/internals/api.php"_s,
    });
    return parseLitterboxResponse(raw);
}

void scheduleDelete(const QString& deleteUrl) {
    if (deleteUrl.isEmpty())
        return;

    QProcess::startDetached(u"sh"_s,
        {
            u"-c"_s,
            uR"(sleep 45 && curl -fsS --max-time 10 -A "$1" "$2" >/dev/null 2>&1)"_s,
            u"_"_s,
            QString::fromLatin1(k_userAgent),
            deleteUrl,
        });
}

void notifyFailure(const QString& message) {
    common::notify::send({
        .summary = u"Google Lens"_s,
        .body = message,
        .urgency = common::notify::Urgency::Low,
    });
}

} // namespace

QString buildLensUrl(const QString& imageUrl) {
    return QString::fromLatin1(k_lensUploadByUrl) + QString::fromUtf8(QUrl::toPercentEncoding(imageUrl));
}

UploadResult parseSxcuResponse(const QString& raw, const QString& suffix) {
    if (raw.isEmpty())
        return {};

    QJsonParseError err;
    const auto doc = QJsonDocument::fromJson(raw.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return {};

    const auto obj = doc.object();
    auto url = obj.value(u"url").toString();
    if (!url.startsWith(u"https://"_s))
        return {};

    const auto ext = suffix.isEmpty() ? u".png"_s : suffix;
    if (!url.endsWith(ext, Qt::CaseInsensitive))
        url += ext;

    return {
        .imageUrl = url,
        .deleteUrl = obj.value(u"del_url").toString(),
    };
}

UploadResult parsePomfResponse(const QString& raw) {
    if (raw.isEmpty())
        return {};

    QJsonParseError err;
    const auto doc = QJsonDocument::fromJson(raw.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return {};

    const auto files = doc.object().value(u"files").toArray();
    if (files.isEmpty())
        return {};

    const auto url = files.first().toObject().value(u"url").toString();
    if (!url.startsWith(u"https://"_s))
        return {};

    return { .imageUrl = url, .deleteUrl = {} };
}

UploadResult parseLitterboxResponse(const QString& raw) {
    const auto url = raw.trimmed();
    if (!url.startsWith(u"https://"_s))
        return {};
    return { .imageUrl = url, .deleteUrl = {} };
}

UploadResult uploadImage(const QString& imagePath) {
    const QFileInfo info(imagePath);
    const auto suffix = info.suffix().isEmpty() ? u".png"_s : (u'.' + info.suffix());

    if (auto res = uploadSxcu(imagePath, suffix); !res.imageUrl.isEmpty())
        return res;
    if (auto res = uploadPomf(imagePath, u"https://pomf.lain.la/upload.php"_s); !res.imageUrl.isEmpty())
        return res;
    if (auto res = uploadLitterbox(imagePath); !res.imageUrl.isEmpty())
        return res;
    return uploadPomf(imagePath, u"https://uguu.se/upload"_s);
}

int run(const SearchArgs& args, const parser::Context& context) {
    QString imagePath;
    if (args.file) {
        imagePath = *args.file;
    } else {
        const auto scResult = ipc::screenshot(false);
        if (const auto* err = std::get_if<ipc::Error>(&scResult)) {
            if (*err == ipc::Error::Cancelled)
                return 0;

            const auto msg = common::messageForError(*err);
            if (!args.quiet)
                notifyFailure(msg);
            return common::printError(u"Screen capture failed: %1"_s.arg(msg), context.json);
        }

        imagePath = std::get<ipc::SaveResult>(scResult).file;
    }

    const QFileInfo info(imagePath);
    if (!info.isFile() || info.size() <= 0) {
        if (!args.quiet)
            notifyFailure(u"Screen capture failed"_s);
        return common::printError(u"Image file missing or empty: %1"_s.arg(imagePath), context.json);
    }

    const auto uploaded = uploadImage(info.absoluteFilePath());
    if (uploaded.imageUrl.isEmpty()) {
        if (!args.quiet)
            notifyFailure(u"Image upload failed"_s);
        return common::printError(u"Image upload failed"_s, context.json);
    }

    const auto lensUrl = buildLensUrl(uploaded.imageUrl);
    if (context.json) {
        const QJsonObject out{
            { u"url"_s, lensUrl },
            { u"imageUrl"_s, uploaded.imageUrl },
        };
        QTextStream(stdout) << QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact)) << u'\n';
    } else {
        QProcess::startDetached(u"xdg-open"_s, { lensUrl });
    }

    scheduleDelete(uploaded.deleteUrl);
    return 0;
}

} // namespace caelestia::cli::search
