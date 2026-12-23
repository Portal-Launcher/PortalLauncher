// SPDX-License-Identifier: GPL-3.0-only
#include "PeopleApi.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>

#include "Application.h"
#include "Service.h"
#include "Worlds.h"

namespace PortalAccount {

namespace {

using PortalSocial::SocialApi;
using ModrinthShared::Response;

bool isId(const QString& text)
{
    static const QRegularExpression shape(QStringLiteral("^[0-9a-f]{32}$"));
    return shape.match(text).hasMatch();
}

Response fromReply(const Reply& reply)
{
    Response out;
    out.ok = reply.ok;
    out.status = reply.status;
    out.error = reply.message;
    out.json = QJsonDocument(reply.body);
    return out;
}

// Later, on the next turn of the loop, like every answer that came over the network.
void answerSoon(QObject* ctx, const SocialApi::Callback& cb, const QJsonDocument& json, int status = 200)
{
    if (!cb)
        return;
    Response out;
    out.ok = status == 200;
    out.status = status;
    out.json = json;
    QTimer::singleShot(0, ctx ? ctx : qApp, [cb, out] { cb(out); });
}

Service::Callback then(const SocialApi::Callback& cb)
{
    return [cb](const Reply& reply) {
        if (reply.ok)
            Service::get()->refreshPeople();
        if (cb)
            cb(fromReply(reply));
    };
}

// Adding or accepting somebody in this launcher is also what lets them into a world that is open to friends.
Service::Callback thenMet(const SocialApi::Callback& cb, const QString& id, const QString& name = {})
{
    return [cb, id, name](const Reply& reply) {
        if (reply.ok && !id.isEmpty())
            Worlds::get()->met(id);
        else if (reply.ok)
            Worlds::get()->metByName(name);
        if (reply.ok)
            Service::get()->refreshPeople();
        if (cb)
            cb(fromReply(reply));
    };
}

class PeopleApi : public SocialApi {
   public:
    bool signedIn() const override { return Service::get()->signedIn(); }
    QString userId() const override { return Service::get()->id(); }
    QString username() const override { return Service::get()->name(); }

    // Not heard from the service yet is no answer, which is something else than an empty list.
    void friendList(QObject* ctx, Callback cb) override
    {
        const People& people = Service::get()->people();
        answerSoon(ctx, cb, friendListJson(people, userId()), people.loaded() ? 200 : 0);
    }

    void addFriend(QObject* ctx, const QString& userIdOrName, Callback cb) override
    {
        Service* service = Service::get();
        const auto& waiting = service->people().incoming();
        if (std::any_of(waiting.begin(), waiting.end(), [&](const Request& one) { return one.id == userIdOrName; })) {
            service->call(ctx, "POST", QStringLiteral("/friends/requests/%1/accept").arg(userIdOrName), {}, thenMet(cb, userIdOrName));
            return;
        }
        if (!isId(userIdOrName)) {
            service->call(ctx, "POST", QStringLiteral("/friends/requests"), { { QStringLiteral("name"), userIdOrName } }, thenMet(cb, QString(), userIdOrName));
            return;
        }
        // By ID the service wants Mojang's own word for who that is: the signed profile, fetched here.
        QNetworkRequest request(QUrl(QStringLiteral("https://sessionserver.mojang.com/session/minecraft/profile/%1?unsigned=false").arg(userIdOrName)));
        request.setTransferTimeout(15 * 1000);
        QNetworkReply* reply = APPLICATION->network()->get(request);
        QObject::connect(reply, &QNetworkReply::finished, ctx ? ctx : qApp, [reply, ctx, cb, userIdOrName, asker = service->id()] {
            reply->deleteLater();
            // Another account was switched to while Mojang answered: the request was this one's to send, not theirs.
            if (Service::get()->id() != asker || !Service::get()->signedIn()) {
                if (cb) {
                    Response out;
                    out.status = 409;
                    out.error = QCoreApplication::translate("PortalAccount::PeopleApi", "The account was switched before the request went out. Nothing was sent.");
                    cb(out);
                }
                return;
            }
            QJsonObject signedProfile;
            for (const auto& value : QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("properties")).toArray()) {
                const QJsonObject one = value.toObject();
                if (one.value(QStringLiteral("name")).toString() == QLatin1String("textures"))
                    signedProfile = QJsonObject{ { QStringLiteral("value"), one.value(QStringLiteral("value")) }, { QStringLiteral("signature"), one.value(QStringLiteral("signature")) } };
            }
            if (signedProfile.isEmpty()) {
                if (cb) {
                    Response out;
                    out.status = 502;
                    out.error = QCoreApplication::translate("PortalAccount::PeopleApi", "Minecraft's services did not say who that player is. Try again in a moment, or add them by name.");
                    cb(out);
                }
                return;
            }
            Service::get()->call(ctx, "POST", QStringLiteral("/friends/requests"), { { QStringLiteral("profile"), signedProfile } }, thenMet(cb, userIdOrName));
        });
    }

