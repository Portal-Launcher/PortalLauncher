// SPDX-License-Identifier: GPL-3.0-only
#include <QFile>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "portalaccount/Account.h"
#include "portalaccount/AccountStore.h"
#include "portalaccount/People.h"
#include "portalaccount/StatsAgent.h"

using namespace PortalAccount;

namespace {

// An account with nothing but its notes, which is all the agent keeps.
class NotesOnly : public Account {
   public:
    NotesOnly(const QString& path, const QString& id) : m_box(path), m_id(id) {}
    bool signedIn() const override { return true; }
    QString id() const override { return m_id; }
    const QJsonObject& me() const override { return m_none; }
    bool settled() const override { return true; }
    bool revsKnown() const override { return false; }
    const QJsonObject& revs() const override { return m_none; }
    AccountStore& box() override { return m_box; }
    void call(QObject*, const QByteArray&, const QString&, const QJsonObject&, const Callback&) override {}

   private:
    AccountStore m_box;
    QString m_id;
    QJsonObject m_none;
};

Game game(const QString& minecraft, const QString& loader)
{
    Game one;
    one.minecraft = minecraft;
    one.loader = loader;
    return one;
}

}  // namespace

class StatsAgentTest : public QObject {
    Q_OBJECT

   private slots:
    void theJarThisBuildMadeIsTheOneItShips()
    {
        QFile jar(QStringLiteral(PORTAL_STATS_AGENT_JAR));
        QVERIFY2(jar.open(QIODevice::ReadOnly), PORTAL_STATS_AGENT_JAR);
        const QByteArray bytes = jar.readAll();
        QVERIFY(bytes.size() > 1000);
        QVERIFY(StatsAgent::isShipped(bytes));
    }

    void anyOtherJarIsNot()
    {
        QFile jar(QStringLiteral(PORTAL_STATS_AGENT_JAR));
        QVERIFY(jar.open(QIODevice::ReadOnly));
        QByteArray changed = jar.readAll();
        changed[changed.size() / 2] = char(changed[changed.size() / 2] ^ 1);
        QVERIFY(!StatsAgent::isShipped(changed));
        QVERIFY(!StatsAgent::isShipped({}));
        QVERIFY(!StatsAgent::isShipped("PK\x03\x04"));
    }

    void onlyTheJavaItIsCheckedOn()
    {
        for (int major : { 8, 11, 16, 17, 21, 22, 23, 24, 25 })
            QVERIFY2(StatsAgent::javaChecked(major), qPrintable(QString::number(major)));
        for (int major : { 0, 1, 7, 9, 10, 12, 13, 14, 15, 18, 19, 20, 26, 27, 99 })
            QVERIFY2(!StatsAgent::javaChecked(major), qPrintable(QString::number(major)));
    }

    void theServiceCanHoldItBack()
    {
        QVERIFY(StatsAgent::allowedBy({}));
        QVERIFY(StatsAgent::allowedBy({ { "t", "hello" } }));
        QVERIFY(StatsAgent::allowedBy({ { "t", "hello" }, { "statsAgent", true } }));
        QVERIFY(!StatsAgent::allowedBy({ { "t", "hello" }, { "statsAgent", false } }));
    }

    void whatTheLastHelloSaidHoldsForTheNextLaunch()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("accounts.json");
        const QJsonObject no{ { "t", "hello" }, { "statsAgent", false } };
        {
            NotesOnly account(path, "069a79f444e94726a5befca90e38aaf5");
            QVERIFY(StatsAgent::allowed(account, game("1.21.1", "neoforge")));
            StatsAgent::hear(account, no);
            QVERIFY(!StatsAgent::allowed(account, game("1.21.1", "neoforge")));
            // only a hello says it
            StatsAgent::hear(account, { { "t", "pace" } });
            QVERIFY(!StatsAgent::allowed(account, game("1.21.1", "neoforge")));
            account.box().flush();
        }
        {
            // the launcher started again, with no connection: still held back
            NotesOnly again(path, "069a79f444e94726a5befca90e38aaf5");
            QVERIFY(!StatsAgent::allowed(again, game("1.21.1", "neoforge")));
            NotesOnly other(dir.filePath("other.json"), "11111111111111111111111111111111");
            QVERIFY(StatsAgent::allowed(other, game("1.21.1", "neoforge")));
            // a hello that no longer says so lets it in
            StatsAgent::hear(again, { { "t", "hello" } });
            QVERIFY(StatsAgent::allowed(again, game("1.21.1", "neoforge")));
        }
    }

    void whyItStaysOut()
    {
        QCOMPARE(StatsAgent::heldBack(false, 21, true, true, true), QString());
        QCOMPARE(StatsAgent::heldBack(false, 8, true, true, true), QString());
        QVERIFY(StatsAgent::heldBack(true, 21, true, true, true).contains("No Portal agent"));
        QVERIFY(StatsAgent::heldBack(false, 21, true, false, true).contains("service"));
        QVERIFY(StatsAgent::heldBack(false, 0, true, true, true).contains("not known"));
        QVERIFY(StatsAgent::heldBack(false, 26, true, true, true).contains("Java 26"));
        QVERIFY(StatsAgent::heldBack(false, 21, true, true, false).contains("portal-stats-agent.jar"));
        // the instance's own choice is said first, whatever else holds
        QVERIFY(StatsAgent::heldBack(true, 26, false, false, false).contains("No Portal agent"));
    }

    void theArgument()
    {
const QString jar = "C:/Portal/jars/portal-stats-agent.jar";
        QCOMPARE(StatsAgent::argument(jar, game("1.12.2", "Forge")), "-javaagent:" + jar + "=mc=1.12.2,loader=forge");
        QCOMPARE(StatsAgent::argument(jar, game("26.1", "")), "-javaagent:" + jar + "=mc=26.1,loader=vanilla");
        // Java would look for a jar called C:/a
        QCOMPARE(StatsAgent::argument("C:/a=b/portal-stats-agent.jar", game("26.1", "")), QString());
        QVERIFY(StatsAgent::isIn({ "-Xmx4096m", "-javaagent:" + jar + "=mc=26.1,loader=vanilla" }));
        QVERIFY(!StatsAgent::isIn({ "-Xmx4096m", "-javaagent:C:/other.jar" }));
    }

    void onlyTheGamesItWasPlayedWith()
    {
        QVERIFY(StatsAgent::played(game("1.21.1", "NeoForge")));
        QVERIFY(StatsAgent::played(game("26.1", "")));
        QVERIFY(!StatsAgent::played(game("1.6.4", "forge")));
        QVERIFY(!StatsAgent::played(game("", "")));
        QVERIFY(!StatsAgent::played(game("1.21", "neoforge|")));
        QVERIFY(StatsAgent::heldBack(false, 21, false, true, true).contains("not played"));
    }
};

QTEST_GUILESS_MAIN(StatsAgentTest)

#include "StatsAgent_test.moc"
