#include "common.hpp"
#include "search/search.hpp"

using namespace caelestia::cli;
using namespace caelestia::cli::test;

namespace {

class TestSearch : public QObject {
    Q_OBJECT

private slots:
    void buildsPercentEncodedLensUrl() {
        const auto url = search::buildLensUrl(u"https://i.sxcu.net/abc123.png?x=1&y=2"_s);
        QCOMPARE(url, u"https://lens.google.com/uploadbyurl?url=https%3A%2F%2Fi.sxcu.net%2Fabc123.png%3Fx%3D1%26y%3D2"_s);
    }

    void parsesSxcuResponse() {
        const auto ok = search::parseSxcuResponse(
            u"{\"url\":\"https://i.sxcu.net/test123\",\"del_url\":\"https://sxcu.net/del/xyz\"}"_s, u".png"_s);
        QCOMPARE(ok.imageUrl, u"https://i.sxcu.net/test123.png"_s);
        QCOMPARE(ok.deleteUrl, u"https://sxcu.net/del/xyz"_s);

        const auto alreadySuffixed =
            search::parseSxcuResponse(u"{\"url\":\"https://i.sxcu.net/test123.png\"}"_s, u".png"_s);
        QCOMPARE(alreadySuffixed.imageUrl, u"https://i.sxcu.net/test123.png"_s);
        QVERIFY(alreadySuffixed.deleteUrl.isEmpty());

        QVERIFY(search::parseSxcuResponse(u"{\"url\":\"http://insecure.example/a\"}"_s, u".png"_s).imageUrl.isEmpty());
        QVERIFY(search::parseSxcuResponse(u"not json"_s, u".png"_s).imageUrl.isEmpty());
    }

    void parsesPomfAndLitterbox() {
        const auto pomf = search::parsePomfResponse(u"{\"files\":[{\"url\":\"https://pomf.lain.la/f/abc.png\"}]}"_s);
        QCOMPARE(pomf.imageUrl, u"https://pomf.lain.la/f/abc.png"_s);
        QVERIFY(search::parsePomfResponse(u"{\"files\":[]}"_s).imageUrl.isEmpty());

        const auto lb = search::parseLitterboxResponse(u"https://litter.catbox.moe/xyz.png\n"_s);
        QCOMPARE(lb.imageUrl, u"https://litter.catbox.moe/xyz.png"_s);
        QVERIFY(search::parseLitterboxResponse(u"error"_s).imageUrl.isEmpty());
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestSearch)

#include "search_test.moc"
