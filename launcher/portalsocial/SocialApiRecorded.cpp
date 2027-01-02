// SPDX-License-Identifier: GPL-3.0-only
#include "SocialApiRecorded.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QPointer>
#include <QTimer>
#include <QUrl>

#include "BaseInstance.h"
#include "ManifestScan.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"
#include "tasks/Task.h"

namespace PortalSocial {

namespace {

QJsonDocument readFile(const QString& path, QString* error = nullptr)
{
    QFile file(path);
    if (!file.exists())
        return {};
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("Could not open %1").arg(path);
        return {};
    }
    QJsonParseError parse{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parse);
    if (parse.error != QJsonParseError::NoError && error)
        *error = QStringLiteral("%1: %2").arg(path, parse.errorString());
    return doc;
}

QString isoNow()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}

}  // namespace

RecordedApi::RecordedApi(QObject* parent) : QObject(parent) {}

bool RecordedApi::load(const QString& folder, QString* error)
{
    const QDir dir(folder);
    if (!dir.exists()) {
        if (error)
            *error = QStringLiteral("No recorded replies in %1").arg(folder);
        return false;
    }
    QString problem;
    const auto read = [&](const char* name) { return readFile(dir.filePath(QString::fromLatin1(name)), &problem); };

    m_me = read("me.json").object();
    m_friends = read("friends.json").array();
    m_users = read("users.json").array();
    m_notifications = read("notifications.json").array();
    m_packs = read("packs.json").object();
    m_invites = read("invites.json").object();
    const QJsonObject catalog = read("catalog.json").object();
    m_versions = catalog.value(QStringLiteral("versions")).toArray();
    m_projects = catalog.value(QStringLiteral("projects")).toArray();
    m_files = catalog.value(QStringLiteral("files")).toObject();
    m_presence.clear();
    for (const QJsonValue& group : read("presence.json").array())
        m_presence.append(group.toArray());
    m_calls.clear();
    if (!problem.isEmpty() && error)
        *error = problem;
    return problem.isEmpty();
}

void RecordedApi::loadMany(int count)
{
    static const char* const first[] = { "Moss", "Ember", "Pixel", "Cinder", "Fern", "Quartz", "Nether", "Willow", "Copper", "Echo",
                                         "Glow", "Slate", "Honey", "Frost", "Basalt", "Azalea", "Drip", "Sculk", "Amethyst", "Tuff" };
    static const char* const second[] = { "fox", "wright", "_", "byte", "moth", "Smith", "crafter", "99", "loop", "veil", "", "_plays", "TV" };
    static const char* const packs[] = { "All the Mods 10", "Vault Hunters 3rd Edition", "Create: Astral", "Better MC [NEOFORGE] BMC5",
                                         "Cobblemon Official", "DeceasedCraft", "Prominence II: Hasturian Era" };

    m_me = QJsonObject{ { "id", "me00" }, { "username", "WrenHollow" }, { "avatar_url", QJsonValue() } };
    m_friends = {};
    m_users = {};
    m_notifications = {};
    m_packs = {};
    m_invites = {};
    m_versions = {};
    m_projects = {};
    m_files = {};
    QJsonArray first_batch;
    QJsonArray statuses;
    for (int i = 0; i < count; i++) {
        const QString id = QStringLiteral("m%1").arg(i);
        const QString name = QString::fromLatin1(first[i % 20]) + QString::fromLatin1(second[(i * 7) % 13]) + (i >= 60 ? QString::number(i) : QString());
        m_users.append(QJsonObject{ { "id", id },
                                    { "username", name },
                                    { "avatar_url", i % 10 < 7 ? QJsonValue(QStringLiteral("face-%1.png").arg(i * 5 % 24, 2, 10, QLatin1Char('0'))) : QJsonValue() } });
        // One in ten of them is a request waiting for an answer; the rest are friends.
        const bool request = i % 10 == 9;
        m_friends.append(QJsonObject{ { "id", QStringLiteral("me00") },
                                      { "friend_id", id },
                                      { "accepted", !request },
                                      { "created", isoNow() } });
        if (!request && i % 14 == 0)
            statuses.append(QJsonObject{ { "user_id", id }, { "profile_name", QString::fromLatin1(packs[(i / 14) % 7]) } });
        else if (!request && i % 5 == 1)
            statuses.append(QJsonObject{ { "user_id", id }, { "profile_name", QJsonValue() } });
    }
    first_batch.append(QJsonObject{ { "type", "friend_statuses" }, { "statuses", statuses } });
    m_presence = { first_batch };
    m_calls.clear();
}

