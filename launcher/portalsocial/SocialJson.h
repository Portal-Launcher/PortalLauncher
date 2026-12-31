// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <optional>

// Reading what Modrinth's services answer, with no network and no Qt Quick in the way.
// The friends service and the pack code feed it the replies they get (or, in a test or a
// scripted run, replies that were written down), so one set of code reads both.
namespace PortalSocial {

// One line of GET /v3/friends, seen from the signed in account.
struct FriendEntry {
    // The other person, never the account itself.
    QString userId;
    bool accepted = false;
    // Not accepted yet, and it was sent to this account.
    bool incoming = false;
    // ms since epoch when the service says when it was sent, else 0.
    double sentAt = 0;
    // False for a friend the service still wants a yes for from this account. Only Portal's says so.
    bool confirmed = true;
};

// The service names the two ends of a request the wrong way round: "id" is the
// recipient and "friend_id" is the sender. Whichever end is not `myId` is the other person.
QList<FriendEntry> parseFriendList(const QJsonDocument& doc, const QString& myId);

// Whether two people became friends again after the friendship a removal was meant for. Both times are the
// service's own, so a wrong clock on this PC does not matter. 0 is not known, and counts as the same one.
inline bool friendsAnew(double ended, double now)
{
    return ended > 0 && now > ended;
}

struct UserInfo {
    QString id;
    QString username;
    // Empty when the person has no picture.
    QString avatar;
};
UserInfo parseUser(const QJsonObject& object);
QHash<QString, UserInfo> parseUsers(const QJsonDocument& doc);

// A pack someone invited this account to, from the account's notifications.
struct InviteNote {
    QString instanceId;
    QString name;
    QString notificationId;
    double sentAt = 0;
};
// `joined` holds the shared ids of packs that are already in the library, which are not offered again.
QList<InviteNote> parseInviteNotifications(const QJsonDocument& doc, const QSet<QString>& joined);

// The user ids in GET /instances/{id}/users. Accepts a list of ids, a list of objects, or { users: [...] }.
QStringList parseMemberIds(const QJsonDocument& doc);
// The owner, when the reply says who it is: an `owner`/`owner_id` field, or a member whose role is "owner".
QString parseOwnerId(const QJsonDocument& doc);

struct ExternalFile {
    QString name;
    // mod, resourcepack, shader, datapack or configs
    QString type;
    QString url;
    double size = -1;
};

// The newest version of a shared pack: GET /instances/{id}/versions.
struct RemoteVersion {
    int version = -1;
    // False while the owner is still uploading it.
    bool ready = true;
    QString gameVersion;
    QString loader;
    QString loaderVersion;
    // Modrinth version ids of the mods that are referenced instead of uploaded.
    QStringList modrinthIds;
    QList<ExternalFile> externalFiles;
    // Which changes of friends are laid over the owner's version (PackLive), empty when there are none.
    QString live;
    // Who changed something in it that the owner has made no version of yet.
    QStringList liveBy;
    // ms since epoch when the service says when it was pushed, else 0.
    double pushedAt = 0;
};
std::optional<RemoteVersion> parseRemoteVersion(const QJsonDocument& doc);

// What Modrinth knows about a version id, from GET /versions?ids=.
struct VersionFacts {
    QString versionId;
    QString projectId;
    // The version number as its author wrote it ("0.6.13").
    QString number;
    // The version's own title, used when the project's is not known.
    QString title;
    QString fileName;
    QString sha1;
    // What its author says it runs on.
    QStringList gameVersions;
    QStringList loaders;
};
QHash<QString, VersionFacts> parseVersions(const QJsonDocument& doc);
// Project ids to their titles, from GET /projects?ids=.
QHash<QString, QString> parseProjectTitles(const QJsonDocument& doc);
// POST /version_files: the sha1 of each file Modrinth recognises, with the version id it belongs to.
QHash<QString, QString> parseVersionFiles(const QJsonDocument& doc);

// Who is online and what they are playing, kept from the presence socket's messages:
// friend_statuses (the whole list), status_update (one person) and user_offline.
class PresenceTable {
   public:
    // True when the message changed anything.
    bool apply(const QString& message);
    bool apply(const QJsonObject& message);
    void clear();

    bool online(const QString& userId) const { return m_status.contains(userId); }
    // The pack someone is playing; empty when they are online and not in one.
    QString playing(const QString& userId) const { return m_status.value(userId); }
    QSet<QString> onlineIds() const { return QSet<QString>(m_status.keyBegin(), m_status.keyEnd()); }
    const QHash<QString, QString>& statuses() const { return m_status; }

   private:
    QHash<QString, QString> m_status;
};

// Friends who were invited to a pack through Portal: [{ userId, name, sentAt, inviteId, accepted }]. Portal's id says nothing
// about who somebody is on Modrinth, so whoever is new in the pack (id to name) takes the place of the friend of that name,
// or else of the one who said yes and was asked first. What is returned is the new member's id to the friend's. An invite stands for a
// week, and its row goes with it.
QHash<QString, QString> settleInvites(QVariantList& waiting, const QMap<QString, QString>& joined, double now);

// Milliseconds since the epoch for an ISO 8601 time as the services write it, 0 when it is not one.
double isoToMs(const QString& text);

}  // namespace PortalSocial
