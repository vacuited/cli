#pragma once

#include <qjsonobject.h>
#include <qstring.h>
#include <qstringlist.h>

#include <optional>
#include <utility>

#include "parser/node.hpp"

namespace caelestia::cli::hardware {

struct HardwarePaths {
    QString profilePath = QStringLiteral("/sys/firmware/acpi/platform_profile");
    QString profileChoicesPath = QStringLiteral("/sys/firmware/acpi/platform_profile_choices");
    QString noTurboPath = QStringLiteral("/sys/devices/system/cpu/intel_pstate/no_turbo");
    QString dmiProductPath = QStringLiteral("/sys/class/dmi/id/product_name");
    QString hpHwmonBase = QStringLiteral("/sys/devices/platform/hp-wmi/hwmon");
    QString hwmonBase = QStringLiteral("/sys/class/hwmon");
    QString helperPath = QStringLiteral("/usr/local/bin/caelestia-hardware-helper");
};

struct GpuTelemetry {
    int temp = 0;
    double power = 0.0;
    QString state = QStringLiteral("Suspended");
};

struct TargetArgs {
    std::optional<QString> target;
};

class HardwareManager {
public:
    explicit HardwareManager(HardwarePaths paths = {});

    [[nodiscard]] QString findHpHwmon() const;
    [[nodiscard]] bool isSupported() const;

    [[nodiscard]] QStringList profileChoices() const;
    [[nodiscard]] QString profile() const;
    bool setProfile(const QString& profile, QString* error = nullptr) const;

    [[nodiscard]] QString fanMode() const;
    bool setFanMode(const QString& mode, QString* error = nullptr) const;

    [[nodiscard]] std::pair<int, int> fanRpms() const;

    [[nodiscard]] int refreshRate() const;
    bool setRefreshRate(int hz, QString* error = nullptr) const;

    [[nodiscard]] int cpuTemp() const;
    [[nodiscard]] GpuTelemetry gpuTelemetry() const;

    [[nodiscard]] bool turbo() const;
    bool setTurbo(bool enabled, QString* error = nullptr) const;

    [[nodiscard]] QJsonObject statusJson() const;

private:
    bool writeSysfsOrHelper(const QString& path, const QString& value, const QStringList& helperArgs,
        const QString& failMessage, QString* error) const;

    HardwarePaths m_paths;
};

parser::NodePtr parserNode();

} // namespace caelestia::cli::hardware
