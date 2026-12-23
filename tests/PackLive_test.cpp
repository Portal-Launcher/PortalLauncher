// SPDX-License-Identifier: GPL-3.0-only
#include <QTest>

#include "portalsocial/PackLive.h"

using namespace PortalSocial;

namespace {

QString sum(char digit)
{
    return QString(40, QLatin1Char(digit));
}
VersionFacts facts(const char* id, const char* project, char digit, const QStringList& games = { QStringLiteral("1.21.1") }, const QStringList& loaders = { QStringLiteral("fabric") })
{
    VersionFacts out;
    out.versionId = QString::fromLatin1(id);
    out.projectId = QString::fromLatin1(project);
    out.sha1 = sum(digit);
    out.gameVersions = games;
    out.loaders = loaders;
    return out;
}
QJsonObject add(int n, const char* project, const char* version, char digit, int madeFor = 3)
{
    return { { "n", n }, { "i", 0 }, { "by", "Mia" }, { "do", "add" }, { "type", "mod" }, { "site", "modrinth" }, { "project", project }, { "version", version }, { "hash", sum(digit) }, { "s", 4 }, { "b", madeFor } };
}
QJsonObject with(QJsonObject item, const char* key, const QJsonValue& value)
{
    item.insert(QString::fromLatin1(key), value);
    return item;
}

const QJsonObject kVersion{ { "version", 3 }, { "ready", true }, { "game_version", "1.21.1" }, { "loader", "fabric" }, { "loader_version", "0.16.9" }, { "modrinth_ids", QJsonArray{ "sodium01", "fabapi01" } } };
const QHash<QString, VersionFacts> kKnown{ { QStringLiteral("sodium01"), facts("sodium01", "AANobbMI", '1') }, { QStringLiteral("sodium02"), facts("sodium02", "AANobbMI", '2') },
                                           { QStringLiteral("fabapi01"), facts("fabapi01", "P7dR8mSH", '3') }, { QStringLiteral("iris0001"), facts("iris0001", "YL57xq9U", '4') } };
const QStringList kListed{ QStringLiteral("AANobbMI"), QStringLiteral("P7dR8mSH"), QStringLiteral("YL57xq9U") };

QStringList ids(const LaidOver& laid)
{
    QStringList out;
    for (const QJsonValue& id : laid.version.value(QStringLiteral("modrinth_ids")).toArray())
        out.append(id.toString());
    out.sort();
    return out;
}

}  // namespace

class PackLiveTest : public QObject {
    Q_OBJECT

   private slots:
    void whatFriendsChangedIsInTheVersion()
    {
        const QJsonObject set{ { "n", 5 }, { "i", 1 }, { "do", "set" }, { "type", "mod" }, { "site", "modrinth" }, { "project", "AANobbMI" }, { "version", "sodium02" }, { "hash", sum('2') },
                               { "was", QJsonObject{ { "version", "sodium01" }, { "hash", sum('1') } } }, { "s", 4 }, { "b", 3 } };
        const QJsonObject gone{ { "n", 6 }, { "i", 0 }, { "do", "remove" }, { "type", "mod" }, { "site", "modrinth" }, { "project", "P7dR8mSH" }, { "was", QJsonObject{ { "hash", sum('3') } } }, { "s", 4 }, { "b", 3 } };
        const LaidOver out = layOver(kVersion, { add(4, "YL57xq9U", "iris0001", '4'), set, gone }, kKnown, kListed);
        QCOMPARE(ids(out), (QStringList{ QStringLiteral("iris0001"), QStringLiteral("sodium02") }));
        QCOMPARE(liveMark(out.live), QStringLiteral("4.0 5.1 6.0"));
        const auto remote = parseRemoteVersion(QJsonDocument(out.version));
        QVERIFY(remote);
        QCOMPARE(remote->live, QStringLiteral("4.0 5.1 6.0"));
        QCOMPARE(remote->liveBy, QStringList{ QStringLiteral("Mia") });
        // The owner's own word is untouched.
        QCOMPARE(remote->version, 3);
    }