RecordedApi::Response RecordedApi::ok(const QJsonDocument& doc) const
{
    Response response;
    response.ok = true;
    response.status = 200;
    response.json = doc;
    response.body = doc.toJson(QJsonDocument::Compact);
    return response;
}

RecordedApi::Response RecordedApi::failed(int status, const QString& what) const
{
    Response response;
    response.ok = false;
    response.status = status;
    response.error = status == 0 ? QStringLiteral("%1 failed: the connection dropped").arg(what)
                                 : QStringLiteral("%1 failed (HTTP %2): not found").arg(what).arg(status);
    return response;
}

void RecordedApi::reply(QObject* ctx, const Callback& cb, Response response, const QString& call)
{
    m_calls[call]++;
    if (!cb)
        return;
    if (m_failing)
        response = failed(0, call);
    // Like the real client: later, on the asking thread, and never to something that is gone.
    QTimer::singleShot(m_delay, ctx ? ctx : static_cast<QObject*>(this), [cb, response] { cb(response); });
}

QJsonObject RecordedApi::userObject(const QJsonObject& raw) const
{
    QJsonObject out = raw;
    const QString avatar = raw.value(QStringLiteral("avatar_url")).toString();
    if (!avatar.isEmpty() && !avatar.contains(QStringLiteral("://"))) {
        out[QStringLiteral("avatar_url")] =
            m_avatarFolder.isEmpty() ? QJsonValue() : QJsonValue(QUrl::fromLocalFile(QDir(m_avatarFolder).filePath(avatar)).toString());
    }
    return out;
}

QString RecordedApi::userIdFor(const QString& idOrName) const
{
    for (const QJsonValue& value : m_users) {
        const QJsonObject user = value.toObject();
        if (user.value(QStringLiteral("id")).toString() == idOrName)
            return idOrName;
    }
    for (const QJsonValue& value : m_users) {
        const QJsonObject user = value.toObject();
        if (user.value(QStringLiteral("username")).toString().compare(idOrName, Qt::CaseInsensitive) == 0)
            return user.value(QStringLiteral("id")).toString();
    }
    return {};
}

void RecordedApi::friendList(QObject* ctx, Callback cb)
{
    reply(ctx, cb, ok(QJsonDocument(m_friends)), QStringLiteral("friendList"));
}

void RecordedApi::addFriend(QObject* ctx, const QString& userIdOrName, Callback cb)
{
    const QString them = userIdFor(userIdOrName);
    const QString call = QStringLiteral("addFriend");
    if (them.isEmpty()) {
        reply(ctx, cb, failed(404, QStringLiteral("POST /v3/friend/%1").arg(userIdOrName)), call);
        return;
    }
    const QString me = userId();
    for (int i = 0; i < m_friends.size(); i++) {
        QJsonObject line = m_friends.at(i).toObject();
        const QString recipient = line.value(QStringLiteral("id")).toString();
        const QString sender = line.value(QStringLiteral("friend_id")).toString();
        if (!((recipient == me && sender == them) || (recipient == them && sender == me)))
            continue;
        // Their request to you is accepted by asking for them back.
        if (recipient == me && !line.value(QStringLiteral("accepted")).toBool()) {
            line[QStringLiteral("accepted")] = true;
            m_friends[i] = line;
        }
        reply(ctx, cb, ok(QJsonDocument()), call);
        return;
    }
    // The sender is "friend_id" and the recipient is "id".
    m_friends.append(QJsonObject{ { "id", them }, { "friend_id", me }, { "accepted", false }, { "created", isoNow() } });
    reply(ctx, cb, ok(QJsonDocument()), call);
}

void RecordedApi::removeFriend(QObject* ctx, const QString& userId, Callback cb)
{
    const QString me = this->userId();
    QJsonArray kept;
    for (const QJsonValue& value : m_friends) {
        const QJsonObject line = value.toObject();
        const QString recipient = line.value(QStringLiteral("id")).toString();
        const QString sender = line.value(QStringLiteral("friend_id")).toString();
        if ((recipient == me && sender == userId) || (recipient == userId && sender == me))
            continue;
        kept.append(line);
    }
    m_friends = kept;
    reply(ctx, cb, ok(QJsonDocument()), QStringLiteral("removeFriend"));
}

