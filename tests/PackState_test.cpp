// SPDX-License-Identifier: GPL-3.0-only
#include <QTest>

#include "modplatform/modrinth/shared/ModrinthSharedApi.h"
#include "portalsocial/PackState.h"
#include "portalsocial/ShareNotes.h"

using namespace PortalSocial;
using ModrinthShared::ManagedFile;

namespace {

ManagedFile managed(const QString& rel, const QString& source, qint64 size = 1000)
{
    ManagedFile file;
    file.rel = rel;
    file.source = source;
    file.size = size;
    file.sha1 = QStringLiteral("sha-") + rel;
    return file;
}

VersionFacts version(const QString& id, const QString& project, const QString& number, const QString& title = QString())
{
    VersionFacts facts;
    facts.versionId = id;
    facts.projectId = project;
    facts.number = number;
    facts.title = title;
    return facts;
}

RemoteVersion remote(int number, const QStringList& ids, const QList<ExternalFile>& external = {})
{
    RemoteVersion out;
    out.version = number;
    out.modrinthIds = ids;
    out.externalFiles = external;
    return out;
}

ExternalFile external(const QString& name, double size, const QString& type = QStringLiteral("mod"))
{
    ExternalFile file;
    file.name = name;
    file.type = type;
    file.size = size;
    return file;
}

}  // namespace

class PackStateTest : public QObject {
    Q_OBJECT

   private slots:
    void update_state()
    {
        QCOMPARE(updateState(-1, remote(5, {})), UpdateState::NotInstalled);
        QCOMPARE(updateState(-1, std::nullopt), UpdateState::NotInstalled);
        QCOMPARE(updateState(4, std::nullopt), UpdateState::Unknown);
        QCOMPARE(updateState(4, remote(4, {})), UpdateState::UpToDate);
        // Friends changed something since, or took it back.
        RemoteVersion changed = remote(4, {});
        changed.live = QStringLiteral("7.0");
        QCOMPARE(updateState(4, changed), UpdateState::Available);
        QCOMPARE(updateState(4, changed, QStringLiteral("7.0")), UpdateState::UpToDate);
        QCOMPARE(updateState(4, remote(4, {}), QStringLiteral("7.0")), UpdateState::Available);
        QCOMPARE(updateState(4, remote(5, {})), UpdateState::Available);
        QCOMPARE(updateState(0, remote(1, {})), UpdateState::Available);
        // Still being uploaded: whatever is installed stays, nothing is offered.
        RemoteVersion unready = remote(5, {});
        unready.ready = false;
        QCOMPARE(updateState(4, unready), UpdateState::Uploading);
    }

    void a_new_version_of_a_mod_is_an_update_not_an_addition()
    {
        const QList<ManagedFile> installed = { managed("mods/sodium-0.6.9.jar", "modrinth:vOld"), managed("mods/lithium-1.jar", "modrinth:vLith") };
        const QHash<QString, VersionFacts> facts = {
            { "vOld", version("vOld", "P-sodium", "0.6.9") },
            { "vNew", version("vNew", "P-sodium", "0.6.13") },
            { "vLith", version("vLith", "P-lithium", "0.14.3") },
        };
        const QHash<QString, QString> titles = { { "P-sodium", "Sodium" }, { "P-lithium", "Lithium" } };

        const Changes changes = diffAgainstRemote(installed, remote(5, { "vNew", "vLith" }), facts, titles);
        QCOMPARE(changes.added.size(), 0);
        QCOMPARE(changes.removed.size(), 0);
        QCOMPARE(changes.updated.size(), 1);
        QCOMPARE(changes.updated[0].name, QStringLiteral("Sodium"));
        QCOMPARE(changes.updated[0].from, QStringLiteral("0.6.9"));
        QCOMPARE(changes.updated[0].to, QStringLiteral("0.6.13"));
        QCOMPARE(changes.count(), 1);
    }

    void added_and_removed_mods()
    {
        const QList<ManagedFile> installed = { managed("mods/old.jar", "modrinth:vOld"), managed("mods/stay.jar", "modrinth:vStay") };
        const QHash<QString, VersionFacts> facts = {
            { "vOld", version("vOld", "P-old", "1.0") },
            { "vStay", version("vStay", "P-stay", "2.0") },
            { "vNew", version("vNew", "P-new", "3.1") },
        };
        const QHash<QString, QString> titles = { { "P-old", "Old Mod" }, { "P-stay", "Stay" }, { "P-new", "Shiny" } };

        const Changes changes = diffAgainstRemote(installed, remote(2, { "vStay", "vNew" }), facts, titles);
        QCOMPARE(changes.added.size(), 1);
        QCOMPARE(changes.added[0].name, QStringLiteral("Shiny"));
        QCOMPARE(changes.added[0].version, QStringLiteral("3.1"));
        QCOMPARE(changes.added[0].source, QStringLiteral("modrinth"));
        QCOMPARE(changes.removed.size(), 1);
        QCOMPARE(changes.removed[0].name, QStringLiteral("Old Mod"));
        QCOMPARE(changes.removed[0].version, QStringLiteral("1.0"));
        QCOMPARE(changes.updated.size(), 0);
    }