    void onlyTheVeryFileThatWasNamed()
    {
        const QJsonObject good = add(4, "YL57xq9U", "iris0001", '4');
        const auto refused = [](const QJsonObject& item, const QStringList& listed = kListed) {
            const LaidOver out = layOver(kVersion, { item }, kKnown, listed);
            return liveMark(out.live).isEmpty() && ids(out) == QStringList{ QStringLiteral("fabapi01"), QStringLiteral("sodium01") };
        };
        QVERIFY(!refused(good));
        QVERIFY(refused(with(good, "hash", sum('5'))));
        QVERIFY(refused(with(good, "project", "AAAAAAAA")));
        QVERIFY(refused(with(good, "version", "unknown1")));
        QVERIFY(refused(with(good, "site", "elsewhere")));
        // Only what counts for everybody; a mere suggestion never gets here.
        QVERIFY(refused(with(good, "s", 0)));
        // Taken down by Modrinth, or not looked at yet.
        QVERIFY(refused(good, { QStringLiteral("AANobbMI") }));
        // Nobody says about themselves that they are in.
        QVERIFY(refused(with(with(good, "s", 0), "laid", true)));
    }

    void theOwnersNewerVersionCounts()
    {
        // The owner moved Sodium themselves, so what a friend said about the old one is over.
        const QJsonObject set{ { "n", 5 }, { "i", 0 }, { "do", "set" }, { "type", "mod" }, { "site", "modrinth" }, { "project", "AANobbMI" }, { "version", "sodium02" }, { "hash", sum('2') },
                               { "was", QJsonObject{ { "hash", sum('8') } } }, { "s", 4 }, { "b", 2 } };
        QVERIFY(liveMark(layOver(kVersion, { set }, kKnown, kListed).live).isEmpty());
        // Or the pack went to another Minecraft: a mod for the old one stays out, and one that runs on both goes in.
        const QJsonObject moved = with(kVersion, "game_version", "1.21.5");
        const QJsonObject iris = add(4, "YL57xq9U", "iris0001", '4', 2);
        QVERIFY(liveMark(layOver(moved, { iris }, kKnown, kListed).live).isEmpty());
        QHash<QString, VersionFacts> known = kKnown;
        known.insert(QStringLiteral("iris0001"), facts("iris0001", "YL57xq9U", '4', { QStringLiteral("1.21.1"), QStringLiteral("1.21.5") }));
        QCOMPARE(liveMark(layOver(moved, { iris }, known, kListed).live), QStringLiteral("4.0"));
        // A mod for another loader never does.
        known.insert(QStringLiteral("iris0001"), facts("iris0001", "YL57xq9U", '4', { QStringLiteral("1.21.5") }, { QStringLiteral("neoforge") }));
        QVERIFY(liveMark(layOver(moved, { iris }, known, kListed).live).isEmpty());
    }

    void whatWasSentTogetherGoesInTogether()
    {
        const QJsonObject iris = add(4, "YL57xq9U", "iris0001", '4');
        // The library it came with is not on Modrinth any more: Iris without it would not start.
        const QJsonObject library = with(with(add(4, "BBBBBBBB", "library1", '6'), "i", 1), "hash", sum('6'));
        LaidOver out = layOver(kVersion, { iris, library }, kKnown, kListed);
        QVERIFY(liveMark(out.live).isEmpty());
        QCOMPARE(ids(out), (QStringList{ QStringLiteral("fabapi01"), QStringLiteral("sodium01") }));
        // Another set beside it is not held up by that.
        out = layOver(kVersion, { library, with(iris, "n", 5) }, kKnown, kListed);
        QCOMPARE(liveMark(out.live), QStringLiteral("5.0"));
        // The owner's version has a part of it already. The rest still comes.
        const QJsonObject api = with(add(4, "P7dR8mSH", "fabapi01", '3'), "i", 1);
        out = layOver(kVersion, { iris, api }, kKnown, kListed);
        QCOMPARE(liveMark(out.live), QStringLiteral("4.0"));
        QCOMPARE(ids(out), (QStringList{ QStringLiteral("fabapi01"), QStringLiteral("iris0001"), QStringLiteral("sodium01") }));
    }

    void afterGoingBackItCountsNoMore()
    {
        const QJsonObject iris = add(4, "YL57xq9U", "iris0001", '4');
        // The owner goes back with version 4. Until that is out everybody keeps it.
        QCOMPARE(liveMark(layOver(kVersion, { with(iris, "u", 4) }, kKnown, kListed).live), QStringLiteral("4.0"));
        QVERIFY(liveMark(layOver(kVersion, { with(iris, "u", 3) }, kKnown, kListed).live).isEmpty());
        QVERIFY(liveMark(layOver(with(kVersion, "version", 5), { with(iris, "u", 4) }, kKnown, kListed).live).isEmpty());
    }

