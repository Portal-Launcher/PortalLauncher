// SPDX-License-Identifier: GPL-3.0-only
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "PrivateServers.h"
#include "minecraft/ServersDat.h"
#include "minecraft/VisitServers.h"
#include "minecraft/sync/SyncServerList.h"
#include "portalsocial/ShareNotes.h"

using PrivateServers::Store;
using PrivateServers::Travel;

namespace {

void put(const QString& path, const QByteArray& bytes)
{
    QVERIFY(QDir().mkpath(QFileInfo(path).path()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

QByteArray bytesOf(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QStringList addressesIn(const QString& serversDat)
{
    QStringList out;
    for (const ServersDat::Entry& entry : ServersDat::read(serversDat))
        out.append(entry.address);
    return out;
}

}  // namespace

class PrivateServersTest : public QObject {
    Q_OBJECT

   private slots:
    void oneFormForAnAddress_data()
    {
        QTest::addColumn<QString>("typed");
        QTest::addColumn<QString>("key");
        const auto row = [](const char* typed, const char* key) { QTest::newRow(typed) << QString(typed) << QString(key); };
        row("play.example.com", "play.example.com");
        row("  Play.Example.COM ", "play.example.com");
        row("play.example.com.", "play.example.com");
        row("play.example.com:25565", "play.example.com");
        row("play.example.com.:25565", "play.example.com");
        row("play.example.com:25566", "play.example.com:25566");
        row("play.example.com:nonsense", "play.example.com");
        row("203.0.113.7", "203.0.113.7");
        row("[2001:DB8::1]:25565", "[2001:db8::1]");
        row("2001:db8::1", "[2001:db8::1]");
        row("[2001:db8::1]:7", "[2001:db8::1]:7");
        row("", "");
        row(":25565", "");
    }
    void oneFormForAnAddress()
    {
        QFETCH(QString, typed);
        QFETCH(QString, key);
        QCOMPARE(PrivateServers::key(typed), key);
        QCOMPARE(PrivateServers::key(key), key);
    }

    void theChoiceIsKept()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath("private-servers.json");
        {
            Store store(file);
            QVERIFY(store.isEmpty());
            QVERIFY(!store.contains("home.example.com"));
            QVERIFY(!QFile::exists(file));
            QSignalSpy changed(&store, &Store::changed);
            QVERIFY(store.set("Home.example.com:25565", true));
            QVERIFY(store.set("home.example.com.", true));
            QCOMPARE(changed.count(), 1);
            QVERIFY(store.set("home.example.com:7", true));
            QString why;
            QVERIFY(!store.set("  ", true, &why));
            QVERIFY(!why.isEmpty());
        }
        Store again(file);
        QVERIFY(again.contains("HOME.example.com"));
        QVERIFY(again.hides("home.example.com:7"));
        QVERIFY(!again.hides("home.example.com:8"));
        QVERIFY(again.hidesHost("home.example.com:8"));
        QVERIFY(!again.hidesHost("example.com"));
        QCOMPARE(again.hosts(), QStringList{ "home.example.com" });
        QVERIFY(again.set("home.example.com", false));
        QVERIFY(!again.contains("home.example.com"));
        QVERIFY(again.contains("home.example.com:7"));
    }

    // Nobody can say which servers are private then, so none goes anywhere.
    void aDamagedListHidesAll()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath("private-servers.json");
        put(file, "{\"servers\": [\"home.exa");
        Store store(file);
        QVERIFY(!store.trouble().isEmpty());
        QVERIFY(!store.isEmpty());
        QVERIFY(store.hides("any.example.com"));
        QVERIFY(store.hidesHost("any.example.com"));
        QVERIFY(!store.contains("any.example.com"));
        QVERIFY(PrivateServers::without({ { "A", "any.example.com" } }, store).isEmpty());

        // A new choice starts a new list and keeps the damaged one beside it.
        QVERIFY(store.set("home.example.com", true));
        QVERIFY(store.trouble().isEmpty());
        QVERIFY(!store.hides("any.example.com"));
        const QStringList kept = QDir(dir.path()).entryList({ "private-servers.json.damaged-*" });
        QCOMPARE(kept.size(), 1);
        QCOMPARE(bytesOf(dir.filePath(kept.first())), QByteArray("{\"servers\": [\"home.exa"));
    }

    void aListIsHandedOnWithoutThem()
    {
        QTemporaryDir dir;
        Store store(dir.filePath("p.json"));
        QVERIFY(store.set("home.example.com", true));
        const QList<ServersDat::Entry> all{ { "One", "one.example.com" }, { "Home", "HOME.example.com:25565" }, { "Two", "two.example.com" } };
        const QList<ServersDat::Entry> out = PrivateServers::without(all, store);
        QCOMPARE(out.size(), 2);
        QCOMPARE(out.at(0).name, QStringLiteral("One"));
        QCOMPARE(out.at(1).name, QStringLiteral("Two"));
    }

    void aNameGoesOutWithoutThem_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("shown");
        const auto row = [](const char* name, const char* shown) { QTest::newRow(name) << QString(name) << QString(shown); };
        row("Cobblestone Nights", "Cobblestone Nights");
        row("  kept as typed ", "  kept as typed ");
        row("home.example.com", "");
        row("Home.Example.com:25570", "");
        row("My pack (home.example.com)", "My pack");
        row("home.example.com - modded", "modded");
        row("Pack home.example.com 1.21", "Pack 1.21");
        // Other servers, however alike.
        row("myhome.example.com", "myhome.example.com");
        row("home.example.com.net", "home.example.com.net");
        row("a.home.example.com", "a.home.example.com");
    }

    void aNameGoesOutWithoutThem()
    {
        QFETCH(QString, name);
        QFETCH(QString, shown);
        QTemporaryDir dir;
        Store store(dir.filePath("p.json"));
        QVERIFY(store.set("home.example.com", true));
        QCOMPARE(PrivateServers::nameWithout(name, store), shown);
    }

    // Since when, and a mark that changes with the choice: what a shared pack goes by to know it has to be sent again.
    void rememberedSinceWhen()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath("p.json");
        Store store(file);
        QCOMPARE(PrivateServers::mark(store), QString());
        const qint64 before = QDateTime::currentMSecsSinceEpoch();
        QVERIFY(store.set("Home.example.com:25565", true));
        QVERIFY(store.since("home.example.com") >= before);
        QCOMPARE(store.since("other.example.com"), 0);
        const QString mark = PrivateServers::mark(store);
        QVERIFY(!mark.isEmpty());
        QVERIFY(!mark.contains("home"));

        const Store again(file);
        QCOMPARE(again.since("home.example.com"), store.since("home.example.com"));
        QCOMPARE(PrivateServers::mark(again), mark);

        QVERIFY(store.set("two.example.com", true));
        QVERIFY(PrivateServers::mark(store) != mark);
        QVERIFY(store.set("two.example.com", false));
        QCOMPARE(PrivateServers::mark(store), mark);
        QVERIFY(store.set("home.example.com", false));
        QCOMPARE(store.since("home.example.com"), 0);
        QCOMPARE(PrivateServers::mark(store), QString());
    }