    void removeFriend(QObject* ctx, const QString& userId, Callback cb) override
    {
        Service* service = Service::get();
        const QString path = service->people().find(userId) ? QStringLiteral("/friends/") : QStringLiteral("/friends/requests/");
        Worlds::get()->parted(userId);
        service->call(ctx, "DELETE", path + userId, {}, then(cb));
    }

    void users(QObject* ctx, const QStringList& ids, Callback cb) override
    {
        const Service* service = Service::get();
        QJsonArray out;
        for (const QString& id : ids) {
            // Portal only passes on names Mojang vouched for, so a request to somebody it has not looked up yet has none.
            QString name = id == service->id() ? service->name() : service->nameFor(id);
            if (name.isEmpty())
                name = QCoreApplication::translate("PortalAccount", "Minecraft player %1").arg(id.right(4));
            if (!name.isEmpty())
                out.append(QJsonObject{ { QStringLiteral("id"), id }, { QStringLiteral("username"), name } });
        }
        answerSoon(ctx, cb, QJsonDocument(out));
    }

    void userByName(QObject* ctx, const QString&, Callback cb) override { answerSoon(ctx, cb, {}, 404); }

    // ---- Shared packs stay on Modrinth.
    void notifications(QObject* ctx, Callback cb) override { packs()->notifications(ctx, std::move(cb)); }
    void members(QObject* ctx, const QString& packId, Callback cb) override { packs()->members(ctx, packId, std::move(cb)); }
    void addMembers(QObject* ctx, const QString& packId, const QStringList& userIds, Callback cb) override
    {
        packs()->addMembers(ctx, packId, userIds, std::move(cb));
    }
    void removeMembers(QObject* ctx, const QString& packId, const QStringList& userIds, Callback cb) override
    {
        packs()->removeMembers(ctx, packId, userIds, std::move(cb));
    }
    void latestVersion(QObject* ctx, const QString& packId, Callback cb) override { packs()->latestVersion(ctx, packId, std::move(cb)); }
    void packVersion(QObject* ctx, const QString& packId, int number, Callback cb) override { packs()->packVersion(ctx, packId, number, std::move(cb)); }
    void instanceInfo(QObject* ctx, const QString& packId, Callback cb) override { packs()->instanceInfo(ctx, packId, std::move(cb)); }
    void createInvite(QObject* ctx, const QString& packId, int maxAgeSeconds, int maxUses, Callback cb) override
    {
        packs()->createInvite(ctx, packId, maxAgeSeconds, maxUses, std::move(cb));
    }
    void inviteInfo(QObject* ctx, const QString& inviteId, Callback cb) override { packs()->inviteInfo(ctx, inviteId, std::move(cb)); }
    void acceptInvite(QObject* ctx, const QString& packId, const QString& inviteId, Callback cb) override
    {
        packs()->acceptInvite(ctx, packId, inviteId, std::move(cb));
    }
    void acceptPendingInvite(QObject* ctx, const QString& packId, Callback cb) override { packs()->acceptPendingInvite(ctx, packId, std::move(cb)); }
    void declinePendingInvite(QObject* ctx, const QString& packId, Callback cb) override { packs()->declinePendingInvite(ctx, packId, std::move(cb)); }
    void shareMeta(QObject* ctx, const QString& url, Callback cb) override { packs()->shareMeta(ctx, url, std::move(cb)); }
    void deletePack(QObject* ctx, const QString& packId, Callback cb) override { packs()->deletePack(ctx, packId, std::move(cb)); }
    void versions(QObject* ctx, const QStringList& versionIds, Callback cb) override { packs()->versions(ctx, versionIds, std::move(cb)); }
    void projects(QObject* ctx, const QStringList& projectIds, Callback cb) override { packs()->projects(ctx, projectIds, std::move(cb)); }
    void versionFiles(QObject* ctx, const QStringList& sha1s, Callback cb) override { packs()->versionFiles(ctx, sha1s, std::move(cb)); }
    Task* pushTask(BaseInstance* instance, const PortalSocial::PushOptions& options) override { return packs()->pushTask(instance, options); }
    Task* updateTask(BaseInstance* instance, int confirmedVersion, ModrinthShared::PackAsker ask) override
    {
        return packs()->updateTask(instance, confirmedVersion, std::move(ask));
    }

