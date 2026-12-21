// SPDX-License-Identifier: GPL-3.0-only
#include <QDirIterator>
#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <QTest>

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
        for (const QString& name : { "Java-settings", "Worlds", "Loader-mods", "Zip-import", "Launcher-import", "Servers-management",
                                     "Resource-packs", "Game-Options-management", "Language-settings", "modrinth-managed-pack" }) {
            const QString article = helpArticle(QString::fromLatin1(name));
            QVERIFY2(helpArticles().contains(article), qPrintable(name));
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
