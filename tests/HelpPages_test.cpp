// SPDX-License-Identifier: GPL-3.0-only
#include <QDirIterator>
#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <QTest>

#include "portalsettings/HelpIndex.h"
#include "portalsettings/HelpPages.h"

using namespace PortalSettings;

namespace {

const QString kHome = QStringLiteral("https://portallauncher.com/help");
const QString kPage = QStringLiteral("https://portallauncher.com/help/%1");

QString readFile(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

}  // namespace

class HelpPagesTest : public QObject {
    Q_OBJECT

   private slots:
    void prismPageNamesBecomePortalArticles()
    {
        QCOMPARE(helpArticle(QStringLiteral("Java-settings")), QStringLiteral("memory-and-java"));
        QCOMPARE(helpArticle(QStringLiteral("Worlds")), QStringLiteral("worlds-and-backups"));
        QCOMPARE(helpArticle(QStringLiteral("getting-started/adding-an-account")), QStringLiteral("minecraft-accounts"));
        QCOMPARE(helpArticle(QStringLiteral("instance-copy")), QStringLiteral("manage-instances"));
        QCOMPARE(helpArticle(QStringLiteral("Minecraft-Logs")), QStringLiteral("fix-a-crash"));
    }

    void articleSlugsPassThrough()
    {
        QCOMPARE(helpArticle(QStringLiteral("what-is-sent")), QStringLiteral("what-is-sent"));
        QCOMPARE(helpArticle(QStringLiteral(" fix-a-crash ")), QStringLiteral("fix-a-crash"));
    }

    void everyArticleIsOnTheSite()
    {
        for (const char* name : { "Java-settings", "Worlds", "Loader-mods", "Zip-import", "Launcher-import", "Servers-management",
                                  "Resource-packs", "Game-Options-management", "Language-settings", "modrinth-managed-pack" }) {
            const QString article = helpArticle(QString::fromLatin1(name));
            QVERIFY2(helpArticles().contains(article), name);
        }
    }

    void urls()
    {
        QCOMPARE(helpUrl(kHome, kPage, QStringLiteral("Worlds")), QStringLiteral("https://portallauncher.com/help/worlds-and-backups"));
        // No article of its own, or no name at all: the help home, never a page that is not there.
        QCOMPARE(helpUrl(kHome, kPage, QStringLiteral("Proxy-settings")), kHome);
        QCOMPARE(helpUrl(kHome, kPage, QString()), kHome);
        QCOMPARE(helpUrl(kHome, kPage, QStringLiteral("Some-page-nobody-knows")), kHome);
        QCOMPARE(helpUrl(kHome, QString(), QStringLiteral("Worlds")), kHome);
    }

    // Every page name the launcher's windows ask for has an answer here, so a new one is not sent to the home
    // by accident. The few that knowingly go to the home are listed.
    void everyNameInTheCodeIsKnown()
    {
        static const QSet<QString> home = { "Launcher-settings", "Proxy-settings", "APIs", "Tools" };
        static const QRegularExpression asked(
            QStringLiteral(R"((?:helpPage\(\) const override \{ return|\.helpPage =|OtherLogsPage\([^,]+,[^,]+,)\s*\"([^\"]+)\")"));
        static const QRegularExpression direct(QStringLiteral(R"(helpUrl\([^;]*QStringLiteral\(\"([^\"]+)\"\)\))"));
        int seen = 0;
        QDirIterator it(QStringLiteral(LAUNCHER_SOURCE_DIR), { "*.cpp", "*.h" }, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString text = readFile(it.next());
            for (const QRegularExpression* re : { &asked, &direct }) {
                auto matches = re->globalMatch(text);
                while (matches.hasNext()) {
                    const QString name = matches.next().captured(1);
                    ++seen;
                    QVERIFY2(home.contains(name) || !helpArticle(name).isEmpty(), qPrintable(name + QStringLiteral(" in ") + it.filePath()));
                }
            }
        }
        QVERIFY(seen > 30);
    }

