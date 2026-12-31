// SPDX-License-Identifier: GPL-3.0-only
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

#include <functional>

#include "GZip.h"
#include "evenings/Evening.h"
#include "evenings/YearBook.h"

using namespace Portal::Evenings;

namespace {

constexpr qint64 second = 1000;
constexpr qint64 minute = 60 * second;
constexpr qint64 hour = 60 * minute;
constexpr qint64 T = 1'700'000'000'000;

const QString mia = QStringLiteral("069a79f444e94726a5befca90e38aaf5");
const QString juniper = QStringLiteral("853c80ef3c3749fdaa49938b674adae6");

qint64 at(int month, int day, int h, int m = 0)
{
    return QDateTime(QDate(2026, month, day), QTime(h, m), QTimeZone::utc()).toMSecsSinceEpoch();
}

QString server(const char* text)
{
    return QStringLiteral("[20:00:00] [Server thread/INFO]: ") + QLatin1String(text);
}

QString connecting(const char* where)
{
    return QStringLiteral("[20:00:00] [Server Connector #1/INFO]: Connecting to ") + QLatin1String(where);
}

const QString kStart = QStringLiteral("[20:00:00] [Server thread/INFO]: Starting integrated minecraft server version 1.21.1");

Evening evening(const QString& instance, qint64 start, qint64 seconds, const QList<Place>& places = {}, const QList<Person>& with = {})
{
    Evening out;
    out.instance = instance;
    out.start = start;
    out.seconds = seconds;
    out.pack = instance.toUpper();
    out.places = places;
    out.with = with;
    return out;
}

Played played(const QString& instance, qint64 start, qint64 seconds, const QString& ended = QStringLiteral("closed"), const Evening* record = nullptr)
{
    Played out;
    out.instance = instance;
    out.start = start;
    out.seconds = seconds;
    out.ended = ended;
    out.record = record;
    return out;
}

void writeFile(const QString& path, const QByteArray& data)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}

QByteArray readFile(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

}  // namespace

class EveningsTest : public QObject {
    Q_OBJECT

   private slots:
    void trackKnowsTheWorldAndWhoCame()
    {
        Track track;
        track.setOwn({ QStringLiteral("11111111-1111-1111-1111-111111111111") }, { QStringLiteral("Steve") });
        track.line(kStart, T);
        QVERIFY(track.inOwnWorld());
        track.line(QStringLiteral("[20:01:00] [User Authenticator #1/INFO]: UUID of player Mia is 069a79f4-44e9-4726-a5be-fca90e38aaf5"), T + minute);
        const auto came = track.line(server("Mia joined the game"), T + minute);
        QCOMPARE(came.id, mia);
        QCOMPARE(came.name, QStringLiteral("Mia"));
        // The player themselves, and what somebody only wrote in the chat.
        QVERIFY(track.line(server("Steve joined the game"), T + minute).name.isEmpty());
        QVERIFY(track.line(QStringLiteral("[20:02:00] [Render thread/INFO]: [CHAT] Juniper joined the game"), T + 2 * minute).name.isEmpty());
        track.line(server("Mia left the game"), T + 11 * minute);
        track.line(server("Stopping server"), T + 12 * minute);
        QVERIFY(!track.inOwnWorld());
        // The world says its name while it is saved, after the game has left it.
        track.line(server("Saving chunks for level 'ServerLevel[Home]'/minecraft:overworld"), T + 12 * minute);

        const Evening out = track.of(T, T + 20 * minute, {}, {});
        QCOMPARE(out.places.size(), 1);
        QCOMPARE(out.places.first().kind, Place::Kind::World);
        QCOMPARE(out.places.first().name, QStringLiteral("Home"));
        QCOMPARE(out.places.first().seconds, qint64(12 * 60));
        QCOMPARE(out.with.size(), 1);
        QCOMPARE(out.with.first().id, mia);
        QCOMPARE(out.with.first().from, T + minute);
        QVERIFY(out.with.first().seconds >= 600 && out.with.first().seconds <= 660);
        QVERIFY(track.nameless().isEmpty());
    }

