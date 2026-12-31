// SPDX-License-Identifier: GPL-3.0-only
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QTest>

#include "portalaccount/SameMods.h"

using namespace PortalAccount;

class SameModsTest : public QObject {
    Q_OBJECT

    static QString sum(int n) { return QStringLiteral("%1").arg(n, 40, 16, QLatin1Char('0')); }

    static WorldMod mod(const QString& id, const QString& version, int hash, WorldMod::Side side = WorldMod::Side::Both)
    {
        WorldMod out;
        out.file = id + "-" + version + ".jar";
        out.id = id;
        out.name = id;
        out.version = version;
        out.sha1 = sum(hash);
        out.sha512 = QString(128, QLatin1Char('a'));
        out.size = 1000 + hash;
        out.side = side;
        return out;
    }

    static QString salt(int n) { return QStringLiteral("%1").arg(n, 32, 16, QLatin1Char('0')); }

    static WorldMods world(int mods)
    {
        WorldMods out;
        out.minecraft = "1.21.1";
        out.loader = "fabric";
        out.loaderVersion = "0.16.10";
        out.salt = salt(1);
        out.shared = sharedMark("AbCdEfGh", out.salt);
        for (int i = 0; i < mods; i++)
            out.mods.append(mod(QStringLiteral("mod%1").arg(i), "1.0", i));
        return out;
    }

    static ModsHeard::State hearAll(ModsHeard& heard, const QList<QByteArray>& messages)
    {
        for (const QByteArray& one : messages)
            heard.hear(one);
        return heard.state();
    }

    // A list of one mod whose fields are what the test says.
    static ModsHeard::State withMod(const QJsonObject& changes)
    {
        QJsonObject one{ { "f", "a.jar" }, { "h", sum(1) }, { "z", 10 } };
        for (auto it = changes.begin(); it != changes.end(); ++it)
            one.insert(it.key(), it.value());
        ModsHeard heard;
        heard.hear(R"({"t":"mods","count":1,"minecraft":"1.21.1","loader":"fabric"})");
        return heard.hear(QJsonDocument(QJsonObject{ { "t", "mods.more" }, { "mods", QJsonArray{ one } } }).toJson());
    }

   private slots:
    void aListArrivesAsItWasTold_data()
    {
        QTest::addColumn<int>("mods");
        QTest::newRow("none") << 0;
        QTest::newRow("one") << 1;
        QTest::newRow("a pack") << 400;
        QTest::newRow("the most there can be") << ModsHeard::kMods;
    }
    void aListArrivesAsItWasTold()
    {
        QFETCH(int, mods);
        const WorldMods told = world(mods);
        const QList<QByteArray> messages = tellMods(told);
        QVERIFY(!messages.isEmpty());
        for (const QByteArray& one : messages)
            QVERIFY(one.size() <= ModsHeard::kMessage);
        ModsHeard heard;
        QCOMPARE(hearAll(heard, messages), ModsHeard::State::Whole);
        QCOMPARE(heard.world(), told);
    }
    void thePackAndItsScriptsAreToldToo()
    {
        WorldMods told = world(2);
        told.pack = "modrinth:AbCd1234:Ef56";
        told.packVersion = "1.4";
        told.rules = kNoRules;
        ModsHeard heard;
        QCOMPARE(hearAll(heard, tellMods(told)), ModsHeard::State::Whole);
        QCOMPARE(heard.world(), told);
        QVERIFY(samePack(told.pack, "modrinth:AbCd1234:other"));
        QVERIFY(!samePack(told.pack, "flame:AbCd1234:Ef56"));
        QVERIFY(!samePack({}, {}));
        // An odd one is as good as none, and the list still counts.
        told.pack = "modrinth:../x:https://example.com";
        told.rules = "abc";
        ModsHeard odd;
        QCOMPARE(hearAll(odd, tellMods(told)), ModsHeard::State::Whole);
        QCOMPARE(odd.world().pack, QString());
        QCOMPARE(odd.world().packVersion, QString());
        QCOMPARE(odd.world().rules, QString());
    }
    void tooManyAreNotTold() { QVERIFY(tellMods(world(ModsHeard::kMods + 1)).isEmpty()); }

    void aFileNameIsOnlyAFileName_data()
    {
        QTest::addColumn<QString>("name");
        for (const char* bad : { "", ".jar", "a.zip", "a.jar.exe", "../a.jar", "..\\a.jar", "x/a.jar", "C:a.jar", "C:\\a.jar", "a.jar:x.jar", "con.jar", "CON.x.jar", "Lpt1.jar",
                                 "nul .jar", ".hidden.jar", " a.jar", "a\n.jar", "a?.jar" })
            QTest::newRow(bad) << QString::fromLatin1(bad);
        QTest::newRow("turned around") << QStringLiteral("a") + QChar(0x202E) + QStringLiteral("rar.jar");
        QTest::newRow("long") << QString(300, QLatin1Char('a')) + ".jar";
        QTest::newRow("a device by another digit") << QStringLiteral("com") + QChar(0xB9) + QStringLiteral(".jar");
    }
    void aFileNameIsOnlyAFileName()
    {
        QFETCH(QString, name);
        QCOMPARE(withMod({ { "f", name } }), ModsHeard::State::Bad);
    }
    void ordinaryNamesAreFine()
    {
        for (const char* good : { "a.jar", "Sodium Extra-1.0+mc1.21.jar", "[1.21] x (2).JAR", "console.jar", "common-lib.jar" })
            QCOMPARE(withMod({ { "f", good } }), ModsHeard::State::Whole);
    }

