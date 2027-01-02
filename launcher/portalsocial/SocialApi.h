// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include "modplatform/modrinth/shared/ModrinthSharedApi.h"
#include "modplatform/modrinth/shared/PackQuestion.h"

class BaseInstance;
class Task;

namespace PortalSocial {

// What a push sends along besides the files it finds.
struct PushOptions {
    // "" shares no config files, "all" shares them; an existing share keeps its own when this is not set.
    bool setConfigSpec = false;
    QString configSpec;
    // The mods friends may switch off, for a share that has no attachment to keep them in yet.
    bool setOptional = false;
    QStringList optionalProjects;
    QStringList optionalFiles;
    // The mods that stay with the owner, set together with the ones above.
    QStringList leftOut;
    // Push even when nothing seems to have changed.
    bool force = false;
};

// Every call the friends page and the shared-pack code make to Modrinth, in one place. The live
// implementation forwards to the launcher's existing client (ModrinthShared::*). A test, or a
// scripted run, brings one that answers from replies that were written down, and the code that
// reads them cannot tell the difference. Replies arrive on the thread that asked, later, and
// never when `ctx` has been destroyed.
class SocialApi {
   public:
    using Callback = ModrinthShared::Callback;

    virtual ~SocialApi() = default;

    // The account
    virtual bool signedIn() const = 0;
    virtual QString userId() const = 0;
    virtual QString username() const = 0;

    // Friends (the main API, v3)
    virtual void friendList(QObject* ctx, Callback cb) = 0;
    // Sends a request, or accepts the one that is waiting.
    virtual void addFriend(QObject* ctx, const QString& userIdOrName, Callback cb) = 0;
    // Removes a friend, cancels a request you sent, or declines one you got.
    virtual void removeFriend(QObject* ctx, const QString& userId, Callback cb) = 0;
    virtual void users(QObject* ctx, const QStringList& ids, Callback cb) = 0;
    virtual void userByName(QObject* ctx, const QString& name, Callback cb) = 0;
    virtual void notifications(QObject* ctx, Callback cb) = 0;

    // Shared packs (the shared-instances service)
    virtual void members(QObject* ctx, const QString& packId, Callback cb) = 0;
    virtual void addMembers(QObject* ctx, const QString& packId, const QStringList& userIds, Callback cb) = 0;
    virtual void removeMembers(QObject* ctx, const QString& packId, const QStringList& userIds, Callback cb) = 0;
    virtual void latestVersion(QObject* ctx, const QString& packId, Callback cb) = 0;
    // An earlier one, with everything that was in it.
    virtual void packVersion(QObject* ctx, const QString& packId, int number, Callback cb) = 0;
    virtual void instanceInfo(QObject* ctx, const QString& packId, Callback cb) = 0;
    // The file Portal sends along with a version, from the address the version gives for it.
    virtual void shareMeta(QObject* ctx, const QString& url, Callback cb) = 0;
    virtual void createInvite(QObject* ctx, const QString& packId, int maxAgeSeconds, int maxUses, Callback cb) = 0;
    virtual void inviteInfo(QObject* ctx, const QString& inviteId, Callback cb) = 0;
    virtual void acceptInvite(QObject* ctx, const QString& packId, const QString& inviteId, Callback cb) = 0;
    virtual void acceptPendingInvite(QObject* ctx, const QString& packId, Callback cb) = 0;
    virtual void declinePendingInvite(QObject* ctx, const QString& packId, Callback cb) = 0;
    virtual void deletePack(QObject* ctx, const QString& packId, Callback cb) = 0;

    // Modrinth's public catalogue; these only read.
    virtual void versions(QObject* ctx, const QStringList& versionIds, Callback cb) = 0;
    virtual void projects(QObject* ctx, const QStringList& projectIds, Callback cb) = 0;
    virtual void versionFiles(QObject* ctx, const QStringList& sha1s, Callback cb) = 0;

    // The launcher's own long jobs, not started yet; whoever asks owns them. Their status and progress
    // are the ones of the launcher's tasks: a push counts 1..6 while it gets ready and then the files
    // it has uploaded; an update counts the bytes it has downloaded.
    virtual Task* pushTask(BaseInstance* instance, const PushOptions& options) = 0;
    // The person has seen what `confirmedVersion` changes; -1 when nothing was shown yet. `ask` is for what they have to
    // say yes to once everything is here and before any of it goes in.
    virtual Task* updateTask(BaseInstance* instance, int confirmedVersion, ModrinthShared::PackAsker ask) = 0;
};

// Who is online and what they play. The live one reads the launcher's presence socket; a recorded
// one replays the messages that socket sent.
class PresenceFeed : public QObject {
    Q_OBJECT

   public:
    using QObject::QObject;

    // User id to the pack they are playing; empty when they are online and not in one.
    virtual QHash<QString, QString> statuses() const = 0;
    // Whether the feed can say who is online at all. When it cannot, nobody is claimed to be offline.
    virtual bool connected() const = 0;
    // Opens the socket when signed in; safe to call again.
    virtual void start() = 0;
    // More about somebody than the name of their pack, for a service that knows more: { idle, since, world, game }.
    virtual QVariantMap details(const QString& userId) const
    {
        Q_UNUSED(userId)
        return {};
    }

   signals:
    void changed();
};

// The ones for the real account.
SocialApi* liveApi();
PresenceFeed* livePresence(QObject* parent);

}  // namespace PortalSocial