    void trackLeavesOutTheTimeTheyWereAway()
    {
        Track track;
        for (const qint64 when : { T, T + minute, T + 2 * minute, T + 10 * minute })
            track.sees(mia, QStringLiteral("Mia"), when);
        const Evening out = track.of(T, T + hour, {}, {});
        QCOMPARE(out.with.size(), 1);
        QCOMPARE(out.with.first().seconds, qint64(4 * 60));
        // Another stretch of the same game: a PC that slept makes two sessions of it.
        QCOMPARE(track.of(T + 9 * minute, T + hour, {}, {}).with.first().seconds, qint64(60));
        QVERIFY(track.of(T + 30 * minute, T + hour, {}, {}).with.isEmpty());
    }

    void trackWaitsForAnId()
    {
        Track track;
        track.line(kStart, T);
        QVERIFY(track.line(server("Mia joined the game"), T).id.isEmpty());
        QCOMPARE(track.nameless(), QStringList{ QStringLiteral("Mia") });
        QVERIFY(track.of(T, T + hour, {}, {}).with.isEmpty());
        track.named(QStringLiteral("mia"), mia);
        QVERIFY(track.nameless().isEmpty());
        const Evening out = track.of(T, T + hour, {}, {});
        QCOMPARE(out.with.size(), 1);
        QCOMPARE(out.with.first().name, QStringLiteral("Mia"));
        QCOMPARE(out.with.first().seconds, qint64(3600));
    }

    void trackTellsServersApart()
    {
        Track track;
        track.line(connecting("play.somewhere.net, 25570"), T);
        track.line(connecting("192.168.1.4, 25565"), T + 10 * minute);
        track.line(connecting("127.0.0.1, 50123"), T + 30 * minute);
        track.hostIs(QStringLiteral("069a79f4-44e9-4726-a5be-fca90e38aaf5"));
        track.line(QStringLiteral("[20:45:00] [Render thread/INFO] [com.mojang.realmsclient.RealmsMainScreen]: Trying a realm"), T + 60 * minute - second);
        track.line(connecting("52.10.20.30, 25565"), T + 60 * minute);
        track.over(T + 100 * minute);

        const Evening out = track.of(T, T + 2 * hour, {}, {});
        QCOMPARE(out.places.size(), 4);
        // The longest first.
        QCOMPARE(out.places.at(0).kind, Place::Kind::Realms);
        QVERIFY(out.places.at(0).name.isEmpty());
        QCOMPARE(out.places.at(1).kind, Place::Kind::Friend);
        QCOMPARE(out.places.at(1).host, mia);
        QCOMPARE(out.places.at(2).kind, Place::Kind::Server);
        QVERIFY2(out.places.at(2).name.isEmpty(), "an address at home is nobody's business");
        QCOMPARE(out.places.at(3).name, QStringLiteral("play.somewhere.net:25570"));

        const Evening hidden = track.of(T, T + 2 * hour, [](const QString& host) { return host.startsWith(QLatin1String("play.somewhere.net")); }, {});
        for (const Place& place : hidden.places)
            QVERIFY(place.name.isEmpty());
    }

    void trackForgetsTheWrongDoor()
    {
        Track track;
        track.line(connecting("play.somewhere.net, 25565"), T);
        track.line(QStringLiteral("[20:00:30] [Server Connector #1/ERROR]: Couldn't connect to server"), T + 30 * second);
        track.line(connecting("other.somewhere.net, 25565"), T + minute);
        track.line(QStringLiteral("[20:01:05] [Render thread/WARN]: Client disconnected with reason: Banned"), T + minute + 5 * second);
        QVERIFY(track.of(T, T + hour, {}, {}).places.isEmpty());
    }

