// SPDX-License-Identifier: GPL-3.0-only
/*
 *  What a move to another Minecraft version does to each mod, worked out from what the sites answered.
 */
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "moveversion/MoveNote.h"
#include "moveversion/MovePlan.h"

using namespace MoveVersion;
using Updates::Build;
using Updates::Have;

namespace {

Have mod(const QString& name, bool off = false)
{
    Have have;
    have.key = QStringLiteral("mr:") + name;
    have.type = QStringLiteral("mod");
    have.title = name;
    have.fileName = name + QStringLiteral("-old.jar");
    have.versionId = name + QStringLiteral("-old");
    have.disabled = off;
    return have;
}

Build build(const QString& name, const QString& game, const QStringList& needs = {})
{
    Build out;
    out.key = QStringLiteral("mr:") + name;
    out.id = name + QLatin1Char('-') + game;
    out.number = QStringLiteral("2.0");
    out.fileName = out.id + QStringLiteral(".jar");
    out.url = QStringLiteral("https://cdn.modrinth.com/") + out.fileName;
    out.size = 1000;
    out.gameVersions = QStringList{ game };
    out.loaders = QStringList{ QStringLiteral("fabric") };
    for (const QString& need : needs)
        out.needs.append({ QStringLiteral("mr:") + need, {}, QStringLiteral("required") });
    return out;
}

Facts facts(const QList<Have>& haves)
{
    Facts out;
    out.target = { QStringLiteral("1.21.4"), QStringLiteral("fabric") };
    out.haves = haves;
    return out;
}

void offer(Facts& facts, const Build& made)
{
    facts.newest.insert(made.key, made);
}

const Item& itemOf(const Plan& plan, const QString& title)
{
    static const Item none;
    for (const Item& item : plan.items) {
        if (item.have.title == title)
            return item;
    }
    return none;
}

const QList<MoveVersion::Version> kVersions{ { "1.21.8", "release" }, { "25w20a", "snapshot" }, { "1.21.4", "release" }, { "1.21.1", "release" }, { "1.21", "release" }, { "1.20.1", "release" }, { "1.19.2", "release" } };

}  // namespace

class MoveVersionTest : public QObject {
    Q_OBJECT

   private slots:
    void tellsReadyFitsAndMissingApart()
    {
        Facts given = facts({ mod("sodium"), mod("lithium"), mod("create") });
        offer(given, build("sodium", "1.21.4"));
        given.current.insert("mr:lithium", build("lithium", "1.21.4"));
        given.current.insert("mr:create", build("create", "1.21.1"));
        const Plan plan = work(given);
        QCOMPARE(itemOf(plan, "sodium").state, State::Ready);
        QVERIFY(!itemOf(plan, "sodium").goesOff);
        QCOMPARE(itemOf(plan, "lithium").state, State::Fits);
        QCOMPARE(itemOf(plan, "create").state, State::None);
        QVERIFY(itemOf(plan, "create").goesOff);
        QCOMPARE(itemOf(plan, "create").why, QString("none"));
        QCOMPARE(plan.known, 3);
        QCOMPARE(plan.running, 2);
        QCOMPARE(plan.off, 1);
        QCOMPARE(plan.bytes, 1000);
    }

    void unknownFilesStayOn()
    {
        Have loose = mod("my-own");
        loose.key = QStringLiteral("file:mod/my-own-old.jar");
        const Plan plan = work(facts({ loose }));
        QCOMPARE(itemOf(plan, "my-own").state, State::Unknown);
        QVERIFY(!itemOf(plan, "my-own").goesOff);
        QCOMPARE(plan.unknown, 1);
        QCOMPARE(plan.known, 0);
    }

