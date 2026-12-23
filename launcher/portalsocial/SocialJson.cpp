// SPDX-License-Identifier: GPL-3.0-only
#include "SocialJson.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonValue>
#include <QVariantMap>

#include <algorithm>

namespace PortalSocial {

namespace {

// Ids are strings in most replies, but the socket has been seen sending numbers.
QString idOf(const QJsonValue& value)
{
    return value.toVariant().toString();
}

}  // namespace

double isoToMs(const QString& text)
{
    if (text.isEmpty())
        return 0;
    QDateTime when = QDateTime::fromString(text, Qt::ISODateWithMs);
    if (!when.isValid())
        when = QDateTime::fromString(text, Qt::ISODate);
    return when.isValid() ? static_cast<double>(when.toMSecsSinceEpoch()) : 0;
}

QList<FriendEntry> parseFriendList(const QJsonDocument& doc, const QString& myId)
{
    QList<FriendEntry> out;
    QHash<QString, int> seen;
    for (const QJsonValue& value : doc.array()) {
        const QJsonObject object = value.toObject();
        // Counter-intuitive, but it is how the service's UserFriend model is written.
        const QString recipient = idOf(object.value(QStringLiteral("id")));
        const QString sender = idOf(object.value(QStringLiteral("friend_id")));
        FriendEntry entry;
        entry.userId = sender == myId ? recipient : sender;
        if (entry.userId.isEmpty() || entry.userId == myId)
            continue;
        entry.accepted = object.value(QStringLiteral("accepted")).toBool();
        entry.incoming = !entry.accepted && recipient == myId;
        entry.sentAt = isoToMs(object.value(QStringLiteral("created")).toString());
        entry.confirmed = object.value(QStringLiteral("confirmed")).toBool(true);

        // Two lines for the same person: the accepted one is the truth.
        const auto at = seen.constFind(entry.userId);
        if (at != seen.constEnd()) {
            if (entry.accepted && !out.at(*at).accepted)
                out[*at] = entry;
            continue;
        }
        seen.insert(entry.userId, static_cast<int>(out.size()));
        out.append(entry);
    }
    return out;
}

UserInfo parseUser(const QJsonObject& object)
{
    UserInfo info;
    info.id = idOf(object.value(QStringLiteral("id")));
    info.username = object.value(QStringLiteral("username")).toString();
    info.avatar = object.value(QStringLiteral("avatar_url")).toString();
    return info;
}

QHash<QString, UserInfo> parseUsers(const QJsonDocument& doc)
{
    QHash<QString, UserInfo> out;
    for (const QJsonValue& value : doc.array()) {
        const UserInfo info = parseUser(value.toObject());
        if (!info.id.isEmpty())
            out.insert(info.id, info);
    }
    return out;
}

QList<InviteNote> parseInviteNotifications(const QJsonDocument& doc, const QSet<QString>& joined)
{
    QList<InviteNote> out;
    QSet<QString> seen;
    for (const QJsonValue& value : doc.array()) {
        const QJsonObject notification = value.toObject();
        const QJsonObject body = notification.value(QStringLiteral("body")).toObject();
        const QString type = body.value(QStringLiteral("type")).toString(notification.value(QStringLiteral("type")).toString());
        if (type != QLatin1String("shared_instance_invite"))
            continue;
        InviteNote note;
        note.instanceId = body.value(QStringLiteral("shared_instance_id")).toString();
        note.name = body.value(QStringLiteral("shared_instance_name")).toString();
        if (note.name.trimmed().isEmpty())
            note.name = QCoreApplication::translate("PortalSocial", "Shared pack");
        note.notificationId = idOf(notification.value(QStringLiteral("id")));
        note.sentAt = isoToMs(notification.value(QStringLiteral("created")).toString());
        if (note.instanceId.isEmpty() || joined.contains(note.instanceId) || seen.contains(note.instanceId))
            continue;
        seen.insert(note.instanceId);
        out.append(note);
    }
    return out;
}

QStringList parseMemberIds(const QJsonDocument& doc)
{
    QJsonArray list;
    if (doc.isObject())
        list = doc.object().value(QStringLiteral("users")).toArray();
    else
        list = doc.array();
    QStringList ids;
    for (const QJsonValue& value : list) {
        QString id;
        if (value.isObject()) {
            const QJsonObject object = value.toObject();
            id = idOf(object.value(QStringLiteral("id")));
            if (id.isEmpty())
                id = idOf(object.value(QStringLiteral("user_id")));
        } else {
            id = idOf(value);
        }
        if (!id.isEmpty() && !ids.contains(id))
            ids.append(id);
    }
    return ids;
}

QString parseOwnerId(const QJsonDocument& doc)
{
    if (doc.isObject()) {
        const QJsonObject root = doc.object();
        for (const char* key : { "owner_id", "owner" }) {
            const QJsonValue value = root.value(QLatin1String(key));
            const QString id = value.isObject() ? idOf(value.toObject().value(QStringLiteral("id"))) : idOf(value);
            if (!id.isEmpty())
                return id;
        }
    }
    QJsonArray list = doc.isObject() ? doc.object().value(QStringLiteral("users")).toArray() : doc.array();
    for (const QJsonValue& value : list) {
        const QJsonObject object = value.toObject();
        if (object.value(QStringLiteral("role")).toString() != QLatin1String("owner"))
            continue;
        QString id = idOf(object.value(QStringLiteral("id")));
        if (id.isEmpty())
            id = idOf(object.value(QStringLiteral("user_id")));
        if (!id.isEmpty())
            return id;
    }
    return {};
}

std::optional<RemoteVersion> parseRemoteVersion(const QJsonDocument& doc)
{
    if (!doc.isObject())
        return std::nullopt;
    const QJsonObject object = doc.object();
    RemoteVersion version;
    version.version = object.value(QStringLiteral("version")).toInt(-1);
    if (version.version < 0)
        return std::nullopt;
    version.ready = object.value(QStringLiteral("ready")).toBool(true);
    version.gameVersion = object.value(QStringLiteral("game_version")).toString();
    version.loader = object.value(QStringLiteral("loader")).toString();
    version.loaderVersion = object.value(QStringLiteral("loader_version")).toString();
    for (const QJsonValue& id : object.value(QStringLiteral("modrinth_ids")).toArray())
        version.modrinthIds.append(id.toString());
    for (const QJsonValue& value : object.value(QStringLiteral("external_files")).toArray()) {
        const QJsonObject file = value.toObject();
        ExternalFile external;
        external.name = file.value(QStringLiteral("file_name")).toString();
        external.type = file.value(QStringLiteral("file_type")).toString();
        external.url = file.value(QStringLiteral("url")).toString();
        external.size = file.value(QStringLiteral("file_size")).toDouble(-1);
        version.externalFiles.append(external);
    }
    version.live = object.value(QStringLiteral("portal_live")).toString();
    for (const QJsonValue& value : object.value(QStringLiteral("portal_live_items")).toArray()) {
        const QJsonObject one = value.toObject();
        const QString by = one.value(QStringLiteral("by")).toString();
        if (one.value(QStringLiteral("laid")).toBool() && !by.isEmpty() && !version.liveBy.contains(by))
            version.liveBy.append(by);
    }
    // The service may or may not say when a version was made.
    for (const char* key : { "created", "created_at", "pushed_at" }) {
        version.pushedAt = isoToMs(object.value(QLatin1String(key)).toString());
        if (version.pushedAt > 0)
            break;
    }
    return version;
}

QHash<QString, VersionFacts> parseVersions(const QJsonDocument& doc)
{
    QHash<QString, VersionFacts> out;
    for (const QJsonValue& value : doc.array()) {
        const QJsonObject object = value.toObject();
        VersionFacts facts;
        facts.versionId = object.value(QStringLiteral("id")).toString();
        facts.projectId = object.value(QStringLiteral("project_id")).toString();
        facts.number = object.value(QStringLiteral("version_number")).toString();
        facts.title = object.value(QStringLiteral("name")).toString();
        const QJsonArray files = object.value(QStringLiteral("files")).toArray();
        QJsonObject file = files.isEmpty() ? QJsonObject() : files.first().toObject();
        for (const QJsonValue& candidate : files) {
            if (candidate.toObject().value(QStringLiteral("primary")).toBool()) {
                file = candidate.toObject();
                break;
            }
        }
        facts.fileName = file.value(QStringLiteral("filename")).toString();
        facts.sha1 = file.value(QStringLiteral("hashes")).toObject().value(QStringLiteral("sha1")).toString();
        for (const QJsonValue& one : object.value(QStringLiteral("game_versions")).toArray())
            facts.gameVersions.append(one.toString());
        for (const QJsonValue& one : object.value(QStringLiteral("loaders")).toArray())
            facts.loaders.append(one.toString());
        if (!facts.versionId.isEmpty())
            out.insert(facts.versionId, facts);
    }
    return out;
}

QHash<QString, QString> parseProjectTitles(const QJsonDocument& doc)
{
    QHash<QString, QString> out;
    for (const QJsonValue& value : doc.array()) {
        const QJsonObject object = value.toObject();
        const QString id = object.value(QStringLiteral("id")).toString();
        if (!id.isEmpty())
            out.insert(id, object.value(QStringLiteral("title")).toString());
    }
    return out;
}

QHash<QString, QString> parseVersionFiles(const QJsonDocument& doc)
{
    QHash<QString, QString> out;
    const QJsonObject root = doc.object();
    for (auto it = root.constBegin(); it != root.constEnd(); ++it) {
        const QString id = it.value().toObject().value(QStringLiteral("id")).toString();
        if (!id.isEmpty())
            out.insert(it.key(), id);
    }
    return out;
}

bool PresenceTable::apply(const QString& message)
{
    const QJsonDocument doc = QJsonDocument::fromJson(message.toUtf8());
    return doc.isObject() && apply(doc.object());
}

bool PresenceTable::apply(const QJsonObject& message)
{
    const QString type = message.value(QStringLiteral("type")).toString();
    if (type == QLatin1String("friend_statuses")) {
        QHash<QString, QString> next;
        for (const QJsonValue& value : message.value(QStringLiteral("statuses")).toArray()) {
            const QJsonObject status = value.toObject();
            next.insert(idOf(status.value(QStringLiteral("user_id"))), status.value(QStringLiteral("profile_name")).toString());
        }
        const bool changed = next != m_status;
        m_status = next;
        return changed;
    }
    if (type == QLatin1String("status_update")) {
        const QJsonObject status = message.value(QStringLiteral("status")).toObject();
        const QString id = idOf(status.value(QStringLiteral("user_id")));
        if (id.isEmpty())
            return false;
        const QString playing = status.value(QStringLiteral("profile_name")).toString();
        const auto at = m_status.constFind(id);
        if (at != m_status.constEnd() && *at == playing)
            return false;
        m_status.insert(id, playing);
        return true;
    }
    if (type == QLatin1String("user_offline"))
        return m_status.remove(idOf(message.value(QStringLiteral("id"))));
    return false;
}

void PresenceTable::clear()
{
    m_status.clear();
}

QHash<QString, QString> settleInvites(QVariantList& waiting, const QMap<QString, QString>& joined, double now)
{
    constexpr double week = 7.0 * 24 * 3600 * 1000;
    const auto field = [](const QVariant& row, const char* name) { return row.toMap().value(QString::fromLatin1(name)); };
    waiting.removeIf([&](const QVariant& row) { return !field(row, "inviteId").toString().isEmpty() && now - field(row, "sentAt").toDouble() > week; });

    QHash<QString, QString> out;
    // The names first: whoever is known by theirs leaves the rest to be told apart.
    for (const bool byName : { true, false }) {
        for (auto it = joined.begin(); it != joined.end(); ++it) {
            if (out.contains(it.key()))
                continue;
            const auto at = std::find_if(waiting.begin(), waiting.end(), [&](const QVariant& row) {
                if (field(row, "inviteId").toString().isEmpty())
                    return false;
                return byName ? field(row, "name").toString().compare(it.value(), Qt::CaseInsensitive) == 0 : field(row, "accepted").toBool();
            });
            if (at == waiting.end())
                continue;
            out.insert(it.key(), field(*at, "userId").toString());
            waiting.erase(at);
        }
    }
    return out;
}

}  // namespace PortalSocial
