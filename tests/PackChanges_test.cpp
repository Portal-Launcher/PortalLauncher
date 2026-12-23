// SPDX-License-Identifier: GPL-3.0-only
#include <QTest>

#include "portalsocial/PackChanges.h"

using namespace PortalSocial;
using Do = PackChange::Do;

namespace {

QString sum(char digit)
{
    return QString(40, QLatin1Char(digit));
}
SnapshotFile file(const char* project, const char* version, char digit, const char* folder = "mods/")
{
    SnapshotFile out;
    out.rel = QString::fromLatin1(folder) + QString::fromLatin1(project) + QStringLiteral(".jar");
    out.sha1 = sum(digit);
    out.projectId = QString::fromLatin1(project);
    out.source = QStringLiteral("modrinth:") + QString::fromLatin1(version);
    return out;
}
PackNow pack(const QList<SnapshotFile>& files, const char* loader = "0.16.9")
{
    return { files, QStringLiteral("fabric"), QString::fromLatin1(loader) };
}
QString said(const QList<PackChange>& changes)
{
    QStringList out;
    for (const PackChange& one : changes)
        out.append(QString::number(static_cast<int>(one.what)) + one.subject());
    return out.join(QLatin1Char(' '));
}

const SnapshotFile kSodium = file("AANobbMI", "sodium01", '1');
const SnapshotFile kSodiumNew = file("AANobbMI", "sodium02", '2');
const SnapshotFile kApi = file("P7dR8mSH", "fabapi01", '3');
const SnapshotFile kIris = file("YL57xq9U", "iris0001", '4');

}  // namespace

class PackChangesTest : public QObject {
    Q_OBJECT

   private slots:
    void whatChangedIsNamed()
    {
        const PackDifference out = packDifference(pack({ kSodium, kApi }), pack({ kSodiumNew, kIris }, "0.17.2"));
        QCOMPARE(said(out.changes), QStringLiteral("2AANobbMI 0YL57xq9U 1P7dR8mSH 3loader"));
        QCOMPARE(out.changes.at(0).wasSha1, kSodium.sha1);
        QCOMPARE(out.changes.at(0).wasVersion, QStringLiteral("sodium01"));
        QCOMPARE(out.changes.at(3).wasVersion, QStringLiteral("0.16.9"));
        QVERIFY(packDifference(pack({ kSodium }), pack({ kSodium })).changes.isEmpty());
    }

    void aFileModrinthDoesNotKnowIsSaidButNotSuggested()
    {
        SnapshotFile own = file("", "", '9');
        own.projectId.clear();
        own.source = QStringLiteral("external");
        own.name = QStringLiteral("Our own mod");
        const PackDifference out = packDifference(pack({ kSodium }), pack({ kSodium, own }));
        QVERIFY(out.changes.isEmpty());
        QCOMPARE(out.unlisted, QStringList{ QStringLiteral("Our own mod") });
        // one that is there on both sides is nothing to talk about
        QVERIFY(packDifference(pack({ own }), pack({ own })).unlisted.isEmpty());
    }

    void onlyWhatIsAPackCounts()
    {
        const PackDifference out = packDifference(pack({}), pack({ file("AANobbMI", "sodium01", '1', "datapacks/") }));
        QVERIFY(out.changes.isEmpty());
    }

    void twoAtOnce()
    {
        const PackChange update = packDifference(pack({ kSodium }), pack({ kSodiumNew })).changes.constFirst();
        const PackChange removal = packDifference(pack({ kSodium }), pack({})).changes.constFirst();
        PackNow now = pack({ kSodium, kApi });
        QCOMPARE(howItStands(update, now), Stands::Fits);
        apply(update, &now);
        QCOMPARE(howItStands(update, now), Stands::Done);
        // Mia updated it, Tom took it out: his is about a version that isn't there any more
        QCOMPARE(howItStands(removal, now), Stands::Differs);
        apply(removal, &now);
        QCOMPARE(howItStands(removal, now), Stands::Done);
        QCOMPARE(howItStands(update, now), Stands::Differs);
        QCOMPARE(now.files.size(), 1);
    }

