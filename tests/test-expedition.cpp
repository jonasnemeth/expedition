// Which text is an address and which a search, and what bookmarks and history keep.
#include "Address.h"
#include "Danger.h"
#include "FilterRules.h"
#include "Library.h"

#include <QTemporaryDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTest>

class TestExpedition : public QObject
{
    Q_OBJECT
  private slots:
    void filterPatterns()
    {
        auto hits = [](const char* filter, const char* address) {
            return QRegularExpression(
                FilterRules::pattern(QLatin1String(filter)), QRegularExpression::CaseInsensitiveOption)
                .match(QLatin1String(address))
                .hasMatch();
        };
        QVERIFY(hits("||ads.example.com^", "https://ads.example.com/x.js"));
        QVERIFY(hits("||example.com^", "https://sub.example.com/"));
        QVERIFY(!hits("||example.com^", "https://example.com.au/"));
        QVERIFY(!hits("||example.com^", "https://notexample.com/"));
        QVERIFY(!hits("||example.com^", "https://other.net/?u=example.com/"));
        QVERIFY(hits("/banner/*/ad_", "http://a.b/banner/12/ad_1.png"));
        QVERIFY(hits("|https://a.b/x|", "https://a.b/x"));
        QVERIFY(!hits("|https://a.b/x|", "https://a.b/xy"));
        QVERIFY(FilterRules::pattern(QStringLiteral("/ad(s|x)/")).isNull()); // more than WebKit can do
        QVERIFY(FilterRules::pattern(QStringLiteral("/.*/")).isNull());      // would block everything
    }

    void filterLists()
    {
        FilterRules rules;
        rules.read(QStringLiteral("! "
                                  "comment\n||bad.example^\n||gone.example^$script\n||gone.example^$script,badfilter\n@"
                                  "@||bad.example/ok.js$script\n"
                                  "||x.example^$removeparam=a\n##.ad\nsite.example##.promo\nsite.example#@#.ad\na."
                                  "example##+js(set, x, 1)\na.example##p:has-text(ad)\n"
                                  "!#if env_firefox\n||firefox.example^\n!#else\n||others.example^\n!#endif\n"));
        const FilterRules::Sets sets = rules.sets();
        QCOMPARE(sets.requests.size(), 1);
        const QJsonArray requests = QJsonDocument::fromJson(sets.requests.first()).array();
        QCOMPARE(requests.size(), 3); // two blocked, then the exception
        QCOMPARE(requests.last()
                     .toObject()
                     .value(QLatin1String("action"))
                     .toObject()
                     .value(QLatin1String("type"))
                     .toString(),
            QStringLiteral("ignore-previous-rules"));
        QVERIFY(!sets.requests.first().contains("gone") && !sets.requests.first().contains("firefox"));
        const QJsonArray elements = QJsonDocument::fromJson(sets.elements).array();
        QCOMPARE(elements.size(), 2);
        QVERIFY(sets.elements.contains(R"("unless-domain":["*site.example"])"));
        QVERIFY(sets.elements.contains(R"("if-domain":["*site.example"])"));
    }

