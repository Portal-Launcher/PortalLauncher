// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>

#include "SocialJson.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"

// What a shared pack's state means, worked out from facts the launcher already has:
// the attachment on disk, the newest version the service lists, and what Modrinth
// says the version ids are. No network and no windows, so it can be tested.
namespace PortalSocial {

// Where a joined pack stands against the owner's newest version.
enum class UpdateState {
    // The first download never finished (applied version is -1).
    NotInstalled,
    UpToDate,
    Available,
    // The owner's newest push is still uploading; keep what is installed.
    Uploading,
    // Nothing is known about the owner's version (offline, signed out).
    Unknown
};
// `live` is which changes of friends are laid over the version that is here (PackLive).
UpdateState updateState(int appliedVersion, const std::optional<RemoteVersion>& remote, const QString& live = {});

// What changed between two states of a pack, in the shape the page lists.
struct Change {
    QString name;
    QString version;
    // "modrinth" when friends download it from Modrinth, "upload" when it is a file the owner sends.
    QString source;
    double size = 0;
};
struct Replaced {
    QString name;
    QString from;
    QString to;
};
struct Changes {
    QList<Change> added;
    QList<Replaced> updated;
    QList<Change> removed;

    int count() const { return static_cast<int>(added.size() + updated.size() + removed.size()); }
    bool empty() const { return count() == 0; }
};

// A file of a pack as it was when the owner pushed it. Written next to the instance by the
// launcher at push time, since the service keeps no list the owner could compare against.
struct SnapshotFile {
    QString rel;
    QString sha1;
    qint64 size = -1;
    // "modrinth:<versionId>" or "external"
    QString source;
    // Which project it is, when Modrinth knows; a new version of it is an update, not a new mod.
    QString projectId;
    QString name;
    QString version;
};

// What the owner has changed since the last push: both lists are the state of the same instance at two times.
Changes diffSnapshots(const QList<SnapshotFile>& before, const QList<SnapshotFile>& after);

// What a member's update would change: what the attachment says is installed against what the owner's newest
// version lists. `facts` and `titles` say what version ids and project ids are; ids they do not know show
// under the file's own name.
Changes diffAgainstRemote(const QList<ModrinthShared::ManagedFile>& installed, const RemoteVersion& remote,
                          const QHash<QString, VersionFacts>& facts, const QHash<QString, QString>& titles);

// The version ids an update needs looked up on Modrinth: those installed and those the owner lists.
QStringList versionIdsToResolve(const QList<ModrinthShared::ManagedFile>& installed, const RemoteVersion& remote);

// The version id inside "modrinth:<id>", empty for anything else.
QString versionIdOfSource(const QString& source);

// What a friend who is playing something can be joined into.
struct PackRef {
    QString packId;
    QString instanceId;
    QString name;
    QSet<QString> memberIds;
    // False until the pack's member list has been read; such a pack is never matched, rather than guessed at.
    bool membersKnown = false;
    // The first server the owner shared with the pack, empty when there is none.
    QString server;
};
struct InviteRef {
    QString inviteId;
    QString packId;
    QString name;
};
struct PlayingMatch {
    QString packId;
    // Your own copy of the pack they are in.
    QString instanceId;
    // An invite of yours to the pack they are in.
    QString inviteId;
    QString server;

    bool joinable() const { return !instanceId.isEmpty() || !inviteId.isEmpty(); }
};
// Presence carries only the name of what someone plays. A pack of yours with that name counts when the
// friend is one of its members; an invite counts when its name is the same (invites do not say who sent them).
// A Portal friend's comes with a mark as well, and the pack it is of counts whatever either of you calls it.
PlayingMatch matchPlaying(const QString& userId, const QString& playing, const QList<PackRef>& packs, const QList<InviteRef>& invites,
                          const QString& mark = {});

// The word a player's presence carries for a shared pack. Only somebody who has the pack knows its ID and can make the
// same one, and each player has another, so nobody else can tell that two of them play the same.
QString sharedMark(const QString& packId, const QString& userId);

// Whether an owner's files differ from what was pushed. `stored` is the fingerprint saved at push time;
// without one nothing can be said, and nothing is claimed.
bool hasUnpushedChanges(const QString& stored, const QString& current);

}  // namespace PortalSocial