void RecordedApi::users(QObject* ctx, const QStringList& ids, Callback cb)
{
    QJsonArray found;
    for (const QJsonValue& value : m_users) {
        const QJsonObject user = value.toObject();
        if (ids.contains(user.value(QStringLiteral("id")).toString()))
            found.append(userObject(user));
    }
    reply(ctx, cb, ok(QJsonDocument(found)), QStringLiteral("users"));
}

void RecordedApi::userByName(QObject* ctx, const QString& name, Callback cb)
{
    const QString id = userIdFor(name);
    for (const QJsonValue& value : m_users) {
        const QJsonObject user = value.toObject();
        if (!id.isEmpty() && user.value(QStringLiteral("id")).toString() == id) {
            reply(ctx, cb, ok(QJsonDocument(userObject(user))), QStringLiteral("userByName"));
            return;
        }
    }
    reply(ctx, cb, failed(404, QStringLiteral("GET /user/%1").arg(name)), QStringLiteral("userByName"));
}

void RecordedApi::notifications(QObject* ctx, Callback cb)
{
    reply(ctx, cb, ok(QJsonDocument(m_notifications)), QStringLiteral("notifications"));
}

void RecordedApi::members(QObject* ctx, const QString& packId, Callback cb)
{
    if (!m_packs.contains(packId)) {
        reply(ctx, cb, failed(404, QStringLiteral("GET /instances/%1/users").arg(packId)), QStringLiteral("members"));
        return;
    }
    reply(ctx, cb, ok(QJsonDocument(m_packs.value(packId).toObject().value(QStringLiteral("members")).toObject())), QStringLiteral("members"));
}

void RecordedApi::addMembers(QObject* ctx, const QString& packId, const QStringList& userIds, Callback cb)
{
    if (!m_packs.contains(packId)) {
        reply(ctx, cb, failed(404, QStringLiteral("POST /instances/%1/users").arg(packId)), QStringLiteral("addMembers"));
        return;
    }
    QJsonObject pack = m_packs.value(packId).toObject();
    QJsonObject members = pack.value(QStringLiteral("members")).toObject();
    QJsonArray list = members.value(QStringLiteral("users")).toArray();
    for (const QString& id : userIds) {
        bool present = false;
        for (const QJsonValue& value : list)
            present = present || value.toObject().value(QStringLiteral("id")).toString() == id;
        if (!present)
            list.append(QJsonObject{ { "id", id } });
    }
    members[QStringLiteral("users")] = list;
    pack[QStringLiteral("members")] = members;
    m_packs[packId] = pack;
    reply(ctx, cb, ok(QJsonDocument()), QStringLiteral("addMembers"));
}

void RecordedApi::removeMembers(QObject* ctx, const QString& packId, const QStringList& userIds, Callback cb)
{
    if (!m_packs.contains(packId)) {
        reply(ctx, cb, failed(404, QStringLiteral("DELETE /instances/%1/users").arg(packId)), QStringLiteral("removeMembers"));
        return;
    }
    QJsonObject pack = m_packs.value(packId).toObject();
    QJsonObject members = pack.value(QStringLiteral("members")).toObject();
    QJsonArray kept;
    for (const QJsonValue& value : members.value(QStringLiteral("users")).toArray()) {
        if (!userIds.contains(value.toObject().value(QStringLiteral("id")).toString()))
            kept.append(value);
    }
    members[QStringLiteral("users")] = kept;
    pack[QStringLiteral("members")] = members;
    m_packs[packId] = pack;
    reply(ctx, cb, ok(QJsonDocument()), QStringLiteral("removeMembers"));
}

void RecordedApi::latestVersion(QObject* ctx, const QString& packId, Callback cb)
{
    const QJsonObject version = m_packs.value(packId).toObject().value(QStringLiteral("version")).toObject();
    if (version.isEmpty()) {
        reply(ctx, cb, failed(404, QStringLiteral("GET /instances/%1/versions").arg(packId)), QStringLiteral("latestVersion"));
        return;
    }
    reply(ctx, cb, ok(QJsonDocument(version)), QStringLiteral("latestVersion"));
}