    void the_same_version_is_no_change()
    {
        const QList<ManagedFile> installed = { managed("mods/a.jar", "modrinth:v1") };
        const QHash<QString, VersionFacts> facts = { { "v1", version("v1", "P", "1") } };
        QVERIFY(diffAgainstRemote(installed, remote(2, { "v1" }), facts, { { "P", "A" } }).empty());
    }

    void ids_nobody_knows_still_show_up()
    {
        // The lookup failed, so the new mod can only be called by its id and the old one by its file.
        const QList<ManagedFile> installed = { managed("mods/some-mod-1.0.jar", "modrinth:vOld") };
        const Changes changes = diffAgainstRemote(installed, remote(2, { "vNew" }), {}, {});
        QCOMPARE(changes.added.size(), 1);
        QCOMPARE(changes.added[0].name, QStringLiteral("vNew"));
        QCOMPARE(changes.removed.size(), 1);
        QCOMPARE(changes.removed[0].name, QStringLiteral("some-mod-1.0"));
    }

    void uploaded_files_are_matched_by_name()
    {
        const QList<ManagedFile> installed = { managed("mods/tweaks-0.3.0.jar", "external", 400), managed("resourcepacks/spawn.zip", "external", 5000),
                                               managed("mods/gone.jar", "external", 10) };
        const RemoteVersion next = remote(3, {},
                                          { external("tweaks-0.3.0.jar", 400), external("spawn.zip", 6000, "resourcepack"),
                                            external("brand-new.jar", 123), external("configs.zip", 99, "configs"),
                                            external(ModrinthShared::SHARE_META_FILE_NAME, 12) });
        const Changes changes = diffAgainstRemote(installed, next, {}, {});

        // The config bundle and the fork's metadata are not files of the pack.
        QCOMPARE(changes.added.size(), 1);
        QCOMPARE(changes.added[0].name, QStringLiteral("brand-new"));
        QCOMPARE(changes.added[0].source, QStringLiteral("upload"));
        QCOMPARE(changes.added[0].size, 123.0);
        QCOMPARE(changes.updated.size(), 1);
        QCOMPARE(changes.updated[0].name, QStringLiteral("spawn"));
        QCOMPARE(changes.removed.size(), 1);
        QCOMPARE(changes.removed[0].name, QStringLiteral("gone"));
    }

    void an_unknown_size_is_not_a_change()
    {
        const QList<ManagedFile> installed = { managed("mods/x.jar", "external", -1) };
        QVERIFY(diffAgainstRemote(installed, remote(2, {}, { external("x.jar", 500) }), {}, {}).empty());
        const QList<ManagedFile> sized = { managed("mods/x.jar", "external", 500) };
        QVERIFY(diffAgainstRemote(sized, remote(2, {}, { external("x.jar", -1) }), {}, {}).empty());
    }

    // The owner sent another jar under the same name, and it happens to be exactly as big.
    void another_upload_of_the_same_size_is_a_change()
    {
        ManagedFile here = managed("mods/x.jar", "external", 500);
        here.link = QStringLiteral("https://cdn.modrinth.com/a/x.jar");
        ExternalFile same = external("x.jar", 500);
        same.url = QStringLiteral("https://cdn.modrinth.com/a/x.jar?signed=1");
        QVERIFY(diffAgainstRemote({ here }, remote(2, {}, { same }), {}, {}).empty());
        ExternalFile other = same;
        other.url = QStringLiteral("https://cdn.modrinth.com/b/x.jar?signed=2");
        QCOMPARE(diffAgainstRemote({ here }, remote(2, {}, { other }), {}, {}).updated.size(), 1);
    }