    void aNewerVersionTakesNothingOutUnasked()
    {
        ModrinthShared::Attachment here;
        here.appliedVersion = 3;
        QVERIFY(!wouldLose(here, 4));
        here.live = { with(add(4, "YL57xq9U", "iris0001", '4'), "laid", true) };
        QVERIFY(wouldLose(here, 4));
        QVERIFY(!wouldLose(here, 3));
        // One that never went in is nothing to lose.
        here.live = { add(4, "YL57xq9U", "iris0001", '4') };
        QVERIFY(!wouldLose(here, 4));
    }

    void aPushThatBrokeOffHoldsNobodyUp()
    {
        QJsonObject version{ { "version", 9 }, { "ready", false } };
        QCOMPARE(PortalSocial::versionBefore(version, 8), 8);
        QCOMPARE(PortalSocial::versionBefore(version, -1), 8);
        // Never back behind what is played already.
        QCOMPARE(PortalSocial::versionBefore(version, 9), 0);
        version.insert("ready", true);
        QCOMPARE(PortalSocial::versionBefore(version, 8), 0);
        QCOMPARE(PortalSocial::versionBefore({ { "version", 1 }, { "ready", false } }, -1), 0);
    }

    // A loader nobody ever released would leave the whole pack with a game that does not start.
    void onlyALoaderThereIsGoesIn()
    {
        const QJsonObject loader{ { "n", 6 }, { "i", 0 }, { "do", "loader" }, { "loader", "fabric" }, { "version", "0.17.2" }, { "was", QJsonObject{ { "version", "0.16.9" } } }, { "s", 4 }, { "b", 3 } };
        const LaidOver out = layOver(kVersion, { loader }, kKnown, kListed, { QStringLiteral("0.16.9"), QStringLiteral("0.17.2") });
        QCOMPARE(out.version.value("loader_version").toString(), QStringLiteral("0.17.2"));
        for (const QStringList& there : { QStringList{}, QStringList{ QStringLiteral("0.16.9") } }) {
            const LaidOver without = layOver(kVersion, { loader }, kKnown, kListed, there);
            QCOMPARE(without.version.value("loader_version").toString(), QStringLiteral("0.16.9"));
            QVERIFY(liveMark(without.live).isEmpty());
        }
    }

    // A friend can start a list about somebody else's pack. It must never stand in for the owner's, whichever came first.
    void anotherListAboutThePackIsNoListOfIt()
    {
        const PortalSocial::ListHere owners{ QStringLiteral("owners"), QStringLiteral("pack"), true };
        const PortalSocial::ListHere friends{ QStringLiteral("friends"), QStringLiteral("pack"), false };
        const PortalSocial::ListHere other{ QStringLiteral("other"), QStringLiteral("another"), true };
        for (const QList<PortalSocial::ListHere>& lists : { QList{ owners, friends, other }, QList{ other, friends, owners } }) {
            QCOMPARE(PortalSocial::listOf(lists, "pack", true, {}), QStringLiteral("owners"));
            QCOMPARE(PortalSocial::listOf(lists, "pack", true, "friends"), QStringLiteral("owners"));
            QCOMPARE(PortalSocial::listOf(lists, "pack", false, "owners"), QStringLiteral("owners"));
            QCOMPARE(PortalSocial::listOf(lists, "pack", false, "friends"), QStringLiteral("friends"));
            // Named by no pack, or by one it isn't about.
            QVERIFY(PortalSocial::listOf(lists, "pack", false, {}).isEmpty());
            QVERIFY(PortalSocial::listOf(lists, "pack", false, "other").isEmpty());
        }
        // The owner started none: a friend's is not theirs.
        QVERIFY(PortalSocial::listOf({ friends }, "pack", true, "friends").isEmpty());
    }

    void nothingIsNothing()
    {
        const LaidOver out = layOver(kVersion, {}, kKnown, kListed);
        QVERIFY(liveMark(out.live).isEmpty());
        QCOMPARE(ids(out), (QStringList{ QStringLiteral("fabapi01"), QStringLiteral("sodium01") }));
    }
};

QTEST_GUILESS_MAIN(PackLiveTest)

#include "PackLive_test.moc"