    // Portal can be closed before the game is whose list a server is to leave.
    void whatWaitsForAGameIsWrittenDown()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath("p.json");
        Store store(file);
        QVERIFY(store.waiting().isEmpty());
        QVERIFY(store.set("home.example.com", true));
        QVERIFY(store.set("two.example.com", true));
        QVERIFY(store.setWaiting({ { "One", "Home.example.com:25565" }, { "Two", "two.example.com" }, { "Two", "not-private.example.com" } }));
        const QList<Store::Waiting> both{ { "One", "home.example.com" }, { "Two", "two.example.com" } };
        QVERIFY(store.waiting() == both);

        Store again(file);
        QVERIFY(again.waiting() == both);
        QVERIFY(again.contains("home.example.com"));
        // Not private any more, so it may stay in every list.
        QVERIFY(again.set("home.example.com", false));
        QVERIFY(Store(file).waiting() == QList<Store::Waiting>{ both.last() });
        QVERIFY(again.setWaiting({}));
        QVERIFY(Store(file).waiting().isEmpty());
        QVERIFY(Store(file).contains("two.example.com"));
    }

    void anExportGoesWithoutThem()
    {
        QTemporaryDir dir;
        const QString list = dir.filePath("minecraft/servers.dat");
        QVERIFY(QDir(dir.path()).mkpath("minecraft"));
        QCOMPARE(ServersDat::mergeAppend(list, { { "One", "one.example.com" }, { "Home", "home.example.com" } }), 2);
        const QByteArray before = bytesOf(list);
        const QString options = dir.filePath("minecraft/options.txt");
        put(options, "fov:0.0\r\nlastServer:home.example.com\r\nlang:en_us\r\n");
        Store store(dir.filePath("p.json"));

        const auto ask = [&](const QString& path, QByteArray* instead) {
            return PrivateServers::travel(path, dir.filePath(path), instead, store);
        };
        QByteArray instead;
        QCOMPARE(ask("minecraft/servers.dat", &instead), Travel::AsItIs);

        QVERIFY(store.set("home.example.com", true));
        QCOMPARE(ask("minecraft/servers.dat", &instead), Travel::Instead);
        QVERIFY(!instead.contains("home.example"));
        put(dir.filePath("out.dat"), instead);
        QCOMPARE(addressesIn(dir.filePath("out.dat")), QStringList{ "one.example.com" });
        // The player's own file is as it was.
        QCOMPARE(bytesOf(list), before);

        QCOMPARE(ask("minecraft/options.txt", &instead), Travel::Instead);
        QCOMPARE(instead, QByteArray("fov:0.0\r\nlastServer:\r\nlang:en_us\r\n"));

        put(dir.filePath("minecraft/servers.dat_old"), "garbage");
        QCOMPARE(ask("minecraft/servers.dat_old", &instead), Travel::LeftOut);
        // What was set aside, damaged or changed, holds the same addresses.
        for (const char* aside : { "servers.dat.bad", "servers.dat.20261222-101500.bad", "servers.dat.changed" }) {
            const QString path = QStringLiteral("minecraft/") + QLatin1String(aside);
            put(dir.filePath(path), before.left(before.size() / 2));
            QCOMPARE(ask(path, &instead), Travel::LeftOut);
            put(dir.filePath(path), before);
            QCOMPARE(ask(path, &instead), Travel::Instead);
            QVERIFY(!instead.contains("home.example"));
        }
        put(dir.filePath("minecraft/options.txt.changed"), "lastServer:home.example.com\n");
        QCOMPARE(ask("minecraft/options.txt.changed", &instead), Travel::Instead);
        QCOMPARE(instead, QByteArray("lastServer:\n"));

        // The agent's file about the server is named after a hash of its address.
        const QByteArray id = QCryptographicHash::hash("server home.example.com:25565", QCryptographicHash::Sha256).toHex().left(24);
        QCOMPARE(ask("minecraft/.portal/stats/server-" + QString::fromLatin1(id) + ".json", &instead), Travel::LeftOut);
        QCOMPARE(ask("minecraft/.portal/stats/server-0123.json", &instead), Travel::AsItIs);

        QCOMPARE(ask("minecraft/XaeroWorldMap/Multiplayer_Home.example.com/null/0_0.zip", &instead), Travel::LeftOut);
        QCOMPARE(ask("minecraft/XaeroWorldMap/Multiplayer_myhome.example.com/0_0.zip", &instead), Travel::AsItIs);
        QCOMPARE(ask("minecraft/mods/a.jar", &instead), Travel::AsItIs);
    }

    void takenOutWithACopyFirst()
    {
        QTemporaryDir dir;
        const QString list = dir.filePath("servers.dat");
        const QString backups = dir.filePath("backups/servers");
        QCOMPARE(PrivateServers::takeOut(list, "home.example.com", backups), 0);
        QCOMPARE(ServersDat::mergeAppend(list, { { "One", "one.example.com" }, { "Home", "Home.example.com:25565" } }), 2);
        const QByteArray before = bytesOf(list);
        QCOMPARE(PrivateServers::takeOut(list, "nobody.example.com", backups), 0);
        QVERIFY(!QDir(backups).exists());

        QCOMPARE(PrivateServers::takeOut(list, "home.example.com", backups), 1);
        QCOMPARE(addressesIn(list), QStringList{ "one.example.com" });
        const QStringList kept = QDir(backups).entryList({ "servers-*.dat" });
        QCOMPARE(kept.size(), 1);
        QCOMPARE(bytesOf(QDir(backups).filePath(kept.first())), before);

        // Without a copy nothing is changed.
        put(dir.filePath("file"), "x");
        QString why;
        const QByteArray now = bytesOf(list);
        QCOMPARE(PrivateServers::takeOut(list, "one.example.com", dir.filePath("file"), &why), -1);
        QVERIFY(!why.isEmpty());
        QCOMPARE(bytesOf(list), now);
        // Nor when the list cannot be read.
        put(list, "garbage");
        QCOMPARE(PrivateServers::takeOut(list, "one.example.com", backups), -1);
        QCOMPARE(bytesOf(list), QByteArray("garbage"));
    }

    // What other instances get of a list: all but the private ones, and nothing new while nobody can say which they are.
    void theSharedListGoesWithoutThem()
    {
        QTemporaryDir dir;
        const QString list = dir.filePath("servers.dat");
        QCOMPARE(ServersDat::mergeAppend(list, { { "One", "one.example.com" }, { "Home", "home.example.com" } }), 2);
        const QByteArray file = bytesOf(list);
        Store store(dir.filePath("p.json"));
        QCOMPARE(Sync::ServersDatMerger::toShare(file, store), std::optional(file));
        QVERIFY(store.set("home.example.com", true));
        const std::optional<QByteArray> out = Sync::ServersDatMerger::toShare(file, store);
        QVERIFY(out.has_value());
        put(dir.filePath("out.dat"), *out);
        QCOMPARE(addressesIn(dir.filePath("out.dat")), QStringList{ "one.example.com" });

        put(dir.filePath("damaged.json"), "{\"servers\": [\"home.exa");
        QVERIFY(!Sync::ServersDatMerger::toShare(file, Store(dir.filePath("damaged.json"))).has_value());
    }

    // Friends keep what they were sent, also when it is gone from this PC's own list since.
    void whatFriendsStillHave()
    {
        QTemporaryDir dir;
        Store store(dir.filePath("p.json"));
        const QList<ServersDat::Entry> all{ { "One", "one.example.com" }, { "Home", "home.example.com" } };
        PortalSocial::ShareNotes notes;
        notes.sentServers(PrivateServers::without(all, store), 1000);
        QCOMPARE(notes.privateSince({}, store), QString());
        QVERIFY(store.set("home.example.com", true));
        notes = PortalSocial::ShareNotes::fromJson(notes.toJson());
        QCOMPARE(notes.privateSince({}, store), QStringLiteral("Home"));
        // The next one goes without it, and then nobody has it any more.
        notes.sentServers(PrivateServers::without(all, store), 2000);
        notes = PortalSocial::ShareNotes::fromJson(notes.toJson());
        QCOMPARE(notes.privateSince(all, store), QString());

        // Notes from before they were written down go by this PC's list.
        PortalSocial::ShareNotes older;
        older.serversAt = 1000;
        older = PortalSocial::ShareNotes::fromJson(older.toJson());
        QCOMPARE(older.privateSince(all, store), QStringLiteral("Home"));
        QCOMPARE(older.privateSince({}, store), QString());
    }

    // The way into a friend's world comes and goes, and everything else in the list stays as the game wrote it.
    void aFriendsWorldIsInTheListForTheVisitOnly()
    {
        QTemporaryDir dir;
        const QString list = dir.filePath("game/servers.dat");
        QVERIFY(QDir().mkpath(dir.filePath("game")));
        {
            ServersDat::File file(list);
            QCOMPARE(file.read(), ServersDat::File::State::Missing);
            file.servers = { { "One", "one.example.com", "aWNvbg==", true }, { "Typed", "127.0.0.1:50000", {}, {}, true } };
            QCOMPARE(file.write(), QString());
        }
        const QByteArray before = bytesOf(list);

        Store hidden(dir.filePath("private-servers.json"));
        const QString kept = dir.filePath("visit-servers.json");
        {
            VisitServers visits(kept, hidden);
            QVERIFY(visits.put(list, "Anna's world", "127.0.0.1:50000"));
            QCOMPARE(addressesIn(list), QStringList({ "127.0.0.1:50000", "one.example.com", "127.0.0.1:50000" }));
            QVERIFY(visits.is("127.0.0.1:50000"));
            QVERIFY(!visits.is("one.example.com"));
            // it goes along with nothing
            QVERIFY(hidden.hides("127.0.0.1:50000"));
            // another visit takes the place of the one before
            QVERIFY(visits.put(list, "Ben's world", "127.0.0.1:50001"));
            QCOMPARE(addressesIn(list), QStringList({ "127.0.0.1:50001", "one.example.com", "127.0.0.1:50000" }));
            QVERIFY(!hidden.contains("127.0.0.1:50000"));
        }
        // Portal ended in between: the next one still knows what it put where
        VisitServers later(kept, hidden);
        QVERIFY(later.is("127.0.0.1:50001"));
        later.takeAll();
        QCOMPARE(bytesOf(list), before);
        QVERIFY(!later.is("127.0.0.1:50001"));
        QVERIFY(!hidden.contains("127.0.0.1:50001"));
        QVERIFY(!QFile::exists(kept));
        later.take(list);
        QCOMPARE(bytesOf(list), before);

        // a list that is none is not touched, and nothing stays behind for it
        const QString damaged = dir.filePath("game/damaged.dat");
        put(damaged, "not a list");
        QVERIFY(!later.put(damaged, "Anna's world", "127.0.0.1:50002"));
        QCOMPARE(bytesOf(damaged), QByteArray("not a list"));
        QVERIFY(!later.is("127.0.0.1:50002"));
        QVERIFY(!hidden.contains("127.0.0.1:50002"));

        // what a newer Portal wrote stays, and nothing new is put anywhere
        put(kept, R"({"version":2,"places":[]})");
        VisitServers older(kept, hidden);
        QVERIFY(!older.put(list, "Anna's world", "127.0.0.1:50003"));
        QCOMPARE(bytesOf(list), before);
        QCOMPARE(bytesOf(kept), QByteArray(R"({"version":2,"places":[]})"));
    }
};

QTEST_GUILESS_MAIN(PrivateServersTest)

#include "PrivateServers_test.moc"