void RecordedApi::packVersion(QObject* ctx, const QString& packId, int number, Callback cb)
{
    const QJsonObject pack = m_packs.value(packId).toObject();
    QJsonObject version = pack.value(QStringLiteral("version")).toObject();
    if (version.value(QStringLiteral("version")).toInt(-1) != number)
        version = pack.value(QStringLiteral("earlier")).toObject().value(QString::number(number)).toObject();
    if (version.isEmpty()) {
        reply(ctx, cb, failed(404, QStringLiteral("GET /instances/%1/versions/%2").arg(packId).arg(number)), QStringLiteral("packVersion"));
        return;
    }
    reply(ctx, cb, ok(QJsonDocument(version)), QStringLiteral("packVersion"));
}

void RecordedApi::instanceInfo(QObject* ctx, const QString& packId, Callback cb)
{
    const QJsonObject info = m_packs.value(packId).toObject().value(QStringLiteral("info")).toObject();
    if (info.isEmpty()) {
        reply(ctx, cb, failed(404, QStringLiteral("GET /instances/%1").arg(packId)), QStringLiteral("instanceInfo"));
        return;
    }
    reply(ctx, cb, ok(QJsonDocument(info)), QStringLiteral("instanceInfo"));
}

void RecordedApi::shareMeta(QObject* ctx, const QString& url, Callback cb)
{
    reply(ctx, cb, failed(404, url), QStringLiteral("shareMeta"));
}

void RecordedApi::createInvite(QObject* ctx, const QString& packId, int maxAgeSeconds, int maxUses, Callback cb)
{
    if (!m_packs.contains(packId)) {
        reply(ctx, cb, failed(404, QStringLiteral("POST /instances/%1/invites").arg(packId)), QStringLiteral("createInvite"));
        return;
    }
    const QString id = QStringLiteral("Rec%1x%2").arg(++m_minted).arg(packId.left(4));
    m_invites[id] = QJsonObject{ { "instance_id", packId }, { "instance_name", m_packs.value(packId).toObject().value(QStringLiteral("info")).toObject().value(QStringLiteral("name")) } };
    reply(ctx, cb, ok(QJsonDocument(QJsonObject{ { "id", id }, { "max_age", maxAgeSeconds }, { "max_uses", maxUses } })), QStringLiteral("createInvite"));
}

void RecordedApi::inviteInfo(QObject* ctx, const QString& inviteId, Callback cb)
{
    if (!m_invites.contains(inviteId)) {
        reply(ctx, cb, failed(404, QStringLiteral("GET /invites/%1").arg(inviteId)), QStringLiteral("inviteInfo"));
        return;
    }
    reply(ctx, cb, ok(QJsonDocument(m_invites.value(inviteId).toObject())), QStringLiteral("inviteInfo"));
}

void RecordedApi::removeNotificationFor(const QString& packId)
{
    QJsonArray kept;
    for (const QJsonValue& value : m_notifications) {
        const QJsonObject body = value.toObject().value(QStringLiteral("body")).toObject();
        if (body.value(QStringLiteral("shared_instance_id")).toString() != packId)
            kept.append(value);
    }
    m_notifications = kept;
}

void RecordedApi::acceptInvite(QObject* ctx, const QString& packId, const QString&, Callback cb)
{
    removeNotificationFor(packId);
    reply(ctx, cb, ok(QJsonDocument()), QStringLiteral("acceptInvite"));
}

void RecordedApi::acceptPendingInvite(QObject* ctx, const QString& packId, Callback cb)
{
    removeNotificationFor(packId);
    reply(ctx, cb, ok(QJsonDocument()), QStringLiteral("acceptPendingInvite"));
}

void RecordedApi::declinePendingInvite(QObject* ctx, const QString& packId, Callback cb)
{
    removeNotificationFor(packId);
    reply(ctx, cb, ok(QJsonDocument()), QStringLiteral("declinePendingInvite"));
}

void RecordedApi::deletePack(QObject* ctx, const QString& packId, Callback cb)
{
    m_packs.remove(packId);
    reply(ctx, cb, ok(QJsonDocument()), QStringLiteral("deletePack"));
}

void RecordedApi::versions(QObject* ctx, const QStringList& versionIds, Callback cb)
{
    QJsonArray found;
    for (const QJsonValue& value : m_versions) {
        if (versionIds.contains(value.toObject().value(QStringLiteral("id")).toString()))
            found.append(value);
    }
    reply(ctx, cb, ok(QJsonDocument(found)), QStringLiteral("versions"));
}