    void lists_are_sorted_by_name()
    {
        const QHash<QString, VersionFacts> facts = { { "a", version("a", "Pa", "1") }, { "b", version("b", "Pb", "1") }, { "c", version("c", "Pc", "1") } };
        const QHash<QString, QString> titles = { { "Pa", "zeta" }, { "Pb", "Alpha" }, { "Pc", "mid" } };
        const Changes changes = diffAgainstRemote({}, remote(1, { "a", "b", "c" }), facts, titles);
        QCOMPARE(changes.added.size(), 3);
        QCOMPARE(changes.added[0].name, QStringLiteral("Alpha"));
        QCOMPARE(changes.added[1].name, QStringLiteral("mid"));
        QCOMPARE(changes.added[2].name, QStringLiteral("zeta"));
    }

    void what_to_look_up()
    {
        const QList<ManagedFile> installed = { managed("mods/a.jar", "modrinth:v1"), managed("mods/b.jar", "external"), managed("mods/c.jar", "modrinth:v2") };
        QCOMPARE(versionIdsToResolve(installed, remote(2, { "v2", "v3", "v1" })), (QStringList{ "v1", "v2", "v3" }));
        QCOMPARE(versionIdOfSource(QStringLiteral("modrinth:abc")), QStringLiteral("abc"));
        QVERIFY(versionIdOfSource(QStringLiteral("external")).isEmpty());
        QVERIFY(versionIdOfSource(QString()).isEmpty());
    }

    void owner_changes_since_the_last_push()
    {
        const auto file = [](const QString& rel, const QString& sha, const QString& project, const QString& name, const QString& version) {
            SnapshotFile out;
            out.rel = rel;
            out.sha1 = sha;
            out.source = project.isEmpty() ? QStringLiteral("external") : QStringLiteral("modrinth:v-") + sha;
            out.projectId = project;
            out.name = name;
            out.version = version;
            out.size = 100;
            return out;
        };
        const QList<SnapshotFile> before = { file("mods/create-6.0.4.jar", "c1", "Pc", "Create", "6.0.4"), file("mods/jade.jar", "j1", "Pj", "Jade", "15.9"),
                                             file("mods/tweaks-0.3.0.jar", "t1", "", "tinsley-tweaks", ""), file("mods/map.jar", "m1", "Pm", "Xaero's Minimap", "25.2.0") };
        const QList<SnapshotFile> after = { file("mods/create-6.0.6.jar", "c2", "Pc", "Create", "6.0.6"), file("mods/jade.jar", "j1", "Pj", "Jade", "15.9"),
                                            file("mods/tweaks-0.3.0.jar", "t2", "", "tinsley-tweaks", ""), file("mods/chunky.jar", "k1", "Pk", "Chunky", "1.4.23") };
        const Changes changes = diffSnapshots(before, after);

        QCOMPARE(changes.added.size(), 1);
        QCOMPARE(changes.added[0].name, QStringLiteral("Chunky"));
        QCOMPARE(changes.removed.size(), 1);
        QCOMPARE(changes.removed[0].name, QStringLiteral("Xaero's Minimap"));
        QCOMPARE(changes.updated.size(), 2);
        // Create has a new file name and a new version: one update. tinsley-tweaks kept its name and changed inside.
        QCOMPARE(changes.updated[0].name, QStringLiteral("Create"));
        QCOMPARE(changes.updated[0].from, QStringLiteral("6.0.4"));
        QCOMPARE(changes.updated[0].to, QStringLiteral("6.0.6"));
        QCOMPARE(changes.updated[1].name, QStringLiteral("tinsley-tweaks"));
        QVERIFY(diffSnapshots(before, before).empty());
    }

