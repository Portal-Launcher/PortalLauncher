// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>

#include "SocialApi.h"
#include "SocialJson.h"

namespace PortalSocial {

// A stand-in for Modrinth that answers from replies that were written down in the shapes the
// services use, and changes them the way the services would when asked to add a friend or
// invite someone. It is for tests and for the scripted run of the interface (Launcher_UI_DRIVER
// builds); nothing in a normal run creates one, and it never touches the network.
//
// A dataset is a folder with some of these files, each the reply of one call:
//   me.json             { id, username, avatar_url }
//   friends.json        GET /v3/friends
//   users.json          every user the other files mention: [{ id, username, avatar_url }]
//   notifications.json  GET /user/{id}/notifications
//   presence.json       [[socket message, ...], ...]: the first group arrives when the socket opens, the rest on tick()
//   packs.json          { "<pack id>": { members, version, info } }: the three replies for that pack
//   invites.json        { "<invite id>": { instance_id, instance_name } }
//   catalog.json        { versions: [...], projects: [...], files: { "<sha1>": <version> } }
class RecordedApi : public QObject, public SocialApi {
    Q_OBJECT

   public:
    explicit RecordedApi(QObject* parent = nullptr);

    // Reads the files of one dataset folder. Missing files are empty replies.
    bool load(const QString& folder, QString* error = nullptr);
    // A made up account list of `count` friends (and a few requests), for lists of any length.
    void loadMany(int count);

    // Avatar names in the files are bare file names; they become pictures from this folder, or none.
    void setAvatarFolder(const QString& folder) { m_avatarFolder = folder; }
    // How long a reply takes, so a page has a moment to show that it is waiting.
    void setDelay(int ms) { m_delay = ms; }
    // Every call fails like a dropped connection.
    void setFailing(bool failing) { m_failing = failing; }
    // How many calls were made, per name, for checking that nothing was asked twice.
    int calls(const QString& name) const { return m_calls.value(name); }

    // Things that happen on Modrinth while the launcher is not looking.
    // Someone invites this account to a pack.
    void addInvite(const QString& packId, const QString& name);
    // Someone joins a pack.
    void addMember(const QString& packId, const QString& userId);
    // The owner of a pack pushes a new version of it.
    void bumpVersion(const QString& packId);
    // The pack a pretend push made or updated: its member list, its version and its name.
    void recordPush(const QString& packId, const QString& name, const QJsonObject& version);
    QJsonObject versionOf(const QString& packId) const { return m_packs.value(packId).toObject().value(QStringLiteral("version")).toObject(); }
    // The Modrinth version a file with this hash belongs to, or nothing.
    QJsonObject fileVersion(const QString& sha1) const { return m_files.value(sha1).toObject(); }
    QJsonArray versionList() const { return m_versions; }
    QString mintPackId() { return QStringLiteral("RecPack%1").arg(++m_minted); }

    // How long one step of a pretend push or update takes.
    void setTaskStepMs(int ms) { m_stepMs = ms; }
    int taskStepMs() const { return m_stepMs; }
    // The next pretend push fails once when it has this many files up. -1 is never.
    void setFailUploadAt(int count) { m_failUploadAt = count; }
    // Says whether to fail now, and forgets the order when it does.
    bool takeUploadFailure(int done);

    QJsonObject me() const { return m_me; }
    // The messages of the presence socket, group by group.
    QList<QJsonArray> presenceScript() const { return m_presence; }

    // SocialApi
    bool signedIn() const override { return !m_me.isEmpty(); }
    QString userId() const override { return m_me.value(QStringLiteral("id")).toString(); }
    QString username() const override { return m_me.value(QStringLiteral("username")).toString(); }
    void friendList(QObject* ctx, Callback cb) override;
    void addFriend(QObject* ctx, const QString& userIdOrName, Callback cb) override;
    void removeFriend(QObject* ctx, const QString& userId, Callback cb) override;
    void users(QObject* ctx, const QStringList& ids, Callback cb) override;
    void userByName(QObject* ctx, const QString& name, Callback cb) override;
    void notifications(QObject* ctx, Callback cb) override;
    void members(QObject* ctx, const QString& packId, Callback cb) override;
    void addMembers(QObject* ctx, const QString& packId, const QStringList& userIds, Callback cb) override;
    void removeMembers(QObject* ctx, const QString& packId, const QStringList& userIds, Callback cb) override;
    void latestVersion(QObject* ctx, const QString& packId, Callback cb) override;
    void packVersion(QObject* ctx, const QString& packId, int number, Callback cb) override;
    void instanceInfo(QObject* ctx, const QString& packId, Callback cb) override;
    void shareMeta(QObject* ctx, const QString& url, Callback cb) override;
    void createInvite(QObject* ctx, const QString& packId, int maxAgeSeconds, int maxUses, Callback cb) override;
    void inviteInfo(QObject* ctx, const QString& inviteId, Callback cb) override;
    void acceptInvite(QObject* ctx, const QString& packId, const QString& inviteId, Callback cb) override;
    void acceptPendingInvite(QObject* ctx, const QString& packId, Callback cb) override;
    void declinePendingInvite(QObject* ctx, const QString& packId, Callback cb) override;
    void deletePack(QObject* ctx, const QString& packId, Callback cb) override;
    void versions(QObject* ctx, const QStringList& versionIds, Callback cb) override;
    void projects(QObject* ctx, const QStringList& projectIds, Callback cb) override;
    void versionFiles(QObject* ctx, const QStringList& sha1s, Callback cb) override;
    // These walk the steps the launcher's tasks take and leave the same files behind, without the network.
    Task* pushTask(BaseInstance* instance, const PushOptions& options) override;
    Task* updateTask(BaseInstance* instance, int confirmedVersion, const QStringList& confirmedFiles) override;

   private:
    using Response = ModrinthShared::Response;

    void reply(QObject* ctx, const Callback& cb, Response response, const QString& call);
    Response ok(const QJsonDocument& doc) const;
    Response failed(int status, const QString& what) const;
    QString userIdFor(const QString& idOrName) const;
    QJsonObject userObject(const QJsonObject& raw) const;
    void removeNotificationFor(const QString& packId);

    QJsonObject m_me;
    QJsonArray m_friends;
    QJsonArray m_users;
    QJsonArray m_notifications;
    QList<QJsonArray> m_presence;
    QJsonObject m_packs;
    QJsonObject m_invites;
    QJsonArray m_versions;
    QJsonArray m_projects;
    QJsonObject m_files;
    QString m_avatarFolder;
    QHash<QString, int> m_calls;
    int m_delay = 60;
    int m_minted = 0;
    int m_stepMs = 140;
    int m_failUploadAt = -1;
    bool m_failing = false;
};

// The presence socket, replayed.
class RecordedPresence : public PresenceFeed {
    Q_OBJECT

   public:
    RecordedPresence(const RecordedApi* api, QObject* parent = nullptr);

    QHash<QString, QString> statuses() const override;
    bool connected() const override { return m_opened; }
    void start() override;

    // The next group of messages, as if the socket had sent them. False when the script has run out.
    bool tick();
    int step() const { return m_next; }
    // Applies one message of the socket's own wording.
    void send(const QString& message);

   private:
    QList<QJsonArray> m_script;
    PresenceTable m_table;
    int m_next = 0;
    bool m_opened = false;
};

}  // namespace PortalSocial