void RecordedApi::projects(QObject* ctx, const QStringList& projectIds, Callback cb)
{
    QJsonArray found;
    for (const QJsonValue& value : m_projects) {
        if (projectIds.contains(value.toObject().value(QStringLiteral("id")).toString()))
            found.append(value);
    }
    reply(ctx, cb, ok(QJsonDocument(found)), QStringLiteral("projects"));
}

void RecordedApi::versionFiles(QObject* ctx, const QStringList& sha1s, Callback cb)
{
    QJsonObject found;
    for (const QString& hash : sha1s) {
        if (m_files.contains(hash))
            found[hash] = m_files.value(hash);
    }
    reply(ctx, cb, ok(QJsonDocument(found)), QStringLiteral("versionFiles"));
}

void RecordedApi::addInvite(const QString& packId, const QString& name)
{
    m_notifications.append(QJsonObject{ { "id", QStringLiteral("n-%1").arg(packId) },
                                        { "created", isoNow() },
                                        { "body", QJsonObject{ { "type", "shared_instance_invite" },
                                                               { "shared_instance_id", packId },
                                                               { "shared_instance_name", name } } } });
    if (!m_packs.contains(packId)) {
        m_packs[packId] = QJsonObject{ { "members", QJsonObject{ { "users", QJsonArray() } } },
                                       { "version", QJsonObject{ { "version", 1 },
                                                                 { "ready", true },
                                                                 { "game_version", "1.21.1" },
                                                                 { "loader", "fabric" },
                                                                 { "loader_version", "0.16.9" },
                                                                 { "modrinth_ids", QJsonArray() },
                                                                 { "external_files", QJsonArray() } } },
                                       { "info", QJsonObject{ { "name", name } } } };
    }
}

void RecordedApi::addMember(const QString& packId, const QString& userId)
{
    if (!m_packs.contains(packId) || userId.isEmpty())
        return;
    QJsonObject pack = m_packs.value(packId).toObject();
    QJsonObject members = pack.value(QStringLiteral("members")).toObject();
    QJsonArray list = members.value(QStringLiteral("users")).toArray();
    for (const QJsonValue& value : std::as_const(list)) {
        if (value.toObject().value(QStringLiteral("id")).toString() == userId)
            return;
    }
    list.append(QJsonObject{ { "id", userId } });
    members[QStringLiteral("users")] = list;
    pack[QStringLiteral("members")] = members;
    m_packs[packId] = pack;
}

void RecordedApi::bumpVersion(const QString& packId)
{
    if (!m_packs.contains(packId))
        return;
    QJsonObject pack = m_packs.value(packId).toObject();
    QJsonObject version = pack.value(QStringLiteral("version")).toObject();
    version[QStringLiteral("version")] = version.value(QStringLiteral("version")).toInt() + 1;
    pack[QStringLiteral("version")] = version;
    m_packs[packId] = pack;
}

void RecordedApi::recordPush(const QString& packId, const QString& name, const QJsonObject& version)
{
    QJsonObject pack = m_packs.value(packId).toObject();
    if (!pack.contains(QStringLiteral("members")))
        pack[QStringLiteral("members")] = QJsonObject{ { "users", QJsonArray{ QJsonObject{ { "id", userId() } } } } };
    if (const QJsonObject before = pack.value(QStringLiteral("version")).toObject(); !before.isEmpty()) {
        QJsonObject earlier = pack.value(QStringLiteral("earlier")).toObject();
        earlier[QString::number(before.value(QStringLiteral("version")).toInt())] = before;
        pack[QStringLiteral("earlier")] = earlier;
    }
    pack[QStringLiteral("version")] = version;
    pack[QStringLiteral("info")] = QJsonObject{ { "name", name } };
    m_packs[packId] = pack;
}

bool RecordedApi::takeUploadFailure(int done)
{
    if (m_failUploadAt < 0 || done < m_failUploadAt)
        return false;
    m_failUploadAt = -1;
    return true;
}

namespace {

using ModrinthShared::Attachment;

// The steps of the launcher's push, one per tick, with its wording and its counting: six steps
// to get ready, then the uploads from nought. It writes the attachment the real push would.
class RecordedPush : public Task {
   public:
    RecordedPush(RecordedApi* api, BaseInstance* instance, const PushOptions& options) : m_api(api), m_instance(instance), m_options(options)
    {
        m_timer.setInterval(api->taskStepMs());
        connect(&m_timer, &QTimer::timeout, this, &RecordedPush::step);
    }

