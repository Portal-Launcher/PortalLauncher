// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher fork - Modrinth Shared Instances support
 *
 *  Per-instance share state, stored as shared-instance.json in the instance
 *  root (next to instance.cfg).
 */
#pragma once

#include <QHash>
#include <QJsonArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

namespace ModrinthShared {

struct ManagedFile {
    QString rel;     // path relative to the game root, forward slashes
    QString sha1;    // may be empty for external files
    qint64 size = -1;
    QString source;       // "modrinth:<versionId>" or "external"
    QString optionalKey;  // non-empty when the owner marked this optional (project id or file name)
    QString modId;  // the id the mod gives itself, so a copy of the player's own can be told apart
    QString link;   // external files: where the owner's upload is, which moves when they upload another
};

/** A multiplayer server the pack's owner shares with everyone in the pack. */
struct SharedServer {
    QString name;
    QString address;
};

// The address of an owner's upload without what changes from one request to the next.
QString uploadLink(const QString& url);
// Whether the owner's upload is still the one that is here. Modrinth gives no hash for these, so it goes by the
// size and by the address, which is another one for every upload. Packs from before the address was kept go by
// the size alone.
bool sameUpload(const ManagedFile& here, qint64 size, const QString& link);

class Attachment {
   public:
    QString id;                 // shared instance id on the service
    QString role;               // "owner" or "member"
    int appliedVersion = -1;    // last locally applied/pushed version, -1 = none
    QString configSpec;         // "", "all", or comma-separated prefixes
    QString lastPushSignature;  // owner only: content signature of last push
    QString iconSha1;           // sha1 of the last uploaded (owner) / adopted (member) icon
    qint64 iconCheckedAt = 0;   // member only: when the owner's icon was last checked (secs since epoch)
    bool autoPush = false;      // owner only: push automatically before launching
    QString quickFingerprint;   // owner only: fast content fingerprint at last push
    QString lastPushEnvironment;  // owner only: game/loader versions + config spec at last push
    QStringList lastChangeLog;  // member: human-readable summary of the last applied update
    int lastChangeVersion = -1;
    int declinedVersion = -1;   // member only: the version the player said no to, so Play does not ask about it again
    bool ended = false;         // member only: the pack is gone or not shared with this account, and that was said
    QString lastInviteLink;     // owner only: the invite link minted most recently
    // Where Portal keeps the changes friends suggest and the test versions (PackCrew). It travels in the pack's own
    // file, which only its owner can write. crewSent: the one the last pushed version named.
    QString crew;
    QString crewSent;
    // Member only: the changes of friends that lie over this version (PackLive), as the service named them, and which of
    // them were in the update the player said no to.
    QJsonArray live;
    QString declinedLive;
    // Member only: the loader this version of the pack came with, "fabric/0.16.9".
    QString packLoader;
    QList<ManagedFile> managedFiles;
    QStringList managedConfigs;
    // Member only: the hash each config had when the pack last wrote it. A file that says something else now was
    // changed by the player.
    QHash<QString, QString> configHashes;
    // Optional mods: the owner picks which mods guests may keep disabled. Keys
    // are Modrinth project ids (optionalProjects) or plain file names
    // (optionalFiles). Owners edit these; members mirror them from the share.
    QStringList optionalProjects;
    QStringList optionalFiles;
    // Owner only: mods that stay here, by the same keys. Friends neither get them nor hear of them.
    QStringList leftOut;
    // Member only: optional keys this user has turned off; sync keeps them off.
    QStringList disabledOptional;
    // The owner's shared server list, mirrored on sync. Lets "play along"
    // launch straight into the same server, not just the same pack.
    QList<SharedServer> sharedServers;

    bool isOwner() const { return role == QLatin1String("owner"); }
    bool isMember() const { return role == QLatin1String("member"); }

    static QString filePath(const QString& instanceRoot);
    static std::optional<Attachment> load(const QString& instanceRoot);
    /** There is a file, and it does not say which pack this is: held by another program, or damaged with no copy
     *  of it left. Not the same as not being shared. */
    static bool unreadable(const QString& instanceRoot);
    bool save(const QString& instanceRoot) const;
    static void remove(const QString& instanceRoot);
};

/** The note that makes an instance a test version of a shared pack (PackCrew). It is never shared itself, and no world
 *  that friends keep going together is opened in it. */
QString testNotePath(const QString& instanceRoot);
bool isTestVersion(const QString& instanceRoot);

/** What the paint/hover paths need to know about a share, without the cost of
 *  parsing the whole attachment (managed file list included) each time. */
struct ShareInfo {
    QString role;  // "owner", "member", or empty when not shared
    int appliedVersion = -1;
};

/**
 * Cheap, paint-safe lookup of the share state. Backed by an mtime-checked,
 * time-guarded cache so it can run from delegates and tooltip queries.
 */
ShareInfo cachedShareInfo(const QString& instanceRoot);

/** Shorthand for cachedShareInfo().role. */
QString cachedRole(const QString& instanceRoot);

/**
 * Fast fingerprint of shareable content (file names/sizes/mtimes only, no
 * reads). Used to hint owners that they have unpushed changes.
 */
QString quickContentFingerprint(const QString& gameRoot, bool includeConfigs);

}  // namespace ModrinthShared