    void whatIsNotAListIsNoList()
    {
        QCOMPARE(withMod({ { "h", "" } }), ModsHeard::State::Bad);
        QCOMPARE(withMod({ { "h", sum(1).toUpper().replace('0', 'G') } }), ModsHeard::State::Bad);
        QCOMPARE(withMod({ { "h5", "ab" } }), ModsHeard::State::Bad);
        QCOMPARE(withMod({ { "z", 0 } }), ModsHeard::State::Bad);
        QCOMPARE(withMod({ { "z", -5 } }), ModsHeard::State::Bad);
        QCOMPARE(withMod({ { "z", 1e300 } }), ModsHeard::State::Bad);
        QCOMPARE(withMod({ { "z", "10" } }), ModsHeard::State::Bad);
        QCOMPARE(withMod({ { "f", QJsonArray{ "a.jar" } } }), ModsHeard::State::Bad);

        const auto first = [](const QByteArray& message) {
            ModsHeard heard;
            return heard.hear(message);
        };
        QCOMPARE(first("hello"), ModsHeard::State::Bad);
        QCOMPARE(first("[]"), ModsHeard::State::Bad);
        QCOMPARE(first(R"({"t":"mods.more","mods":[]})"), ModsHeard::State::Bad);
        QCOMPARE(first(R"({"t":"mods","count":-1,"minecraft":"1.21.1"})"), ModsHeard::State::Bad);
        QCOMPARE(first(R"({"t":"mods","count":3001,"minecraft":"1.21.1"})"), ModsHeard::State::Bad);
        QCOMPARE(first(R"({"t":"mods","count":1,"minecraft":"../../x"})"), ModsHeard::State::Bad);
        QCOMPARE(first(R"({"t":"mods","count":1,"minecraft":"1.21.1","loader":"evil"})"), ModsHeard::State::Bad);
        QCOMPARE(first(R"({"t":"mods","count":1,"minecraft":"1.21.1","loaderVersion":"a/b"})"), ModsHeard::State::Bad);
        QCOMPARE(first(R"({"t":"mods","count":1,"minecraft":"1.21.1","shared":"abc"})"), ModsHeard::State::Bad);
        QCOMPARE(first(QByteArray(ModsHeard::kMessage + 1, ' ')), ModsHeard::State::Bad);
        QCOMPARE(first(R"({"t":"mods","count":0,"minecraft":"1.21.1"})"), ModsHeard::State::Whole);
    }

    void moreThanWasSaidIsBad()
    {
        QList<QByteArray> messages = tellMods(world(3));
        ModsHeard twice;
        twice.hear(messages.first());
        QCOMPARE(twice.hear(messages.first()), ModsHeard::State::Bad);
        // and stays so
        QCOMPARE(twice.hear(messages.last()), ModsHeard::State::Bad);
        QVERIFY(twice.world().mods.isEmpty());

        ModsHeard more;
        more.hear(R"({"t":"mods","count":2,"minecraft":"1.21.1"})");
        QCOMPARE(more.hear(messages.last()), ModsHeard::State::Bad);
    }
    void oneNameTwiceIsBad()
    {
        WorldMods twice = world(2);
        twice.mods[1].file = twice.mods[0].file.toUpper();
        ModsHeard heard;
        QCOMPARE(hearAll(heard, tellMods(twice)), ModsHeard::State::Bad);
    }
    void wordsAreShownAsOnePlainLine()
    {
        WorldMods told = world(1);
        told.mods[0].name = QStringLiteral("Nice\nmod") + QChar(0x202E) + QString(500, QLatin1Char('x'));
        ModsHeard heard;
        QCOMPARE(hearAll(heard, tellMods(told)), ModsHeard::State::Whole);
        const QString name = heard.world().mods[0].name;
        QVERIFY(name.startsWith(QLatin1String("Nicemodxxx")));
        QCOMPARE(name.size(), 100);
    }
    // Bytes changed at random: never a crash, and what is taken is still only what it may be.
    void damageIsNeverTakenForAList()
    {
        QRandomGenerator dice(20261221);
        const QList<QByteArray> messages = tellMods(world(20));
        for (int round = 0; round < 3000; round++) {
            ModsHeard heard;
            for (QByteArray one : messages) {
                for (int i = dice.bounded(4); i > 0; i--)
                    one[dice.bounded(int(one.size()))] = char(dice.bounded(256));
                heard.hear(one);
            }
            if (heard.state() != ModsHeard::State::Whole)
                continue;
            for (const WorldMod& mod : heard.world().mods) {
                QVERIFY(!mod.file.contains('/') && !mod.file.contains('\\') && !mod.file.contains(':'));
                QCOMPARE(mod.sha1.size(), 40);
            }
        }
    }