    bool abort() override
    {
        m_aborted = true;
        return true;
    }

   protected:
    void executeTask() override
    {
        setAbortable(true);
        if (!m_api || !m_instance) {
            emitFailed(QStringLiteral("The instance is gone."));
            return;
        }
        m_root = m_instance->instanceRoot();
        m_gameRoot = m_instance->gameRoot();
        m_name = m_instance->name();
        if (const auto existing = Attachment::load(m_root))
            m_attachment = *existing;
        if (m_options.setConfigSpec)
            m_attachment.configSpec = m_options.configSpec;
        if (m_options.setOptional) {
            m_attachment.optionalProjects = m_options.optionalProjects;
            m_attachment.optionalFiles = m_options.optionalFiles;
            m_attachment.leftOut = m_options.leftOut;
        }
        setStatus(QStringLiteral("Scanning instance content…"));
        setProgress(1, 6);
        m_timer.start();
    }

   private:
    void step()
    {
        if (m_aborted) {
            m_timer.stop();
            emitAborted();
            return;
        }
        if (!m_api) {
            m_timer.stop();
            emitFailed(QStringLiteral("Modrinth went away."));
            return;
        }
        switch (m_stage++) {
            case 0: {
                const ScanResult scan = scanGameRoot(m_gameRoot);
                for (const ScannedFile& file : scan.files) {
                    if (file.disabled)
                        continue;
                    const QJsonObject version = m_api->fileVersion(file.sha1);
                    const QString versionId = version.value(QStringLiteral("id")).toString();
                    if (file.type == QLatin1String("mod") &&
                        (m_attachment.leftOut.contains(file.fileName) || m_attachment.leftOut.contains(version.value(QStringLiteral("project_id")).toString())))
                        continue;
                    if (!versionId.isEmpty()) {
                        m_modrinthIds.append(versionId);
                        m_managed.append({ file.rel, file.sha1, file.size, QStringLiteral("modrinth:") + versionId, QString() });
                    } else {
                        m_uploads.append(QJsonObject{ { "file_name", file.fileName }, { "file_type", file.type }, { "file_size", static_cast<double>(file.size) } });
                        m_managed.append({ file.rel, file.sha1, file.size, QStringLiteral("external"), QString() });
                    }
                }
                const bool configs = !m_attachment.configSpec.isEmpty() && m_attachment.configSpec != QLatin1String("none");
                if (configs && scan.configFiles > 0)
                    m_uploads.append(QJsonObject{ { "file_name", "configs.zip" }, { "file_type", "configs" }, { "file_size", static_cast<double>(scan.configBytes) } });
                if (!m_attachment.optionalProjects.isEmpty() || !m_attachment.optionalFiles.isEmpty() || scan.servers > 0)
                    m_uploads.append(QJsonObject{ { "file_name", QString::fromLatin1(ModrinthShared::SHARE_META_FILE_NAME) }, { "file_type", "mod" } });
                setStatus(QStringLiteral("Matching files against Modrinth…"));
                setProgress(2, 6);
                break;
            }
            case 1:
                if (m_attachment.id.isEmpty()) {
                    setStatus(QStringLiteral("Creating the shared instance on Modrinth…"));
                    m_attachment.id = m_api->mintPackId();
                    m_attachment.role = QStringLiteral("owner");
                    m_attachment.appliedVersion = -1;
                    m_attachment.save(m_root);
                }
                setProgress(3, 6);
                break;
            case 2:
                setStatus(QStringLiteral("Publishing content list…"));
                setProgress(4, 6);
                break;
            case 3:
                setProgress(0, qMax(1, static_cast<int>(m_uploads.size())));
                break;
            default: {
                if (m_done < m_uploads.size()) {
                    if (m_api->takeUploadFailure(m_done)) {
                        m_timer.stop();
                        // Modrinth has the version by then, and it stays there without all of its files.
                        if (m_attachment.appliedVersion > 0)
                            tell(false);
                        emitFailed(QStringLiteral("Uploading %1 failed: the connection dropped").arg(m_uploads.at(m_done).toObject().value(QStringLiteral("file_name")).toString()));
                        return;
                    }
                    setStatus(QStringLiteral("Uploading %1 of %2 files…").arg(m_done + 1).arg(m_uploads.size()));
                    m_done++;
                    setProgress(m_done, qMax(1, static_cast<int>(m_uploads.size())));
                    break;
                }
                m_timer.stop();
                finish();
                break;
            }
        }
    }

