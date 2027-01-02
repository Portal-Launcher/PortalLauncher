// SPDX-License-Identifier: GPL-3.0-only
#include "SocialApi.h"

#include <QUrl>

#include "modplatform/modrinth/shared/ModrinthFriends.h"
#include "modplatform/modrinth/shared/ModrinthSharedPublishTask.h"
#include "modplatform/modrinth/shared/ModrinthSharedSyncTask.h"

namespace PortalSocial {

namespace {

using ModrinthShared::Auth;

QUrl v3(const QString& path)
{
    return QUrl(QStringLiteral("https://api.modrinth.com/v3") + path);
}

QString encoded(const QString& text)
{
    return QString::fromUtf8(QUrl::toPercentEncoding(text));
}

class LiveApi : public SocialApi {
   public:
    bool signedIn() const override { return ModrinthShared::isSignedIn(); }
    QString userId() const override { return ModrinthShared::userId(); }
    QString username() const override { return ModrinthShared::username(); }

    void friendList(QObject* ctx, Callback cb) override
    {
        ModrinthShared::request(ctx, "GET", v3(QStringLiteral("/friends")), {}, {}, Auth::Labrinth, std::move(cb));
    }
    void addFriend(QObject* ctx, const QString& userIdOrName, Callback cb) override
    {
        ModrinthShared::request(ctx, "POST", v3(QStringLiteral("/friend/") + encoded(userIdOrName)), {}, {}, Auth::Labrinth, std::move(cb));
    }
    void removeFriend(QObject* ctx, const QString& userId, Callback cb) override
    {
        ModrinthShared::request(ctx, "DELETE", v3(QStringLiteral("/friend/") + encoded(userId)), {}, {}, Auth::Labrinth, std::move(cb));
    }
    void users(QObject* ctx, const QStringList& ids, Callback cb) override { ModrinthShared::getUsersByIds(ctx, ids, std::move(cb)); }
    void userByName(QObject* ctx, const QString& name, Callback cb) override { ModrinthShared::lookupUserByName(ctx, name, std::move(cb)); }
    void notifications(QObject* ctx, Callback cb) override { ModrinthShared::getNotifications(ctx, std::move(cb)); }

    void members(QObject* ctx, const QString& packId, Callback cb) override { ModrinthShared::getMembers(ctx, packId, std::move(cb)); }
    void addMembers(QObject* ctx, const QString& packId, const QStringList& userIds, Callback cb) override
    {
        ModrinthShared::addMembers(ctx, packId, userIds, std::move(cb));
    }
    void removeMembers(QObject* ctx, const QString& packId, const QStringList& userIds, Callback cb) override
    {
        ModrinthShared::removeMembers(ctx, packId, userIds, std::move(cb));
    }
    void latestVersion(QObject* ctx, const QString& packId, Callback cb) override { ModrinthShared::getLatestVersion(ctx, packId, std::move(cb)); }
    void packVersion(QObject* ctx, const QString& packId, int number, Callback cb) override { ModrinthShared::getVersion(ctx, packId, number, std::move(cb)); }
    void instanceInfo(QObject* ctx, const QString& packId, Callback cb) override { ModrinthShared::getInstanceInfo(ctx, packId, std::move(cb)); }
    void shareMeta(QObject* ctx, const QString& url, Callback cb) override { ModrinthShared::fetchBytes(ctx, QUrl(url), std::move(cb)); }
    void createInvite(QObject* ctx, const QString& packId, int maxAgeSeconds, int maxUses, Callback cb) override
    {
        ModrinthShared::createInvite(ctx, packId, maxAgeSeconds, maxUses, std::move(cb));
    }
    void inviteInfo(QObject* ctx, const QString& inviteId, Callback cb) override { ModrinthShared::getInviteInfo(ctx, inviteId, std::move(cb)); }
    void acceptInvite(QObject* ctx, const QString& packId, const QString& inviteId, Callback cb) override
    {
        ModrinthShared::acceptInvite(ctx, packId, inviteId, std::move(cb));
    }
    void acceptPendingInvite(QObject* ctx, const QString& packId, Callback cb) override
    {
        ModrinthShared::acceptPendingInvite(ctx, packId, std::move(cb));
    }
    void declinePendingInvite(QObject* ctx, const QString& packId, Callback cb) override
    {
        ModrinthShared::declinePendingInvite(ctx, packId, std::move(cb));
    }
    void deletePack(QObject* ctx, const QString& packId, Callback cb) override { ModrinthShared::deleteRemoteInstance(ctx, packId, std::move(cb)); }

    void versions(QObject* ctx, const QStringList& versionIds, Callback cb) override
    {
        ModrinthShared::getVersionsBulk(ctx, versionIds, std::move(cb));
    }
    void projects(QObject* ctx, const QStringList& projectIds, Callback cb) override
    {
        ModrinthShared::getProjectsBulk(ctx, projectIds, std::move(cb));
    }
    void versionFiles(QObject* ctx, const QStringList& sha1s, Callback cb) override
    {
        ModrinthShared::lookupVersionFiles(ctx, sha1s, std::move(cb));
    }

    Task* pushTask(BaseInstance* instance, const PushOptions& options) override
    {
        auto* task = new ModrinthSharedPublishTask(instance, options.force, options.setConfigSpec ? std::optional<QString>(options.configSpec) : std::nullopt);
        if (options.setOptional) {
            task->setOptional(options.optionalProjects, options.optionalFiles);
            task->setLeftOut(options.leftOut);
        }
        return task;
    }
    Task* updateTask(BaseInstance* instance, int confirmedVersion, ModrinthShared::PackAsker ask) override
    {
        auto* task = new ModrinthSharedSyncTask(instance, /*softFail*/ false);
        task->setConfirmed(confirmedVersion);
        if (ask)
            task->setAsker(std::move(ask));
        return task;
    }
};

// The launcher's own presence socket, read through the friends service that owns it.
class LivePresence : public PresenceFeed {
   public:
    explicit LivePresence(QObject* parent) : PresenceFeed(parent)
    {
        connect(ModrinthFriends::get(), &ModrinthFriends::changed, this, &PresenceFeed::changed);
    }

    QHash<QString, QString> statuses() const override
    {
        QHash<QString, QString> out;
        for (const ModrinthFriends::Friend& person : ModrinthFriends::get()->friends()) {
            if (person.online)
                out.insert(person.userId, person.playing);
        }
        return out;
    }
    bool connected() const override { return ModrinthFriends::get()->socketConnected(); }
    void start() override
    {
        if (!ModrinthShared::isSignedIn())
            return;
        ModrinthFriends::get()->ensureConnected();
        // The socket only names people; the list it reads them against comes from here.
        ModrinthFriends::get()->refresh();
    }
};

}  // namespace

SocialApi* liveApi()
{
    static LiveApi api;
    return &api;
}

PresenceFeed* livePresence(QObject* parent)
{
    return new LivePresence(parent);
}

}  // namespace PortalSocial