    void input_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("url");
        const QString s = QStringLiteral("https://duckduckgo.com/?q=");
        auto row = [](const char* text, const QString& url) { QTest::newRow(text) << QString::fromUtf8(text) << url; };
        row("example.org", QStringLiteral("https://example.org"));
        row("  example.org/a?b=c#d ", QStringLiteral("https://example.org/a?b=c#d"));
        row("http://example.org", QStringLiteral("http://example.org"));
        row("HTTPS://example.org/x", QStringLiteral("https://example.org/x"));
        row("localhost:8080/x", QStringLiteral("http://localhost:8080/x"));
        row("192.168.178.1", QStringLiteral("http://192.168.178.1"));
        row("[::1]:3000", QStringLiteral("http://[::1]:3000"));
        row("example.org:8443", QStringLiteral("https://example.org:8443"));
        row("bücher.example", QStringLiteral("https://xn--bcher-kva.example"));
        row("about:blank", QStringLiteral("about:blank"));
        row("mavericks", s + QStringLiteral("mavericks"));
        row("os x mavericks", s + QStringLiteral("os%20x%20mavericks"));
        row("what is example.org", s + QStringLiteral("what%20is%20example.org"));
        row("c++ & qt", s + QStringLiteral("c%2B%2B%20%26%20qt"));
        row("100%1", s + QStringLiteral("100%251"));
        row("3.14", s + QStringLiteral("3.14"));
        row("999.1.1.1", s + QStringLiteral("999.1.1.1"));
        row("user@example.org", s + QStringLiteral("user%40example.org"));
        row("javascript:alert(1)", s + QStringLiteral("javascript%3Aalert%281%29"));
        row("data:text/html,x", s + QStringLiteral("data%3Atext%2Fhtml%2Cx"));
    }
    void input()
    {
        QFETCH(QString, text);
        QFETCH(QString, url);
        QCOMPARE(QString::fromLatin1(Address::fromInput(text, Address::searchEngines().first()).toEncoded()), url);
    }
    void shown()
    {
        QCOMPARE(Address::display(QUrl(QStringLiteral("https://www.example.org/"))), QStringLiteral("www.example.org"));
        QCOMPARE(Address::display(QUrl(QStringLiteral("http://example.org:81/a"))),
            QStringLiteral("http://example.org:81/a"));
        QCOMPARE(Address::display(QUrl(QStringLiteral("about:blank"))), QString());
        QCOMPARE(Address::site(QUrl(QStringLiteral("https://www.example.org/a"))), QStringLiteral("example.org"));
        // A Cyrillic а must not pass for a Latin one.
        QVERIFY(Address::site(QUrl(QStringLiteral("https://\u0430pple.com"))).startsWith(QLatin1String("xn--")));
        // Neither must a name in front of the real host.
        QCOMPARE(Address::display(QUrl(QStringLiteral("https://bank.example@evil.example/"))),
            QStringLiteral("evil.example"));
    }
    void keeps()
    {
        QTemporaryDir dir;
        const QUrl a(QStringLiteral("https://a.example/")), b(QStringLiteral("https://b.example/"));
        {
            Library l(dir.path());
            l.addBookmark({QStringLiteral("A"), a, {}});
            l.addBookmark({QStringLiteral("A again"), a, {}});
            l.addBookmark({QStringLiteral("B"), b, {}});
            l.moveBookmark(1, 0);
            l.renameBookmark(1, QStringLiteral(" "));
            l.addVisit(a, QStringLiteral("First"));
            l.addVisit(b, QString());
            l.addVisit(a, QString());
            l.addVisit(QUrl(QStringLiteral("about:blank")), QStringLiteral("x"));
        }
        Library l(dir.path());
        QCOMPARE(l.bookmarks().size(), 2);
        QCOMPARE(l.bookmarks()[0].title, QStringLiteral("B"));
        QCOMPARE(l.bookmarks()[1].title, QStringLiteral("A"));
        QCOMPARE(l.history().size(), 2);
        QCOMPARE(l.history()[0].url, a);
        QCOMPARE(l.history()[0].title, QStringLiteral("First"));
        const QFileDevice::Permissions others = QFileDevice::ReadGroup | QFileDevice::ReadOther;
        QVERIFY(!(QFile::permissions(dir.filePath(QStringLiteral("history.json"))) & others));
        QCOMPARE(l.suggestions(QStringLiteral("a.example"), 8).size(), 1);
        QCOMPARE(l.suggestions(QStringLiteral("example"), 8).size(), 2);
        QCOMPARE(l.suggestions(QStringLiteral(" "), 8).size(), 0);
    }
    void foldersAndReadingList()
    {
        QTemporaryDir dir;
        {
            Library l(dir.path());
            l.addBookmark({QStringLiteral("A"), QUrl(QStringLiteral("https://www.apfel.example/x")), {}});
            l.addBookmark({QStringLiteral("B"), QUrl(QStringLiteral("https://b.example/")), QStringLiteral("News")});
            l.renameFolder(QStringLiteral("News"), QStringLiteral("Presse"));
            l.addToReadingList({QStringLiteral("1"), QUrl(QStringLiteral("https://one.example/")), {}});
            l.addToReadingList({QStringLiteral("2"), QUrl(QStringLiteral("https://two.example/")), {}});
            l.addToReadingList({QStringLiteral("1"), QUrl(QStringLiteral("https://one.example/")), {}});
        }
        Library l(dir.path());
        QCOMPARE(l.folders(), QStringList{QStringLiteral("Presse")});
        QCOMPARE(l.readingList().size(), 2);
        QCOMPARE(l.readingList()[0].title, QStringLiteral("1"));
        QCOMPARE(l.finishSite(QStringLiteral("ap")), QStringLiteral("apfel.example"));
        QCOMPARE(l.finishSite(QStringLiteral("www.ap")), QStringLiteral("www.apfel.example"));
        QCOMPARE(l.finishSite(QStringLiteral("x")), QString());
        QCOMPARE(l.finishSite(QStringLiteral("a b")), QString());
    }
    void topSites()
    {
        QTemporaryDir dir;
        Library l(dir.path());
        auto visit = [&](const char* url, int times) {
            for (int i = 0; i < times; ++i)
                l.addVisit(QUrl(QString::fromLatin1(url)), QString::fromLatin1(url));
        };
        visit("https://a.example/", 1);
        visit("https://b.example/x", 1);
        visit("https://b.example/y", 3);
        visit("https://c.example/", 2);
        const QList<Bookmark> top = l.topSites(10, {QStringLiteral("a.example")});
        QCOMPARE(top.size(), 2);
        QCOMPARE(top[0].url, QUrl(QStringLiteral("https://b.example/y")));
        QCOMPARE(top[1].url.host(), QStringLiteral("c.example"));
        QCOMPARE(l.topSites(1, {}).size(), 1);
        l.forgetOlderThan(0);
        QCOMPARE(l.history().size(), 4);
        l.forgetOlderThan(1);
        QCOMPARE(l.history().size(), 4);
    }
    void damagedFileIsKept()
    {
        QTemporaryDir dir;
        QFile f(dir.filePath(QStringLiteral("bookmarks.json")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("[{\"title\"");
        f.close();
        Library l(dir.path());
        QVERIFY(l.bookmarks().isEmpty());
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("bookmarks.json.damaged"))));
    }
    void fraudLists()
    {
        const QSet<QString> hosts = Danger::hosts(
            "# note\n! note\nbad.example\r\n||worse.example^\n\n||Loud.Example^$all\n");
        QVERIFY(hosts.contains(QStringLiteral("bad.example")));
        QVERIFY(hosts.contains(QStringLiteral("worse.example")));
        QVERIFY(!hosts.contains(QString()));
        QVERIFY(!hosts.contains(QStringLiteral("# note")));
    }
    void openAndSecure_data()
    {
        QTest::addColumn<QString>("url");
        QTest::addColumn<bool>("open");
        QTest::addColumn<bool>("secure");
        QTest::newRow("website") << "http://a.example/" << true << true;
        QTest::newRow("https") << "https://a.example/" << false << false;
        QTest::newRow("this computer") << "http://localhost:80/" << false << false;
        QTest::newRow("this computer's address") << "http://127.0.0.1/" << false << false;
        QTest::newRow("router") << "http://192.168.1.1/" << true << false;
        QTest::newRow("name at home") << "http://printer/" << true << false;
        QTest::newRow("another port") << "http://a.example:8080/" << true << false;
        QTest::newRow("file") << "file:///tmp/a.html" << false << false;
    }
    void openAndSecure()
    {
        QFETCH(QString, url);
        QFETCH(bool, open);
        QFETCH(bool, secure);
        QCOMPARE(Address::isOpen(QUrl(url)), open);
        QCOMPARE(Address::couldBeSecure(QUrl(url)), secure);
    }
};

QTEST_GUILESS_MAIN(TestExpedition)
#include "test-expedition.moc"