    int tell(bool ready)
    {
        const QJsonObject before = m_api->versionOf(m_attachment.id);
        const int version = qMax(0, before.value(QStringLiteral("version")).toInt(0)) + 1;
        QJsonObject next{ { "version", version }, { "ready", ready }, { "modrinth_ids", QJsonArray::fromStringList(m_modrinthIds) }, { "external_files", m_uploads } };
        for (const char* same : { "game_version", "loader", "loader_version" }) {
            if (before.contains(QLatin1String(same)))
                next.insert(QLatin1String(same), before.value(QLatin1String(same)));
        }
        m_api->recordPush(m_attachment.id, m_name, next);
        return version;
    }

    void finish()
    {
        const int version = tell(true);
        m_attachment.appliedVersion = version;
        m_attachment.managedFiles = m_managed;
        m_attachment.lastPushSignature = QStringLiteral("recorded-%1").arg(version);
        const bool configs = !m_attachment.configSpec.isEmpty() && m_attachment.configSpec != QLatin1String("none");
        m_attachment.quickFingerprint = ModrinthShared::quickContentFingerprint(m_gameRoot, configs);
        m_attachment.save(m_root);
        setProgress(6, 6);
        setStatus(QStringLiteral("Pushed version %1.").arg(version));
        emitSucceeded();
    }

    QPointer<RecordedApi> m_api;
    QPointer<BaseInstance> m_instance;
    PushOptions m_options;
    QString m_root;
    QString m_gameRoot;
    QString m_name;
    Attachment m_attachment;
    QStringList m_modrinthIds;
    QJsonArray m_uploads;
    QList<ModrinthShared::ManagedFile> m_managed;
    QTimer m_timer;
    int m_stage = 0;
    int m_done = 0;
    bool m_aborted = false;
};

// The launcher's update of a joined pack, as far as its bookkeeping goes: it brings the attachment
// to the owner's newest version and lists what that version holds. No file is downloaded.
class RecordedUpdate : public Task {
   public:
    RecordedUpdate(RecordedApi* api, BaseInstance* instance, ModrinthShared::PackAsker ask) : m_api(api), m_instance(instance), m_ask(std::move(ask))
    {
        m_timer.setInterval(api->taskStepMs());
        connect(&m_timer, &QTimer::timeout, this, &RecordedUpdate::step);
    }

    bool abort() override
    {
        m_aborted = true;
        // Nothing ticks while it waits for the answer.
        if (!m_timer.isActive() && isRunning()) {
            m_answered = true;
            emitAborted();
        }
        return true;
    }

   protected:
    void executeTask() override
    {
        setAbortable(true);
        setStatus(QStringLiteral("Checking for shared pack updates…"));
        m_timer.start();
    }

   private:
    void step()
    {
        if (m_aborted) {
            m_timer.stop();
            emitAborted();
            return;
        }
        if (!m_api || !m_instance) {
            m_timer.stop();
            emitFailed(QStringLiteral("The instance is gone."));
            return;
        }
        constexpr int ticks = 8;
        if (m_tick == 0) {
            const auto attachment = Attachment::load(m_instance->instanceRoot());
            const QJsonObject version = attachment ? m_api->versionOf(attachment->id) : QJsonObject();
            if (!attachment || version.isEmpty()) {
                m_timer.stop();
                emitFailed(QStringLiteral("Could not fetch the shared pack."));
                return;
            }
            m_attachment = *attachment;
            m_version = version;
            setStatus(QStringLiteral("Updating shared pack to version %1…").arg(version.value(QStringLiteral("version")).toInt()));
        } else if (m_tick <= ticks) {
            setStatus(QStringLiteral("Downloading %1 files…").arg(m_version.value(QStringLiteral("modrinth_ids")).toArray().size()));
            setProgress(m_tick, ticks);
        } else {
            m_timer.stop();
            askFirst();
            return;
        }
        m_tick++;
    }