    void whatNeedsAMissingModGoesWithIt()
    {
        Facts given = facts({ mod("create"), mod("create-addon"), mod("addon-addon") });
        given.current.insert("mr:create", build("create", "1.21.1"));
        offer(given, build("create-addon", "1.21.4", { "create" }));
        offer(given, build("addon-addon", "1.21.4", { "create-addon" }));
        const Plan plan = work(given);
        QCOMPARE(itemOf(plan, "create-addon").why, QString("needs"));
        QCOMPARE(itemOf(plan, "create-addon").because, QString("create"));
        QCOMPARE(itemOf(plan, "addon-addon").because, QString("create-addon"));
        QCOMPARE(plan.off, 3);
        QCOMPARE(plan.running, 0);
    }

    void bringsWhatANewBuildNeedsAndNothingForOneThatIsOff()
    {
        Facts given = facts({ mod("sodium"), mod("iris", true) });
        offer(given, build("sodium", "1.21.4", { "fabric-api" }));
        offer(given, build("iris", "1.21.4", { "other" }));
        given.needed.insert("mr:fabric-api", build("fabric-api", "1.21.4", { "deeper" }));
        given.needed.insert("mr:deeper", build("deeper", "1.21.4"));
        given.needed.insert("mr:other", build("other", "1.21.4"));
        given.names.insert("mr:fabric-api", { "Fabric API", "fabric-api" });
        const Plan plan = work(given);
        QCOMPARE(plan.extras.size(), 2);
        QCOMPARE(plan.extras.at(0).title, QString("Fabric API"));
        QCOMPARE(plan.extras.at(0).by, QStringList{ "sodium" });
        QCOMPARE(plan.extras.at(1).by, QStringList{ "Fabric API" });
        // One that is off gets its new file as well, and stays off.
        QCOMPARE(itemOf(plan, "iris").state, State::Ready);
        QCOMPARE(plan.known, 1);
        const auto steps = stepsOf(plan, [](const QString&) { return QStringLiteral("mods"); });
        QCOMPARE(steps.size(), 4);
    }

    void aNeedNobodyHasABuildOfSwitchesItOff()
    {
        Facts given = facts({ mod("sodium") });
        offer(given, build("sodium", "1.21.4", { "fabric-api" }));
        given.names.insert("mr:fabric-api", { "Fabric API", "fabric-api" });
        const Plan plan = work(given);
        QCOMPARE(itemOf(plan, "sodium").because, QString("Fabric API"));
        QVERIFY(plan.extras.isEmpty());
        QVERIFY(stepsOf(plan, [](const QString&) { return QStringLiteral("mods"); }).isEmpty());
    }

    void fabricApiIsNoReasonOnNeoForge()
    {
        Facts given = facts({ mod("drops") });
        given.target.loader = QStringLiteral("neoforge");
        Build drops = build("drops", "1.21.4");
        drops.needs.append({ QStringLiteral("P7dR8mSH"), {}, QStringLiteral("required") });
        drops.loaders = QStringList{ QStringLiteral("neoforge") };
        offer(given, drops);
        QVERIFY(!itemOf(work(given), "drops").goesOff);
        given.target.loader = QStringLiteral("fabric");
        QVERIFY(itemOf(work(given), "drops").goesOff);
    }

