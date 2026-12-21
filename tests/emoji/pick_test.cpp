#include <qtemporarydir.h>

#include <sys/stat.h>

#include "emoji/emoji.hpp"
#include "common.hpp"

using namespace caelestia::cli::test;
namespace emoji = caelestia::cli::emoji;

namespace {

class TestPick : public QObject {
    Q_OBJECT

private:
    QTemporaryDir m_bin;

    [[nodiscard]] QString logPath() const { return m_bin.filePath(u"log"_s); }
    [[nodiscard]] QString log() const { return readFile(logPath()); }

    void installTool(const QString& name, const QByteArray& script) {
        const auto path = m_bin.filePath(name);
        writeFile(path, "#!/bin/sh\nPATH=/usr/bin:/bin\n" + script);
        QCOMPARE(chmod(path.toUtf8().constData(), 0755), 0);
    }

    static Output pick() {
        return capture([] {
            return emoji::pick({}, { .command = u"caelestia emoji pick"_s });
        });
    }

private slots:

    void initTestCase() {
        QVERIFY(m_bin.isValid());
        qputenv("PATH", m_bin.path().toUtf8());
        qputenv("FAKE_LOG", logPath().toUtf8());
        installTool(u"fuzzel"_s, R"(echo "fuzzel $*" >> "$FAKE_LOG"
head -n 1
)");
        installTool(u"wl-copy"_s, R"(printf 'wl-copy:' >> "$FAKE_LOG"; cat >> "$FAKE_LOG"
)");
    }

    void init() {
        QFile::remove(logPath());
        QFile::remove(m_bin.filePath(u"qs"_s));
    }

    void prefersShellIpcWhenAvailable() {
        installTool(u"qs"_s, R"(echo "qs $*" >> "$FAKE_LOG"
exit 0
)");
        const auto result = pick();
        QCOMPARE(result.exit, 0);
        QVERIFY(result.err.isEmpty());
        QCOMPARE(log(), u"qs -c caelestia ipc call launcher openEmoji\n"_s);
    }

    void fallsBackToFuzzelWhenShellIpcFails() {
        installTool(u"qs"_s, R"(echo "qs $*" >> "$FAKE_LOG"
exit 1
)");
        const auto result = pick();
        QCOMPARE(result.exit, 0);
        QVERIFY(log().startsWith(u"qs -c caelestia ipc call launcher openEmoji\nfuzzel --dmenu"_s));
        QVERIFY(log().contains(u"wl-copy:"_s));
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestPick)

#include "pick_test.moc"