    void joining_what_a_friend_plays()
    {
        PackRef mine;
        mine.packId = "p1";
        mine.instanceId = "inst-1";
        mine.name = "Tinsley VS SERVER";
        mine.memberIds = { "novaa", "me" };
        mine.membersKnown = true;
        mine.server = "play.tinsley.example";

        PackRef twin;  // another pack with the same name, which the friend is not in
        twin.packId = "p2";
        twin.instanceId = "inst-2";
        twin.name = "Tinsley VS SERVER";
        twin.memberIds = { "other" };
        twin.membersKnown = true;

        PackRef unread;
        unread.packId = "p3";
        unread.instanceId = "inst-3";
        unread.name = "Not read yet";

        InviteRef invite;
        invite.inviteId = "p9";
        invite.packId = "p9";
        invite.name = "Skyblock but cursed";

        const QList<PackRef> packs = { twin, mine, unread };
        const QList<InviteRef> invites = { invite };

        // A member of my pack, playing it, is joinable with my copy and its server.
        PlayingMatch match = matchPlaying("novaa", "Tinsley VS SERVER", packs, invites);
        QVERIFY(match.joinable());
        QCOMPARE(match.instanceId, QStringLiteral("inst-1"));
        QCOMPARE(match.packId, QStringLiteral("p1"));
        QCOMPARE(match.server, QStringLiteral("play.tinsley.example"));
        QVERIFY(match.inviteId.isEmpty());

        // Names are compared without regard to case or padding.
        QCOMPARE(matchPlaying("novaa", "  tinsley vs server ", packs, invites).instanceId, QStringLiteral("inst-1"));

        // Somebody who is not in the pack is not offered it, even with the same name.
        QVERIFY(!matchPlaying("stranger", "Tinsley VS SERVER", packs, invites).joinable());
        // A Portal friend is in no list of Modrinth's: the mark of the pack says it, by any name, and only for that player.
        const QString mark = PortalSocial::sharedMark(packs.first().packId, "aa-11");
        QCOMPARE(matchPlaying("aa11", "Another name", packs, invites, mark).instanceId, packs.first().instanceId);
        QCOMPARE(matchPlaying("aa11", "Another name", packs, invites, mark).server, packs.first().server);
        QVERIFY(!matchPlaying("bb22", "Another name", packs, invites, mark).joinable());
        QVERIFY(!matchPlaying("aa11", "Another name", {}, invites, mark).joinable());
        QCOMPARE(PortalSocial::sharedMark({}, "aa11"), QString());

        // A pack whose members are unknown is never guessed at.
        QVERIFY(!matchPlaying("novaa", "Not read yet", packs, invites).joinable());

        // An invite of mine to the pack by that name.
        match = matchPlaying("juniper", "skyblock but cursed", packs, invites);
        QVERIFY(match.joinable());
        QVERIFY(match.instanceId.isEmpty());
        QCOMPARE(match.inviteId, QStringLiteral("p9"));
        QCOMPARE(match.packId, QStringLiteral("p9"));

        // An installed copy wins over an invite to the same pack.
        invite.name = "Tinsley VS SERVER";
        QCOMPARE(matchPlaying("novaa", "Tinsley VS SERVER", packs, { invite }).instanceId, QStringLiteral("inst-1"));

        QVERIFY(!matchPlaying("novaa", "", packs, invites).joinable());
        QVERIFY(!matchPlaying("novaa", "Something else", packs, invites).joinable());
    }

    void notes_survive_being_written_down()
    {
        ShareNotes notes;
        notes.link = QStringLiteral("https://modrinth.com/share/abc");
        notes.linkMadeAt = 1000;
        notes.linkDays = 3;
        notes.linkMaxUses = 5;
        notes.lastPushAt = 2000;
        notes.serversAt = 1500;
        notes.snapshotVersion = 4;
        SnapshotFile file;
        file.rel = QStringLiteral("mods/sodium.jar");
        file.sha1 = QStringLiteral("aa");
        file.size = 123;
        file.source = QStringLiteral("modrinth:v1");
        file.projectId = QStringLiteral("p1");
        file.name = QStringLiteral("Sodium");
        file.version = QStringLiteral("0.6.9");
        notes.snapshot = { file };

        notes.held = { { "voicechat/client.toml", "What looks like a password on line 12" } };
        notes.letGo = { "discord.json" };
        const ShareNotes back = ShareNotes::fromJson(notes.toJson());
        QCOMPARE(back.held.size(), 1);
        QCOMPARE(back.held.first().path, notes.held.first().path);
        QCOMPARE(back.held.first().why, notes.held.first().why);
        QCOMPARE(back.letGo, notes.letGo);
        QCOMPARE(back.link, notes.link);
        QCOMPARE(back.linkDays, 3);
        QCOMPARE(back.linkMaxUses, 5);
        QCOMPARE(back.lastPushAt, 2000.0);
        QCOMPARE(back.serversAt, 1500.0);
        QCOMPARE(back.snapshotVersion, 4);
        QCOMPARE(back.snapshot.size(), 1);
        QCOMPARE(back.snapshot.first().projectId, QStringLiteral("p1"));
        QCOMPARE(back.snapshot.first().size, 123);
        // Three days after it was made.
        QCOMPARE(back.linkExpires(), 1000.0 + 3 * 86400000.0);

        // Nothing written down means nothing is claimed.
        const ShareNotes empty = ShareNotes::fromJson("not json");
        QCOMPARE(empty.linkExpires(), 0.0);
        QCOMPARE(empty.snapshotVersion, -1);
        QVERIFY(empty.snapshot.isEmpty());
    }

