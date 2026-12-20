#include <qdir.h>
#include <qtemporarydir.h>

#include "common.hpp"
#include "hardware/hardware.hpp"

using namespace caelestia::cli;
using namespace caelestia::cli::test;

namespace {

class TestHardware : public QObject {
    Q_OBJECT

private slots:
    void isSupportedVictusAndOmen() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QDir root(tmp.path());
        QVERIFY(root.mkpath(u"hp-wmi/hwmon/hwmon0"_s));

        const auto hwmon = root.filePath(u"hp-wmi/hwmon/hwmon0"_s);
        writeFile(hwmon + u"/pwm1_enable"_s, "2\n");
        writeFile(hwmon + u"/fan1_input"_s, "2500\n");
        writeFile(hwmon + u"/fan2_input"_s, "2400\n");
        writeFile(root.filePath(u"choices"_s), "cool quiet balanced performance\n");
        writeFile(root.filePath(u"product"_s), "Victus by HP Gaming Laptop 15-fa2xxx\n");

        hardware::HardwareManager hw({
            .profileChoicesPath = root.filePath(u"choices"_s),
            .dmiProductPath = root.filePath(u"product"_s),
            .hpHwmonBase = root.filePath(u"hp-wmi/hwmon"_s),
        });
        QVERIFY(hw.isSupported());

        writeFile(root.filePath(u"product"_s), "OMEN by HP Gaming Laptop 16\n");
        QVERIFY(hw.isSupported());
    }

    void rejectsGenericHpLaptop() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QDir root(tmp.path());
        QVERIFY(root.mkpath(u"hp-wmi/hwmon/hwmon0"_s));

        const auto hwmon = root.filePath(u"hp-wmi/hwmon/hwmon0"_s);
        writeFile(hwmon + u"/pwm1_enable"_s, "2\n");
        writeFile(hwmon + u"/fan1_input"_s, "2000\n");
        writeFile(root.filePath(u"choices"_s), "low-power balanced performance\n");
        writeFile(root.filePath(u"product"_s), "HP Laptop 15s-eq2xxx\n");

        hardware::HardwareManager hw({
            .profileChoicesPath = root.filePath(u"choices"_s),
            .dmiProductPath = root.filePath(u"product"_s),
            .hpHwmonBase = root.filePath(u"hp-wmi/hwmon"_s),
        });
        QVERIFY(!hw.isSupported());

        // Even with fan2_input and cool present, non-Victus/OMEN DMI is rejected
        writeFile(hwmon + u"/fan2_input"_s, "2000\n");
        writeFile(root.filePath(u"choices"_s), "cool quiet balanced performance\n");
        QVERIFY(!hw.isSupported());
    }

    void validationErrors() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QDir root(tmp.path());
        writeFile(root.filePath(u"choices"_s), "quiet balanced performance\n");

        hardware::HardwareManager hw({
            .profileChoicesPath = root.filePath(u"choices"_s),
            .helperPath = root.filePath(u"missing-helper"_s),
        });

        QString err;
        QVERIFY(!hw.setFanMode(u"invalid"_s, &err));
        QVERIFY(err.contains(u"Invalid fan mode"_s));

        err.clear();
        QVERIFY(!hw.setProfile(u"super-fast"_s, &err));
        QVERIFY(err.contains(u"Invalid profile"_s));

        err.clear();
        QVERIFY(!hw.setRefreshRate(120, &err));
        QVERIFY(err.contains(u"Unsupported refresh rate"_s));
    }

    void statusJsonSchema() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QDir root(tmp.path());
        QVERIFY(root.mkpath(u"hp-wmi/hwmon/hwmon0"_s));

        const auto hwmon = root.filePath(u"hp-wmi/hwmon/hwmon0"_s);
        writeFile(hwmon + u"/pwm1_enable"_s, "0\n");
        writeFile(hwmon + u"/fan1_input"_s, "3200\n");
        writeFile(hwmon + u"/fan2_input"_s, "2700\n");
        writeFile(root.filePath(u"profile"_s), "performance\n");
        writeFile(root.filePath(u"choices"_s), "cool quiet balanced performance\n");
        writeFile(root.filePath(u"no_turbo"_s), "0\n");
        writeFile(root.filePath(u"product"_s), "Victus by HP\n");

        hardware::HardwareManager hw({
            .profilePath = root.filePath(u"profile"_s),
            .profileChoicesPath = root.filePath(u"choices"_s),
            .noTurboPath = root.filePath(u"no_turbo"_s),
            .dmiProductPath = root.filePath(u"product"_s),
            .hpHwmonBase = root.filePath(u"hp-wmi/hwmon"_s),
            .hwmonBase = root.filePath(u"empty-hwmon"_s),
        });

        const auto status = hw.statusJson();
        QCOMPARE(status[u"supported"].toBool(), true);
        QCOMPARE(status[u"profile"].toString(), u"performance"_s);
        QCOMPARE(status[u"fanMode"].toString(), u"max"_s);
        QCOMPARE(status[u"fan1Rpm"].toInt(), 3200);
        QCOMPARE(status[u"fan2Rpm"].toInt(), 2700);
        QCOMPARE(status[u"turbo"].toBool(), true);
        QVERIFY(status.contains(u"refreshRate"_s));
        QVERIFY(status.contains(u"cpuTemp"_s));
        QVERIFY(status.contains(u"gpuTemp"_s));
        QVERIFY(status.contains(u"gpuPower"_s));
        QVERIFY(status.contains(u"gpuState"_s));
    }

    void dispatchStatusJson() {
        const auto result = dispatch(hardware::parserNode(), { u"status"_s }, true);
        QCOMPARE(result.exit, 0);
        const auto obj = result.json();
        QVERIFY(obj.contains(u"supported"_s));
        QVERIFY(obj.contains(u"profile"_s));
        QVERIFY(obj.contains(u"fanMode"_s));
        QVERIFY(obj.contains(u"turbo"_s));
    }

    void dispatchRejectsInvalidTurboAndRefresh() {
        const auto badTurbo = dispatch(hardware::parserNode(), { u"turbo"_s, u"maybe"_s }, true);
        QCOMPARE(badTurbo.exit, 1);
        QVERIFY(badTurbo.json().contains(u"error"_s));

        const auto badRefresh = dispatch(hardware::parserNode(), { u"refresh"_s, u"90Hz"_s }, true);
        QCOMPARE(badRefresh.exit, 1);
        QVERIFY(badRefresh.json().contains(u"error"_s));
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestHardware)

#include "hardware_test.moc"