    void aQuestionFindsItsGuide()
    {
        QFile file(QStringLiteral(LAUNCHER_SOURCE_DIR "/resources/documents/help.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const HelpIndex index = readHelpIndex(file.readAll());
        QVERIFY(index.guides.size() >= 30);
        // Whatever the launcher links to is in the list it comes with.
        for (const QString& slug : helpArticles())
            QVERIFY2(index.guide(slug), qPrintable(slug));
        const auto first = [&index](const char* typed) {
            const QList<GuideHit> hits = index.find(QString::fromLatin1(typed), 3);
            return hits.isEmpty() ? QString() : index.guides.at(hits.first().index).slug;
        };
        QCOMPARE(first("my game won't start"), QStringLiteral("fix-a-crash"));
        QCOMPARE(first("minecraft crashes"), QStringLiteral("fix-a-crash"));
        QCOMPARE(first("move from prism launcher"), QStringLiteral("move-in"));
        QCOMPARE(first("keyboard shortcuts"), QStringLiteral("find-your-way"));
        QCOMPARE(first("more memory for java"), QStringLiteral("memory-and-java"));
        QVERIFY(index.find(QStringLiteral("zzqqxy"), 3).isEmpty());
        QVERIFY(index.find(QString(), 3).isEmpty());
        QVERIFY(index.find(QStringLiteral("mods"), 2).size() <= 2);
    }

    void aGuidesPartIsFoundInAnyLanguage()
    {
        const HelpIndex index = readHelpIndex(QByteArrayLiteral(
            R"({"v":1,"version":"2.3.0","articles":[)"
            R"({"slug":"worlds-and-backups","title":"\u4e16\u754c\u3068\u30d0\u30c3\u30af\u30a2\u30c3\u30d7","answer":"a","words":"","heads":[["\u4e16\u754c\u3092\u623b\u3059","back"],["Bad","x\u0022 y"]]},)"
            R"({"slug":"../evil","title":"no"},{"slug":"add-mods","title":"Add mods","answer":"b","l":"en","more":1}]})"));
        QCOMPARE(index.guides.size(), 2);
        QCOMPARE(index.guides.at(0).headings.size(), 1);
        QVERIFY(index.guide(QStringLiteral("add-mods"))->english);
        const QList<GuideHit> hits = index.find(QStringLiteral("\u4e16\u754c\u3092\u623b\u3059"), 3);
        QCOMPARE(hits.size(), 1);
        QCOMPARE(hits.first().at, QStringLiteral("back"));
        QVERIFY(readHelpIndex(QByteArrayLiteral(R"({"v":2,"articles":[{"slug":"a","title":"b"}]})")).empty());
        QVERIFY(readHelpIndex(QByteArrayLiteral("<html>")).empty());
    }

    void aGuidesAddressSaysWhichPortalAsks()
    {
        QCOMPARE(guideUrl(kPage, QString(), QStringLiteral("fix-a-crash"), QStringLiteral("2.2.0"), QStringLiteral("windows"), QString()),
                 QStringLiteral("https://portallauncher.com/help/fix-a-crash#v=2.2.0&os=windows"));
        QCOMPARE(guideUrl(kPage, QStringLiteral("pt-br"), QStringLiteral("add-mods"), QStringLiteral("2.2.0"), QStringLiteral("linux"), QStringLiteral("links")),
                 QStringLiteral("https://portallauncher.com/pt-br/help/add-mods#v=2.2.0&os=linux&at=links"));
        QCOMPARE(guideUrl(kPage, QString(), QStringLiteral("add-mods"), QString(), QString(), QString()), QStringLiteral("https://portallauncher.com/help/add-mods"));
    }

    void noPrismWikiLeft()
    {
        const QString cmake = readFile(QStringLiteral(SOURCE_ROOT "/CMakeLists.txt"));
        QVERIFY(!cmake.isEmpty());
        QVERIFY(!cmake.contains(QLatin1String("prismlauncher.org/wiki")));
        QVERIFY(cmake.contains(QLatin1String("\"https://portallauncher.com/help/%1\"")));
    }
};

QTEST_GUILESS_MAIN(HelpPagesTest)

#include "HelpPages_test.moc"