    void friendsComeFirstInACrowd()
    {
        Track track;
        track.line(connecting("play.somewhere.net, 25565"), T);
        for (int i = 0; i < 24; i++) {
            for (int m = 0; m < 5; m++)
                track.sees(QStringLiteral("%1").arg(i, 32, 10, QLatin1Char('0')), QStringLiteral("P%1").arg(i), T + m * minute);
        }
        track.sees(mia, QStringLiteral("Mia"), T);
        const Evening out = track.of(T, T + hour, {}, [](const QString& id) { return id == mia; });
        QCOMPARE(out.with.size(), kPeople);
        QCOMPARE(out.with.first().id, mia);
        QCOMPARE(out.others, 5);
    }

    void addressesArePublicOnes()
    {
        QCOMPARE(addressOf(QStringLiteral("Play.Somewhere.net."), 25565), QStringLiteral("play.somewhere.net"));
        QCOMPARE(addressOf(QStringLiteral("play.somewhere.net"), 1234), QStringLiteral("play.somewhere.net:1234"));
        QVERIFY(addressOf(QStringLiteral("10.0.0.1"), 1234).isEmpty());
        QVERIFY(addressOf(QStringLiteral("nas.local"), 25565).isEmpty());
    }

    void aWorldIsOnlyNamedWhenItIsCertain()
    {
        const Place place{ Place::Kind::World, {}, QStringLiteral("New World"), {}, T, 600 };
        const WorldThere old{ QStringLiteral("New World"), QStringLiteral("New World"), T - hour, T - 100 * hour };
        const WorldThere played{ QStringLiteral("New World (1)"), QStringLiteral("New World"), T + 5 * minute, T - 50 * hour };
        const WorldThere later{ QStringLiteral("New World (2)"), QStringLiteral("New World"), T + 5 * hour, T + 4 * hour };

        Evening one = evening(QStringLiteral("a"), T, 600, { place });
        settleWorlds(one, { old, played, later });
        QCOMPARE(one.places.first().folder, QStringLiteral("New World (1)"));

        // Two that fit: neither.
        WorldThere twin = played;
        twin.folder = QStringLiteral("Copy");
        Evening two = evening(QStringLiteral("a"), T, 600, { place });
        settleWorlds(two, { played, twin });
        QVERIFY(two.places.first().folder.isEmpty());
    }

    void logsAreReadOverMidnight()
    {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        QByteArray packed;
        const QByteArray text =
            "[23:50:00] [Server thread/INFO]: Starting integrated minecraft server version 1.21.1\n"
            "[23:55:00] [User Authenticator #1/INFO]: UUID of player Mia is 069a79f4-44e9-4726-a5be-fca90e38aaf5\n"
            "[23:55:00] [Server thread/INFO]: Mia joined the game\n"
            "[00:09:59] [Server thread/INFO]: Saving chunks for level 'ServerLevel[Home]'/minecraft:overworld\n"
            "[00:10:00] [Server thread/INFO]: Stopping server\n";
        QVERIFY(GZip::zip(text, packed));
        writeFile(folder.filePath(QStringLiteral("2026-01-05-1.log.gz")), packed);
        writeFile(folder.filePath(QStringLiteral("notes.txt")), text);

        // Logs are in the PC's own time.
        const qint64 from = QDateTime(QDate(2026, 1, 5), QTime(23, 50)).toMSecsSinceEpoch();
        Track track;
        readLogs(track, folder.path(), from);
        const Evening out = track.of(from, from + hour, {}, {});
        QCOMPARE(out.places.size(), 1);
        QCOMPARE(out.places.first().name, QStringLiteral("Home"));
        QCOMPARE(out.places.first().from, from);
        QCOMPARE(out.places.first().seconds, qint64(20 * 60));
        QCOMPARE(out.with.size(), 1);

        // What is older than what was asked for is not even opened.
        Track none;
        readLogs(none, folder.path(), from + 72 * hour);
        QVERIFY(none.isEmpty());
        Track nowhere;
        readLogs(nowhere, folder.filePath(QStringLiteral("gone")), from);
        QVERIFY(nowhere.isEmpty());
    }

