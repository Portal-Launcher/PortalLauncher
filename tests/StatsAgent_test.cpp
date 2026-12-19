// SPDX-License-Identifier: GPL-3.0-only
#include <QFile>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "portalaccount/Account.h"
#include "portalaccount/AccountStore.h"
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
            QVERIFY(StatsAgent::allowed(account));
            StatsAgent::hear(account, no);
            QVERIFY(!StatsAgent::allowed(account));
            // only a hello says it
            StatsAgent::hear(account, { { "t", "pace" } });
            QVERIFY(!StatsAgent::allowed(account));
            account.box().flush();
        }
        {
            // the launcher started again, with no connection: still held back
            NotesOnly again(path, "069a79f444e94726a5befca90e38aaf5");
            QVERIFY(!StatsAgent::allowed(again));
            NotesOnly other(dir.filePath("other.json"), "11111111111111111111111111111111");
            QVERIFY(StatsAgent::allowed(other));
            // a hello that no longer says so lets it in
            StatsAgent::hear(again, { { "t", "hello" } });
            QVERIFY(StatsAgent::allowed(again));
        }
    }

    void whyItStaysOut()
    {
        QCOMPARE(StatsAgent::heldBack(false, 21, true, true), QString());
        QCOMPARE(StatsAgent::heldBack(false, 8, true, true), QString());
        QVERIFY(StatsAgent::heldBack(true, 21, true, true).contains("No Portal agent"));
        QVERIFY(StatsAgent::heldBack(false, 21, false, true).contains("service"));
        QVERIFY(StatsAgent::heldBack(false, 0, true, true).contains("not known"));
        QVERIFY(StatsAgent::heldBack(false, 26, true, true).contains("Java 26"));
        QVERIFY(StatsAgent::heldBack(false, 21, true, false).contains("portal-stats-agent.jar"));
        // the instance's own choice is said first, whatever else holds
        QVERIFY(StatsAgent::heldBack(true, 26, false, false).contains("No Portal agent"));
    }

    void theArgument()
    {
        QCOMPARE(StatsAgent::argument("C:/Portal/jars/portal-stats-agent.jar"), QStringLiteral("-javaagent:C:/Portal/jars/portal-stats-agent.jar"));
    }
};

QTEST_GUILESS_MAIN(StatsAgentTest)

#include "StatsAgent_test.moc"