    void aLoaderOfAnotherKindIsNeverSwapped()
    {
        PackChange change = packDifference(pack({}), pack({}, "0.17.2")).changes.constFirst();
        PackNow now = pack({});
        QCOMPARE(howItStands(change, now), Stands::Fits);
        now.loader = QStringLiteral("neoforge");
        QCOMPARE(howItStands(change, now), Stands::Differs);
    }

    void aTestIsTheSumOfItsChanges()
    {
        const PackChange add = packDifference(pack({}), pack({ kSodium })).changes.constFirst();
        const PackChange update = packDifference(pack({ kSodium }), pack({ kSodiumNew })).changes.constFirst();
        const PackChange back = packDifference(pack({ kSodiumNew }), pack({ kSodium })).changes.constFirst();
        const PackChange gone = packDifference(pack({ kSodiumNew }), pack({})).changes.constFirst();
        QList<PackChange> out = folded({ add, update });
        QCOMPARE(out.size(), 1);
        QCOMPARE(out.constFirst().what, Do::Add);
        QCOMPARE(out.constFirst().sha1, kSodiumNew.sha1);
        QVERIFY(folded({ add, update, gone }).isEmpty());
        QVERIFY(folded({ update, back }).isEmpty());
        out = folded({ update, gone });
        QCOMPARE(out.constFirst().what, Do::Remove);
        QCOMPARE(out.constFirst().wasSha1, kSodium.sha1);
    }

    void whatTheServiceSaysIsNotBelieved()
    {
        const QList<PackChange> all = packDifference(pack({ kSodium, kApi }), pack({ kSodiumNew, kIris }, "0.17.2")).changes;
        for (const PackChange& change : all)
            QCOMPARE(PackChange::read(change.json()), std::optional(change));
        const QJsonObject good = all.constFirst().json();
        const auto with = [&](const char* key, const QJsonValue& value) {
            QJsonObject out = good;
            out.insert(QString::fromLatin1(key), value);
            return PackChange::read(out);
        };
        QVERIFY(!with("project", QStringLiteral("../../ev")));
        QVERIFY(!with("hash", QStringLiteral("x")));
        QVERIFY(!with("type", QStringLiteral("config")));
        QVERIFY(!with("do", QStringLiteral("run")));
        QVERIFY(!with("site", QStringLiteral("elsewhere")));
        QVERIFY(!with("was", QJsonValue()));
        QVERIFY(!with("s", 9));
        QJsonObject loader = all.constLast().json();
        loader.insert(QStringLiteral("version"), QStringLiteral("1/../2"));
        QVERIFY(!PackChange::read(loader));
    }

    static VersionFacts facts(const char* id, const char* project, char digit, const QStringList& loaders)
    {
        VersionFacts out;
        out.versionId = QString::fromLatin1(id);
        out.projectId = QString::fromLatin1(project);
        out.sha1 = sum(digit);
        out.loaders = loaders;
        return out;
    }

    void goingBackIsWhatTheOldVersionHad()
    {
        // The old version as Modrinth has it, whatever anybody wrote down about it.
        RemoteVersion first;
        first.version = 1;
        first.loader = QStringLiteral("fabric");
        first.loaderVersion = QStringLiteral("0.16.9");
        first.modrinthIds = QStringList{ QStringLiteral("sodium01"), QStringLiteral("fabapi01") };
        const QStringList fabric{ QStringLiteral("fabric") };
        const PackNow then = packOf(first, { { QStringLiteral("sodium01"), facts("sodium01", "AANobbMI", '1', fabric) }, { QStringLiteral("fabapi01"), facts("fabapi01", "P7dR8mSH", '3', fabric) } });
        const PackNow last = pack({ kSodiumNew, kIris }, "0.17.2");
        const QList<PackChange> back = packDifference(last, then).changes;
        QCOMPARE(said(back), QStringLiteral("2AANobbMI 0P7dR8mSH 1YL57xq9U 3loader"));
        PackNow now = last;
        for (const PackChange& change : back) {
            QCOMPARE(howItStands(change, now), Stands::Fits);
            // It is an ordinary change, so it can be sent, and taken back in turn.
            QCOMPARE(PackChange::read(change.json()), std::optional(change));
            apply(change, &now);
        }
        QVERIFY(packDifference(then, now).changes.isEmpty());
        // There already.
        QVERIFY(packDifference(then, pack({ kSodium, kApi })).changes.isEmpty());
    }