    void aShortBreakIsTheSameSitting()
    {
        const QList<Played> all{ played("a", T + hour, 1800), played("a", T, 1800), played("b", T, 60), played("a", T + 5 * hour, 600, "crashed") };
        const QList<Sitting> out = sittingsOf(all, T, T + 24 * hour);
        QCOMPARE(out.size(), 3);
        QCOMPARE(out.at(0).instance, QStringLiteral("a"));
        QCOMPARE(out.at(0).seconds, qint64(3600));
        QCOMPARE(out.at(0).end, T + 90 * minute);
        QCOMPARE(out.at(2).crashes, QList<qint64>{ T + 5 * hour + 10 * minute });

        const QList<Sitting> packs = packsOf(out);
        QCOMPARE(packs.size(), 2);
        QCOMPARE(packs.at(0).instance, QStringLiteral("a"));
        QCOMPARE(packs.at(0).seconds, qint64(4200));
        QCOMPARE(packs.at(0).times, 2);
        QCOMPARE(packs.at(0).crashes.size(), 1);
    }

    void midnightCutsInTwo()
    {
        const qint64 start = at(1, 5, 23);
        const qint64 midnight = at(1, 6, 0);
        const Evening record = evening(QStringLiteral("a"), start, 7200, { { Place::Kind::World, "w", "W", {}, start, 7200 } },
                                       { { mia, "Mia", 1200, midnight - 10 * minute, midnight + 10 * minute } });
        const QList<Played> all{ played("a", start, 7200, "crashed", &record) };
        const QList<Sitting> before = sittingsOf(all, at(1, 5, 0), midnight);
        const QList<Sitting> after = sittingsOf(all, midnight, at(1, 7, 0));
        QCOMPARE(before.size(), 1);
        QCOMPARE(after.size(), 1);
        for (const Sitting& half : { before.first(), after.first() }) {
            QCOMPARE(half.seconds, qint64(3600));
            QCOMPARE(half.places.first().seconds, qint64(3600));
            QCOMPARE(half.with.first().seconds, qint64(600));
        }
        // It crashed once, on the second day.
        QVERIFY(before.first().crashes.isEmpty());
        QCOMPARE(after.first().crashes.size(), 1);
        QVERIFY(sittingsOf(all, at(1, 7, 0), at(1, 8, 0)).isEmpty());
    }

    void anEveningEndsAtFive()
    {
        const QTimeZone zone = QTimeZone::utc();
        QCOMPARE(dayOf(at(1, 6, 4, 59), zone), QDate(2026, 1, 5));
        QCOMPARE(dayOf(at(1, 6, 5), zone), QDate(2026, 1, 6));
        QCOMPARE(endOfEvening(at(1, 5, 23), zone), at(1, 6, 5));
        QCOMPARE(endOfEvening(at(1, 6, 2), zone), at(1, 6, 5));
    }

    void anHourKnowsItsDays()
    {
        // The 5th and the 12th of January 2026 are Mondays.
        const QList<Played> all{ played("a", at(1, 5, 20, 30), 3600), played("b", at(1, 12, 20), 600), played("a", at(1, 6, 20), 600) };
        const auto days = daysOfHour(all, 20, QTimeZone::utc());
        QCOMPARE(days.size(), 2);
        QCOMPARE(days.at(0), qMakePair(at(1, 12, 0), qint64(600)));
        QCOMPARE(days.at(1), qMakePair(at(1, 5, 0), qint64(1800)));
        QCOMPARE(daysOfHour(all, 21, QTimeZone::utc()).size(), 1);
        QVERIFY(daysOfHour(all, 6 * 24 + 23, QTimeZone::utc()).isEmpty());
    }