   private:
    static SocialApi* packs() { return PortalSocial::liveApi(); }
};

class PeoplePresence : public PortalSocial::PresenceFeed {
   public:
    explicit PeoplePresence(QObject* parent) : PresenceFeed(parent)
    {
        Service* service = Service::get();
        connect(service, &Service::peopleChanged, this, [this](bool) { emit changed(); });
        connect(service, &Service::lineChanged, this, [this] { emit changed(); });
    }

    QHash<QString, QString> statuses() const override
    {
        QHash<QString, QString> out;
        for (const Person& person : Service::get()->people().friends()) {
            if (person.state == Person::State::Offline)
                continue;
            // a game without a name is still a game
            const QString doing = person.game.name.isEmpty() ? QCoreApplication::translate("PortalAccount", "Minecraft") : person.game.name;
            out.insert(person.id, person.state == Person::State::Playing ? doing : QString());
        }
        return out;
    }
    bool connected() const override { return Service::get()->online(); }
    void start() override {}
    QVariantMap details(const QString& userId) const override
    {
        const Person* person = Service::get()->people().find(userId);
        if (!person || person->state == Person::State::Offline)
            return {};
        const char* world = person->join == Person::Join::Open ? "open" : person->join == Person::Join::Ask ? "ask" : "";
        return { { QStringLiteral("idle"), person->state == Person::State::Idle },
                 { QStringLiteral("since"), static_cast<double>(person->since) },
                 { QStringLiteral("world"), QString::fromLatin1(world) },
                 { QStringLiteral("worldName"), person->world },
                 { QStringLiteral("worldInside"), person->inside },
                 { QStringLiteral("game"), person->game.json().toVariantMap() },
                 { QStringLiteral("upUntil"), static_cast<double>(person->upUntil) },
                 { QStringLiteral("upGame"), person->upGame.name },
                 { QStringLiteral("upWant"), person->upGame.valid() ? person->upGame.json().toVariantMap() : QVariantMap() } };
    }
};

}  // namespace

QJsonDocument friendListJson(const People& people, const QString& me)
{
    QJsonArray out;
    const auto add = [&](const QString& to, const QString& from, bool accepted, qint64 when, bool confirmed = true) {
        out.append(QJsonObject{ { QStringLiteral("id"), to },
                                { QStringLiteral("friend_id"), from },
                                { QStringLiteral("accepted"), accepted },
                                { QStringLiteral("created"), QDateTime::fromMSecsSinceEpoch(when).toUTC().toString(Qt::ISODateWithMs) },
                                { QStringLiteral("confirmed"), confirmed } });
    };
    for (const Person& person : people.friends())
        add(me, person.id, true, person.friendsSince, person.confirmed);
    for (const Request& one : people.incoming())
        add(me, one.id, false, one.created);
    for (const Request& one : people.outgoing())
        add(one.id, me, false, one.created);
    return QJsonDocument(out);
}

PortalSocial::SocialApi* peopleApi()
{
    static PeopleApi api;
    return &api;
}

PortalSocial::PresenceFeed* peoplePresence(QObject* parent)
{
    return new PeoplePresence(parent);
}

}  // namespace PortalAccount