    void oneVersionInTwoFilesIsOneVersion()
    {
        SnapshotFile other = kSodium;
        other.sha1 = sum('8');
        QVERIFY(packDifference(pack({ kSodium }), pack({ other })).changes.isEmpty());
    }

    void whatAVersionIsIsToldByItsLoaders()
    {
        const auto type = [](const char* loader) { return typeOf(facts("aaaaaaaa", "bbbbbbbb", '1', { QString::fromLatin1(loader) })); };
        QCOMPARE(type("fabric"), QStringLiteral("mod"));
        QCOMPARE(type("neoforge"), QStringLiteral("mod"));
        QCOMPARE(type("iris"), QStringLiteral("shader"));
        QCOMPARE(type("minecraft"), QStringLiteral("resourcepack"));
        QVERIFY(type("datapack").isEmpty());
    }

    void twoWhoWantDifferentThingsClash()
    {
        const PackChange update = packDifference(pack({ kSodium }), pack({ kSodiumNew })).changes.constFirst();
        const PackChange further = packDifference(pack({ kSodiumNew }), pack({ file("AANobbMI", "sodium03", '7') })).changes.constFirst();
        const PackChange other = packDifference(pack({ kSodium }), pack({ file("AANobbMI", "sodium03", '7') })).changes.constFirst();
        const PackChange removal = packDifference(pack({ kSodium }), pack({})).changes.constFirst();
        const PackChange iris = packDifference(pack({}), pack({ kIris })).changes.constFirst();
        QVERIFY(clash(update, other) && clash(other, update));
        QVERIFY(clash(update, removal));
        QVERIFY(!clash(update, update));
        QVERIFY(!clash(update, iris));
        // One that goes on from the other is no quarrel.
        QVERIFY(!clash(update, further) && !clash(further, update));
        const QList<QList<Wish>> found = clashes({ { 1, 0, QStringLiteral("Mia"), update }, { 1, 1, QStringLiteral("Mia"), iris }, { 2, 0, QStringLiteral("Tom"), removal } });
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.constFirst().size(), 2);
        QCOMPARE(found.constFirst().constLast().who, QStringLiteral("Tom"));
    }

    void mineCountsOnTopOfTheirs()
    {
        const PackChange update = packDifference(pack({ kSodium }), pack({ kSodiumNew })).changes.constFirst();
        const PackChange other = packDifference(pack({ kSodium }), pack({ file("AANobbMI", "sodium03", '7') })).changes.constFirst();
        const PackChange removal = packDifference(pack({ kSodium }), pack({})).changes.constFirst();
        const auto lands = [](const PackChange& theirs, const PackChange& mine, const PackNow& start) {
            PackNow now = start;
            apply(theirs, &now);
            const auto said = onTopOf(mine, theirs);
            if (!said || howItStands(*said, now) != Stands::Fits || PackChange::read(said->json()) != said)
                return QStringLiteral("no");
            apply(*said, &now);
            return now.files.isEmpty() ? QStringLiteral("gone") : versionIdOfSource(now.files.constFirst().source);
        };
        QCOMPARE(lands(update, other, pack({ kSodium })), QStringLiteral("sodium03"));
        QCOMPARE(lands(removal, update, pack({ kSodium })), QStringLiteral("sodium02"));
        QCOMPARE(lands(update, removal, pack({ kSodium })), QStringLiteral("gone"));
        QVERIFY(!onTopOf(update, update));
        // Said of the pack as it is: from a test that began at an older version of it.
        const auto said = saidOf(update, pack({ file("AANobbMI", "sodium03", '7') }));
        QVERIFY(said && said->wasSha1 == sum('7') && said->sha1 == kSodiumNew.sha1);
        QCOMPARE(saidOf(update, pack({}))->what, Do::Add);
        QVERIFY(!saidOf(update, pack({ kSodiumNew })));
        QVERIFY(!saidOf(removal, pack({})));
    }
};

QTEST_GUILESS_MAIN(PackChangesTest)

#include "PackChanges_test.moc"