    void eveningsWithSomebody()
    {
        const Place world{ Place::Kind::World, "w", "W", {}, at(1, 5, 20), 3600 };
        const Place onServer{ Place::Kind::Server, {}, "play.somewhere.net", {}, at(1, 7, 20), 3600 };
        const Person she{ mia, "Mia", 600, at(1, 5, 20), at(1, 5, 21) };
        const QList<Evening> all{ evening("a", at(1, 5, 20), 3600, { world }, { she }), evening("a", at(1, 5, 22), 3600, { world }, { she }),
                                  evening("b", at(1, 7, 20), 3600, { onServer }, { she, { juniper, "Juniper", 60, 0, 0 } }) };
        // One the record knows better, and one from before it was kept.
        const QHash<QString, QList<Meeting>> meetings{ { mia, { { "a", "A", at(1, 5, 20), at(1, 5, 21) }, { "a", "A", at(1, 3, 20), at(1, 3, 20, 15) } } } };
        const auto out = togetherWith(all, meetings, QTimeZone::utc());
        QCOMPARE(out.size(), 2);
        const Together us = out.value(mia);
        QCOMPARE(us.evenings, 3);
        QCOMPARE(us.first, at(1, 3, 20));
        QCOMPARE(us.last, at(1, 7, 21));
        QCOMPARE(us.seconds, qint64(3 * 600 + 15 * 60));
        QCOMPARE(us.packs.size(), 2);
        QCOMPARE(us.packs.first().instance, QStringLiteral("a"));
        QCOMPARE(us.packs.first().evenings, 2);
        // A server is not a world of the two of them.
        QCOMPARE(us.worlds.size(), 1);
        QCOMPARE(us.worlds.first().evenings, 1);
        QCOMPARE(out.value(juniper).evenings, 1);
        QCOMPARE(togetherWith(all, meetings, QTimeZone::utc(), juniper).size(), 1);
    }

    void theBookComesBackAsItWas()
    {
        QTemporaryDir folder;
        const QString path = folder.filePath(QStringLiteral("portal-evenings.json"));
        const Evening one = evening("a", T, 3600, { { Place::Kind::World, "w", "W", {}, T, 3000 }, { Place::Kind::Friend, {}, {}, mia, T, 600 } }, { { mia, "Mia", 600, T, T + hour } });
        const First diamond{ T, "a", "A", "server", "k", "play.somewhere.net" };

        Book book(path);
        book.load();
        QVERIFY(book.put(one));
        QVERIFY(!book.put(one));
        QVERIFY(book.first(juniper, "diamond", diamond));
        First later = diamond;
        later.at = T + hour;
        QVERIFY(!book.first(juniper, "diamond", later));
        book.setLooked(T);
        QVERIFY(book.ready());
        writeFile(path, book.toBytes());

        Book again(path);
        again.load();
        QVERIFY(!again.later());
        QCOMPARE(again.all().size(), 1);
        QVERIFY(again.all().first() == one);
        QVERIFY(again.find("a", T));
        QVERIFY(!again.find("a", T + 1));
        QCOMPARE(again.looked(), T);
        QVERIFY(again.firstOf(juniper, "diamond") == diamond);
        QVERIFY(!again.firstOf(mia, "diamond"));

        QVERIFY(again.hide([](const QString& host) { return host == QLatin1String("play.somewhere.net"); }));
        QVERIFY(again.firstOf(juniper, "diamond")->name.isEmpty());
        QVERIFY(!again.toBytes().contains("somewhere"));
    }

    void theBookOfALaterPortalIsLeftAlone()
    {
        QTemporaryDir folder;
        const QString path = folder.filePath(QStringLiteral("portal-evenings.json"));
        QJsonObject root = QJsonDocument::fromJson([] {
                               Book book(QString{});
                               book.put(evening("a", T, 60));
                               return book.toBytes();
                           }()).object();
        root.insert(QStringLiteral("formatVersion"), Book::kFormat + 1);
        const QByteArray bytes = QJsonDocument(root).toJson();
        writeFile(path, bytes);
        Book book(path);
        book.load();
        QVERIFY(book.later());
        QCOMPARE(book.all().size(), 1);
        QVERIFY(!book.ready());
        QCOMPARE(readFile(path), bytes);
    }