    void askFirst()
    {
        ModrinthShared::PackQuestion question;
        for (const QJsonValue& value : m_version.value(QStringLiteral("external_files")).toArray()) {
            const QJsonObject file = value.toObject();
            const QString name = file.value(QStringLiteral("file_name")).toString();
            if (file.value(QStringLiteral("file_type")).toString() == QLatin1String("configs"))
                question.settings = 3;
            else if (name != QLatin1String(ModrinthShared::SHARE_META_FILE_NAME))
                question.files.append(name);
        }
        if (!m_ask || question.nothing())
            return finish();
        m_ask(question, [self = QPointer<RecordedUpdate>(this)](bool take) {
            if (!self || self->m_answered)
                return;
            self->m_answered = true;
            if (take)
                return self->finish();
            self->m_attachment.declinedVersion = self->m_version.value(QStringLiteral("version")).toInt();
            self->m_attachment.save(self->m_instance->instanceRoot());
            self->emitFailed(QStringLiteral("The update was left out."));
        });
    }

    void finish()
    {
        QList<ModrinthShared::ManagedFile> managed;
        for (const QJsonValue& id : m_version.value(QStringLiteral("modrinth_ids")).toArray()) {
            QString fileName = id.toString() + QStringLiteral(".jar");
            for (const QJsonValue& value : m_api->versionList()) {
                const QJsonObject known = value.toObject();
                if (known.value(QStringLiteral("id")).toString() == id.toString())
                    fileName = known.value(QStringLiteral("files")).toArray().first().toObject().value(QStringLiteral("filename")).toString(fileName);
            }
            managed.append({ QStringLiteral("mods/") + fileName, QString(), -1, QStringLiteral("modrinth:") + id.toString(), QString() });
        }
        for (const QJsonValue& value : m_version.value(QStringLiteral("external_files")).toArray()) {
            const QJsonObject file = value.toObject();
            const QString type = file.value(QStringLiteral("file_type")).toString();
            const QString name = file.value(QStringLiteral("file_name")).toString();
            if (type == QLatin1String("configs") || name == QLatin1String(ModrinthShared::SHARE_META_FILE_NAME))
                continue;
            const QString folder = type == QLatin1String("resourcepack") ? QStringLiteral("resourcepacks/")
                                   : type == QLatin1String("shader")     ? QStringLiteral("shaderpacks/")
                                   : type == QLatin1String("datapack")   ? QStringLiteral("datapacks/")
                                                                         : QStringLiteral("mods/");
            managed.append({ folder + name, QString(), static_cast<qint64>(file.value(QStringLiteral("file_size")).toDouble(-1)), QStringLiteral("external"), QString() });
        }
        m_attachment.managedFiles = managed;
        m_attachment.appliedVersion = m_version.value(QStringLiteral("version")).toInt();
        m_attachment.lastChangeVersion = m_attachment.appliedVersion;
        m_attachment.save(m_instance->instanceRoot());
        setStatus(QStringLiteral("Shared pack updated to version %1.").arg(m_attachment.appliedVersion));
        emitSucceeded();
    }

    QPointer<RecordedApi> m_api;
    QPointer<BaseInstance> m_instance;
    Attachment m_attachment;
    QJsonObject m_version;
    QTimer m_timer;
    int m_tick = 0;
    ModrinthShared::PackAsker m_ask;
    bool m_answered = false;
    bool m_aborted = false;
};

}  // namespace

Task* RecordedApi::pushTask(BaseInstance* instance, const PushOptions& options)
{
    m_calls[QStringLiteral("pushTask")]++;
    return new RecordedPush(this, instance, options);
}

Task* RecordedApi::updateTask(BaseInstance* instance, int, ModrinthShared::PackAsker ask)
{
    m_calls[QStringLiteral("updateTask")]++;
    return new RecordedUpdate(this, instance, std::move(ask));
}

RecordedPresence::RecordedPresence(const RecordedApi* api, QObject* parent) : PresenceFeed(parent), m_script(api->presenceScript()) {}

QHash<QString, QString> RecordedPresence::statuses() const
{
    return m_table.statuses();
}

void RecordedPresence::start()
{
    if (m_opened)
        return;
    m_opened = true;
    // The first group is what the socket says when it opens.
    tick();
}

bool RecordedPresence::tick()
{
    if (m_next >= m_script.size())
        return false;
    bool changed = false;
    for (const QJsonValue& message : m_script.at(m_next++))
        changed = m_table.apply(message.toObject()) || changed;
    if (changed)
        emit this->changed();
    return true;
}

void RecordedPresence::send(const QString& message)
{
    if (m_table.apply(message))
        emit changed();
}

}  // namespace PortalSocial