    void aFileTheSiteDoesNotKnowIsLookedUpByItsProject()
    {
        Have repacked = mod("AANobbMI");
        repacked.hash = QStringLiteral("aa");
        Have known = mod("lithium");
        known.hash = QStringLiteral("bb");
        Have flame = mod("x");
        flame.key = QStringLiteral("cf:238222");
        flame.hash = QStringLiteral("cc");
        const QList<Have> unknown = Updates::unknownByHash({ repacked, known, flame }, { { "bb", build("lithium", "1.21.4") } });
        QCOMPARE(unknown.size(), 1);
        QCOMPARE(unknown.constFirst().key, repacked.key);

        const QByteArray body = R"([
            {"id":"old","project_id":"AANobbMI","version_type":"release","status":"listed","date_published":"2024-06-01T00:00:00Z","game_versions":["1.20.6"],"loaders":["fabric","quilt"],"files":[{"filename":"s-1.jar","url":"u","primary":true}]},
            {"id":"new","project_id":"AANobbMI","version_type":"release","status":"listed","date_published":"2024-08-01T00:00:00Z","game_versions":["1.20.6"],"loaders":["fabric","quilt"],"files":[{"filename":"s-2.jar","url":"u","primary":true}]},
            {"id":"beta","project_id":"AANobbMI","version_type":"beta","status":"listed","date_published":"2024-09-01T00:00:00Z","game_versions":["1.20.6"],"loaders":["fabric"],"files":[{"filename":"s-3.jar","url":"u","primary":true}]},
            {"id":"neo","project_id":"AANobbMI","version_type":"release","status":"listed","date_published":"2024-09-02T00:00:00Z","game_versions":["1.20.6"],"loaders":["neoforge"],"files":[{"filename":"s-4.jar","url":"u","primary":true}]}])";
        const QList<Build> builds = Updates::parseModrinthVersions(body);
        QCOMPARE(builds.size(), 4);
        QCOMPARE(Updates::newestThatFits(builds, "mod", { "1.20.6", "fabric" }, { "release" }).id, QString("new"));
        QCOMPARE(Updates::newestThatFits(builds, "mod", { "1.20.6", "fabric" }, { "release", "beta" }).id, QString("beta"));
        QVERIFY(!Updates::newestThatFits(builds, "mod", { "1.19.2", "fabric" }, { "release" }).valid());
    }

    void twoThatNeedEachOtherStay()
    {
        Facts given = facts({ mod("a"), mod("b") });
        offer(given, build("a", "1.21.4", { "b" }));
        offer(given, build("b", "1.21.4", { "a" }));
        QCOMPARE(work(given).off, 0);
    }

    void onesOnlyAPersonMayDownloadWaitForThem()
    {
        Facts given = facts({ mod("closed") });
        Build closed = build("closed", "1.21.4");
        closed.url.clear();
        offer(given, closed);
        QCOMPARE(itemOf(work(given), "closed").why, QString("hand"));
        QVERIFY(itemOf(work(given), "closed").goesOff);
        given.byHandHere.insert(closed.id);
        QVERIFY(!itemOf(work(given), "closed").goesOff);
    }

    void clashesGoOffAndPacksStay()
    {
        Have pack = mod("faithful");
        pack.type = QStringLiteral("resourcepack");
        Facts given = facts({ mod("rubidium"), pack });
        offer(given, build("rubidium", "1.21.4"));
        given.clashes.insert("mr:rubidium", "It does not start beside Sodium.");
        const Plan plan = work(given);
        QCOMPARE(itemOf(plan, "rubidium").why, QString("clash"));
        QCOMPARE(itemOf(plan, "rubidium").note, QString("It does not start beside Sodium."));
        QCOMPARE(itemOf(plan, "faithful").state, State::None);
        QVERIFY(!itemOf(plan, "faithful").goesOff);
    }

    void withoutALoaderNoModRuns()
    {
        Facts given = facts({ mod("sodium") });
        given.target.loader.clear();
        offer(given, build("sodium", "1.21.4"));
        QVERIFY(itemOf(work(given), "sodium").goesOff);
    }

    void knowsWhichVersionIsNewer()
    {
        QVERIFY(newerThan("1.21.8", "1.21.1", kVersions));
        QVERIFY(!newerThan("1.21.1", "1.21.1", kVersions));
        QVERIFY(!newerThan("1.20.1", "1.21.1", kVersions));
        QVERIFY(newerThan("25w20a", "1.21.4", kVersions));
        QVERIFY(!newerThan("25w20a", "1.21.8", kVersions));
        // Not in the list: the numbers say it, and one that says nothing is taken for newer, which keeps a world out of harm.
        QVERIFY(newerThan("1.22", "1.21.8", kVersions));
        QVERIFY(newerThan("99w01a", "1.21.8", kVersions));
        // A world from before worlds said so can go anywhere.
        QVERIFY(!newerThan("", "1.21.8", kVersions));
        QCOMPARE(listedName("1.21.9 Pre-Release 2"), QString("1.21.9-pre2"));
    }

    void offersReleasesAroundTheOneItHas()
    {
        QCOMPARE(worthAsking(kVersions, "1.21.1"), QStringList({ "1.21.8", "1.21.4", "1.21", "1.20.1", "1.19.2" }));
        // When there are too many, the last of each line goes first.
        QCOMPARE(worthAsking(kVersions, "1.21.1", 1, 2), QStringList({ "1.21.8", "1.21", "1.20.1" }));
        QCOMPARE(worthAsking(kVersions, "gone", 2), QStringList({ "1.21.8", "1.21.4" }));
    }

    void theNoteComesBackAsItWasWritten()
    {
        QTemporaryDir root;
        Note note;
        note.from = { "1.21.1", "NeoForge", "21.1.90" };
        note.to = { "1.21.4", "NeoForge", "21.4.1" };
        note.copyOf = "A pack (1.21.1)";
        note.waiting = { { "create-old.jar", "Create", "mr:create", "none", "No version yet", "https://modrinth.com/mod/create" } };
        note.left = QStringList{ "New World" };
        QVERIFY(note.write(root.path()));
        const Note read = Note::read(root.path());
        QVERIFY(read.valid());
        QCOMPARE(read.from.loaderVersion, note.from.loaderVersion);
        QCOMPARE(read.to.minecraft, note.to.minecraft);
        QCOMPARE(read.copyOf, note.copyOf);
        QCOMPARE(read.waiting.size(), 1);
        QCOMPARE(read.waiting.constFirst().file, QString("create-old.jar"));
        QCOMPARE(read.left, note.left);
        Note::remove(root.path());
        QVERIFY(!Note::read(root.path()).valid());
    }

    void whatWasFoundSinceIsTakenOutAgain()
    {
        QTemporaryDir root;
        const QString mods = root.filePath("mods");
        QVERIFY(QDir().mkpath(mods + "/.index"));
        const auto put = [&mods](const QString& name, const QByteArray& bytes) {
            QFile file(mods + QLatin1Char('/') + name);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(bytes);
        };
        const auto index = [](const QByteArray& file) { return "name = \"A mod\"\nfilename = \"" + file + "\"\nside = \"both\"\n\n[download]\nmode = \"url\"\nurl = \"https://cdn.modrinth.com/a.jar\"\nhash-format = \"sha1\"\nhash = \"ab\"\n\n[update.modrinth]\nmod-id = \"a\"\nversion = \"b\"\n"; };
        put(".index/a.pw.toml", index("a-1.jar"));
        put(".index/stays.pw.toml", index("stays.jar"));
        put("stays.jar", "stays");
        const auto before = Note::indexOf(mods);
        put(".index/a.pw.toml", index("a-2.jar"));
        put("a-2.jar", "new");
        put(".index/library.pw.toml", index("library.jar"));
        put("library.jar.disabled", "new");
        Note note;
        note.to = { "1.21.4", "NeoForge", "21.4.1" };
        note.noteBrought(mods, before);
        QCOMPARE(note.brought.size(), 2);
        QVERIFY(note.write(root.path()));
        QVERIFY(Note::read(root.path()).takeOut(mods));
        QVERIFY(!QFile::exists(mods + "/a-2.jar"));
        QVERIFY(!QFile::exists(mods + "/library.jar.disabled"));
        QVERIFY(QFile::exists(mods + "/stays.jar"));
        QCOMPARE(Note::indexOf(mods), before);
        // A name that leads out of the folder is left alone.
        put("../outside.jar", "x");
        Note bad;
        bad.brought = { { "../outside.jar", "a.pw.toml", {} } };
        QVERIFY(bad.takeOut(mods));
        QVERIFY(QFile::exists(root.filePath("outside.jar")));
    }

    void aBrokenNoteIsNoNote()
    {
        QTemporaryDir root;
        QFile file(Note::fileIn(root.path()));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{ \"to\": [");
        file.close();
        QVERIFY(!Note::read(root.path()).valid());
    }
};

QTEST_GUILESS_MAIN(MoveVersionTest)

#include "MoveVersion_test.moc"