    void aDamagedBookIsSetAside()
    {
        QTemporaryDir folder;
        const QString path = folder.filePath(QStringLiteral("portal-evenings.json"));
        writeFile(path, "{\"formatVersion\": 1, \"even");
        Book book(path);
        book.load();
        QVERIFY(book.all().isEmpty());
        QVERIFY(!QFile::exists(path));
        QCOMPARE(QDir(folder.path()).entryList(QDir::Files).size(), 1);
        QVERIFY(book.ready());
    }

    void aYearIsAskedForOnceADay()
    {
        const QTimeZone zone = QTimeZone::utc();
        const QJsonObject body{ { "year", 2026 } };
        YearBook book(QString{});
        const qint64 now = at(6, 10, 20);
        QVERIFY(book.due("p", 2026, now, zone));
        book.put("p", 2026, { now - hour, body });
        QVERIFY(!book.due("p", 2026, now, zone));
        QVERIFY(book.due("p", 2026, now + 24 * hour, zone));
        QVERIFY2(book.due("p", 2026, now - 2 * hour, zone), "a clock that was set back");
        // A past year once more a fortnight after it was over, and then never again.
        book.put("p", 2025, { at(1, 5, 0), body });
        QVERIFY(book.due("p", 2025, now, zone));
        book.put("p", 2025, { at(1, 16, 0), body });
        QVERIFY(!book.due("p", 2025, now, zone));
        QVERIFY(book.due("someone", 2025, now, zone));
    }

    void aYearIsKeptWithoutWhatIsNotShown()
    {
        QJsonArray mods;
        for (int i = 0; i < 40; i++)
            mods.append(QJsonObject{ { "slug", QString::number(i) } });
        const QJsonObject slim = YearBook::slim({ { "year", 2026 }, { "seconds", 7200 }, { "mods", mods }, { "hours", mods },
                                                  { "days", QJsonArray{ QJsonObject{ { "seconds", 60 } }, QJsonObject{ { "seconds", 0 } } } },
                                                  { "advancements", QJsonObject{ { "count", 90 }, { "list", QJsonArray{ 1, 2 } } } } });
        QCOMPARE(slim.value("seconds").toInt(), 7200);
        QCOMPARE(slim.value("mods").toArray().size(), 12);
        QCOMPARE(slim.value("daysPlayed").toInt(), 1);
        QCOMPARE(slim.value("advancementCount").toInt(), 90);
        QVERIFY(!slim.contains("hours"));
        QVERIFY(!slim.contains("days"));
    }

    void theYearsComeBackUnlessForgotten()
    {
        QTemporaryDir folder;
        const QString path = folder.filePath(QStringLiteral("portal-years.json"));
        const YearBook::Copy copy{ T, { { "year", 2026 } } };
        YearBook book(path);
        book.load();
        book.put("p", 2026, copy);
        book.put("q", 2026, copy);
        QVERIFY(book.ready());
        writeFile(path, book.toBytes());

        YearBook again(path);
        again.load();
        QVERIFY(again.copy("p", 2026) == copy);
        QVERIFY(again.forget("p"));
        QVERIFY(!again.forget("p"));
        QCOMPARE(again.copy("p", 2026).at, qint64(0));
        QVERIFY(again.copy("q", 2026) == copy);
        QVERIFY(again.forget({}));

        writeFile(path, "{\"formatVersion\": 2, \"accounts\": {}}");
        YearBook later(path);
        later.load();
        QVERIFY(later.later());
        QVERIFY(!later.ready());
    }
};

QTEST_GUILESS_MAIN(EveningsTest)

#include "Evenings_test.moc"