    void a_snapshot_holds_what_a_push_sends()
    {
        ScanResult scan;
        ScannedFile sodium;
        sodium.rel = QStringLiteral("mods/sodium-0.6.9.jar");
        sodium.fileName = QStringLiteral("sodium-0.6.9.jar");
        sodium.type = QStringLiteral("mod");
        sodium.size = 900;
        sodium.sha1 = QStringLiteral("aa");
        ScannedFile tweaks = sodium;
        tweaks.rel = QStringLiteral("mods/my-tweaks.jar");
        tweaks.fileName = QStringLiteral("my-tweaks.jar");
        tweaks.sha1 = QStringLiteral("bb");
        ScannedFile off = sodium;
        off.rel = QStringLiteral("mods/minimap.jar.disabled");
        off.fileName = QStringLiteral("minimap.jar.disabled");
        off.sha1.clear();
        off.disabled = true;
        scan.files = { sodium, tweaks, off };

        Classification known;
        known.versionBySha1.insert(QStringLiteral("aa"), QStringLiteral("v1"));
        known.facts.insert(QStringLiteral("v1"), version("v1", "p1", "0.6.9"));
        known.titles.insert(QStringLiteral("p1"), QStringLiteral("Sodium"));

        const QList<ManifestRow> rows = buildManifestRows(scan, known);
        QCOMPARE(rows.size(), 3);
        QCOMPARE(rows.at(0).source, QStringLiteral("modrinth"));
        QCOMPARE(rows.at(0).name, QStringLiteral("Sodium"));
        // Friends fetch it themselves, so it costs nothing to upload, but the file is still 900 bytes.
        QCOMPARE(rows.at(0).size, 0.0);
        QCOMPARE(rows.at(0).fileSize, 900.0);
        QCOMPARE(rows.at(1).source, QStringLiteral("upload"));
        QCOMPARE(rows.at(2).source, QStringLiteral("disabled"));
        QCOMPARE(rows.at(2).name, QStringLiteral("minimap"));
        QCOMPARE(hashesOf(scan), QStringList({ "aa", "bb" }));
        QCOMPARE(optionalKeyOf(rows.at(0)), QStringLiteral("p1"));
        QCOMPARE(optionalKeyOf(rows.at(1)), QStringLiteral("my-tweaks.jar"));

        // What is switched off is not part of the pack, so it is not in the snapshot either.
        const QList<SnapshotFile> snapshot = snapshotOf(rows);
        QCOMPARE(snapshot.size(), 2);
        QCOMPARE(snapshot.at(0).source, QStringLiteral("modrinth:v1"));
        QCOMPARE(snapshot.at(0).size, 900);
        QCOMPARE(snapshot.at(1).source, QStringLiteral("external"));

        // Nor is what the owner keeps to themselves, by its project or by its file.
        QList<ManifestRow> kept = rows;
        markLeftOut(kept, { "p1", "minimap.jar.disabled" });
        QVERIFY(kept.at(0).leftOut && !kept.at(1).leftOut && !kept.at(2).leftOut);
        QCOMPARE(snapshotOf(kept).size(), 1);
        markLeftOut(kept, { "my-tweaks.jar" });
        QVERIFY(!kept.at(0).leftOut && kept.at(1).leftOut);

        // The same pack later: Sodium moved on, the tweaks are gone, a new mod came in.
        QList<SnapshotFile> later = snapshot;
        later[0].sha1 = QStringLiteral("cc");
        later[0].version = QStringLiteral("0.6.13");
        later.removeAt(1);
        SnapshotFile added;
        added.rel = QStringLiteral("mods/chunky.jar");
        added.sha1 = QStringLiteral("dd");
        added.source = QStringLiteral("external");
        added.name = QStringLiteral("chunky");
        later.append(added);
        const Changes changes = diffSnapshots(snapshot, later);
        QCOMPARE(changes.updated.size(), 1);
        QCOMPARE(changes.updated.first().from, QStringLiteral("0.6.9"));
        QCOMPARE(changes.updated.first().to, QStringLiteral("0.6.13"));
        QCOMPARE(changes.added.size(), 1);
        QCOMPARE(changes.added.first().name, QStringLiteral("chunky"));
        QCOMPARE(changes.removed.size(), 1);
    }

    void unpushed_changes()
    {
        QVERIFY(!hasUnpushedChanges(QString(), QStringLiteral("abc")));
        QVERIFY(!hasUnpushedChanges(QStringLiteral("abc"), QStringLiteral("abc")));
        QVERIFY(hasUnpushedChanges(QStringLiteral("abc"), QStringLiteral("abd")));
    }
};

QTEST_GUILESS_MAIN(PackStateTest)

#include "PackState_test.moc"
