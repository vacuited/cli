#include <qjsondocument.h>
#include <qtextstream.h>

#include "common/error.hpp"
#include "common/output.hpp"
#include "hardware.hpp"

namespace caelestia::cli::hardware {

using Qt::StringLiterals::operator""_s;

namespace {

int runStatus(const parser::NoArgs&, const parser::Context& context) {
    const HardwareManager hw;
    const auto status = hw.statusJson();
    if (context.json) {
        QTextStream(stdout) << QString::fromUtf8(QJsonDocument(status).toJson(QJsonDocument::Compact)) << u'\n';
    } else {
        QTextStream out(stdout);
        out << u"Profile:      %1\n"_s.arg(status[u"profile"].toString());
        out << u"Fan Mode:     %1\n"_s.arg(status[u"fanMode"].toString());
        out << u"CPU Fan:      %1 RPM (%2°C)\n"_s.arg(status[u"fan1Rpm"].toInt()).arg(status[u"cpuTemp"].toInt());
        out << u"GPU Fan:      %1 RPM (%2°C, %3W, %4)\n"_s.arg(status[u"fan2Rpm"].toInt())
                   .arg(status[u"gpuTemp"].toInt())
                   .arg(status[u"gpuPower"].toDouble())
                   .arg(status[u"gpuState"].toString());
        out << u"Refresh Rate: %1 Hz\n"_s.arg(status[u"refreshRate"].toInt());
        out << u"Turbo Boost:  %1\n"_s.arg(status[u"turbo"].toBool() ? u"Enabled"_s : u"Disabled"_s);
    }
    return 0;
}

int runProfile(const TargetArgs& args, const parser::Context& context) {
    const HardwareManager hw;
    if (!args.target || *args.target == u"get"_s) {
        QTextStream(stdout) << hw.profile() << u'\n';
        return 0;
    }

    QString err;
    if (!hw.setProfile(*args.target, &err))
        return common::printError(err, context.json);
    common::output::info(u"Platform profile set to %1"_s.arg(*args.target));
    return 0;
}

int runFan(const TargetArgs& args, const parser::Context& context) {
    const HardwareManager hw;
    if (!args.target || *args.target == u"get"_s) {
        QTextStream(stdout) << hw.fanMode() << u'\n';
        return 0;
    }

    QString err;
    if (!hw.setFanMode(*args.target, &err))
        return common::printError(err, context.json);
    common::output::info(u"Fan mode set to %1"_s.arg(*args.target));
    return 0;
}

int runRefresh(const TargetArgs& args, const parser::Context& context) {
    const HardwareManager hw;
    if (!args.target || *args.target == u"get"_s) {
        QTextStream(stdout) << hw.refreshRate() << u"Hz\n";
        return 0;
    }

    auto cleaned = *args.target;
    cleaned.replace(u"Hz"_s, QString{}, Qt::CaseInsensitive);
    bool ok = false;
    const int hz = cleaned.trimmed().toInt(&ok);
    if (!ok)
        return common::printError(u"Invalid refresh rate '%1'. Valid: 60, 144"_s.arg(*args.target), context.json);

    QString err;
    if (!hw.setRefreshRate(hz, &err))
        return common::printError(err, context.json);
    common::output::info(u"Refresh rate set to %1Hz"_s.arg(hz));
    return 0;
}

int runTurbo(const TargetArgs& args, const parser::Context& context) {
    const HardwareManager hw;
    if (!args.target || *args.target == u"get"_s) {
        QTextStream(stdout) << (hw.turbo() ? u"on"_s : u"off"_s) << u'\n';
        return 0;
    }

    const auto lower = args.target->toLower();
    bool enabled = false;
    if (lower == u"on"_s || lower == u"enable"_s || lower == u"true"_s || lower == u"1"_s)
        enabled = true;
    else if (lower == u"off"_s || lower == u"disable"_s || lower == u"false"_s || lower == u"0"_s)
        enabled = false;
    else
        return common::printError(u"Invalid turbo state '%1'. Valid: on, off"_s.arg(*args.target), context.json);

    QString err;
    if (!hw.setTurbo(enabled, &err))
        return common::printError(err, context.json);
    common::output::info(u"Turbo boost set to %1"_s.arg(enabled ? u"on"_s : u"off"_s));
    return 0;
}

} // namespace

parser::NodePtr parserNode() {
    return parser::group({
        .name = u"hardware"_s,
        .help = u"manage HP Victus/OMEN hardware controls"_s,
        .children = {
            parser::leaf<parser::NoArgs>({
                .name = u"status"_s,
                .help = u"show hardware telemetry status"_s,
                .run = runStatus,
            }),
            parser::leaf<TargetArgs>({
                .name = u"profile"_s,
                .help = u"get or set ACPI platform profile"_s,
                .positionals = {
                    parser::positional(&TargetArgs::target, u"TARGET"_s, u"get | quiet | cool | balanced | performance"_s),
                },
                .run = runProfile,
            }),
            parser::leaf<TargetArgs>({
                .name = u"fan"_s,
                .help = u"get or set fan control mode"_s,
                .positionals = {
                    parser::positional(&TargetArgs::target, u"TARGET"_s, u"get | auto | max"_s),
                },
                .run = runFan,
            }),
            parser::leaf<TargetArgs>({
                .name = u"refresh"_s,
                .help = u"get or set display refresh rate"_s,
                .positionals = {
                    parser::positional(&TargetArgs::target, u"TARGET"_s, u"get | 60 | 144"_s),
                },
                .run = runRefresh,
            }),
            parser::leaf<TargetArgs>({
                .name = u"turbo"_s,
                .help = u"get or set Intel Turbo Boost state"_s,
                .positionals = {
                    parser::positional(&TargetArgs::target, u"TARGET"_s, u"get | on | off"_s),
                },
                .run = runTurbo,
            }),
        },
    });
}

} // namespace caelestia::cli::hardware