    void theSameIsTheSame()
    {
        const QList<WorldMod> mods = world(5).mods;
        QVERIFY(compareMods(mods, mods).same());
        QVERIFY(compareMods({}, {}).same());
    }
    void whatStandsInTheWay()
    {
        const QList<WorldMod> theirs{ mod("create", "6.0", 1), mod("jade", "2.0", 2), mod("sodium", "0.6", 3, WorldMod::Side::Client), mod("backups", "1", 4, WorldMod::Side::Server),
                                      mod("cloth-config", "15", 5) };
        const QList<WorldMod> mine{ mod("create", "5.1", 11), mod("minimap", "1", 12, WorldMod::Side::Client), mod("farmers", "1", 13), mod("cloth_config", "15", 15) };
        const ModsApart apart = compareMods(theirs, mine);
        QCOMPARE(apart.missing.size(), 1);
        QCOMPARE(apart.missing[0].id, "jade");
        QCOMPARE(apart.changed.size(), 1);
        QCOMPARE(apart.changed[0].theirs.version, "6.0");
        QCOMPARE(apart.changed[0].mine.version, "5.1");
        QCOMPARE(apart.onlyLooks.size(), 1);
        QCOMPARE(apart.onlyLooks[0].id, "sodium");
        QCOMPARE(apart.extra.size(), 1);
        QCOMPARE(apart.extra[0].id, "farmers");
        QCOMPARE(apart.inTheWay(), 2);
        QVERIFY(!apart.same());
    }
    // A jar that says nothing about itself is known by its bytes alone.
    void aNamelessModIsKnownByItsBytes()
    {
        WorldMod plain = mod("x", "1", 1);
        plain.id.clear();
        WorldMod renamed = plain;
        renamed.file = "other.jar";
        QVERIFY(compareMods({ plain }, { renamed }).same());
        renamed.sha1 = sum(2);
        const ModsApart apart = compareMods({ plain }, { renamed });
        QCOMPARE(apart.missing.size(), 1);
        QCOMPARE(apart.extra.size(), 1);
    }
    void aMarkSaysNothingByItself()
    {
        QCOMPARE(sharedMark("a", salt(1)), sharedMark("a", salt(1)));
        QVERIFY(sharedMark("a", salt(1)) != sharedMark("b", salt(1)));
        // Two friends who compare what they were told learn nothing from it.
        QVERIFY(sharedMark("a", salt(1)) != sharedMark("a", salt(2)));
        QVERIFY(!sharedMark("AbCdEfGh", salt(1)).contains("AbCdEfGh"));
        QVERIFY(sharedMark({}, salt(1)).isEmpty());
        QVERIFY(sharedMark("a", {}).isEmpty());
    }
    void aHostMayKeepItsListToItself()
    {
        ModsHeard heard;
        QCOMPARE(heard.hear(tellNoMods()), ModsHeard::State::None);
        QVERIFY(heard.world().mods.isEmpty());
    }
    void aListThatIsStillBeingMadeIsWaitedFor()
    {
        ModsHeard heard;
        QCOMPARE(heard.hear(tellModsSoon()), ModsHeard::State::Waiting);
        QVERIFY(heard.soon());
        QCOMPARE(hearAll(heard, tellMods(world(2))), ModsHeard::State::Whole);
        // For ever is no answer.
        ModsHeard never;
        never.hear(tellModsSoon());
        QCOMPARE(never.hear(tellModsSoon()), ModsHeard::State::Bad);
    }
    void whatAFriendSays()
    {
        using Kind = FriendSays::Kind;
        QCOMPARE(readFriend(askMods()).kind, Kind::AskMods);
        QCOMPARE(readFriend(tellGetting(40)).kind, Kind::Getting);
        QCOMPARE(readFriend(tellGetting(40)).percent, 40);
        QCOMPARE(readFriend(R"({"t":"something new"})").kind, Kind::Other);
        for (const char* bad : { "", "hello", "[]", "{}", R"({"t":5})", R"({"t":"getting"})", R"({"t":"getting","percent":-1})", R"({"t":"getting","percent":101})", R"({"t":"getting","percent":"5"})" })
            QCOMPARE(readFriend(bad).kind, Kind::Bad);
        QCOMPARE(readFriend(R"({"t":"mods?","x":")" + QByteArray(2000, 'a') + R"("})").kind, Kind::Bad);
    }
};

QTEST_GUILESS_MAIN(SameModsTest)

#include "SameMods_test.moc"
