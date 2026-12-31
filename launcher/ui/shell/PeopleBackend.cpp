// SPDX-License-Identifier: GPL-3.0-only
#include "PeopleBackend.h"

#include <QColor>
#include <QDateTime>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <utility>

#include "Application.h"
#include "FriendsPlayers.h"
#include "ShellApp.h"
#include "ShellWindow.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverParse.h"
#include "lifetime/LifeKeeper.h"
#include "lifetime/Traits.h"
#include "minecraft/auth/AccountList.h"
#include "portalaccount/PlayLedger.h"
#include "portalaccount/Service.h"
#include "portalsocial/PlayerLog.h"

namespace Portal {

using PortalAccount::Reply;
using PortalAccount::Service;

namespace {

QString str(const char* text)
{
    return QString::fromLatin1(text);
}

qint64 now()
{
    return QDateTime::currentMSecsSinceEpoch();
}

Service* service()
{
    return Service::available() ? Service::get() : nullptr;
}

}  // namespace

PeopleBackend* PeopleBackend::of(Window* window)
{
    if (!window || !window->app())
        return nullptr;
    if (auto* there = window->findChild<PeopleBackend*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new PeopleBackend(window->app(), window);
}

PeopleBackend::PeopleBackend(App* app, QObject* parent) : QObject(parent), m_app(app)
{
    m_packsSoon.setSingleShot(true);
    m_packsSoon.setInterval(30);
    connect(&m_packsSoon, &QTimer::timeout, this, &PeopleBackend::lookUpPacks);
    connect(PlayerWatch::instance(), &PlayerWatch::signedProfile, this, &PeopleBackend::tellSeen);
    // Mojang goes on giving out the old profile for a minute after a change.
    m_skinSoon.setSingleShot(true);
    m_skinSoon.setInterval(75 * 1000);
    connect(&m_skinSoon, &QTimer::timeout, this, [this] {
        // Only for somebody who shows their skins; the service would not keep it either.
        const QString who = m_mineKept.value(str("who")).toMap().value(str("skins")).toString();
        if (!available() || who.isEmpty() || who == QLatin1String("nobody"))
            return;
        service()->signedProfile(this, [this](const QJsonObject& profile) {
            if (!profile.isEmpty())
                changeSkins({ { str("profile"), profile } }, {}, {});
        });
    });

    connect(Lifetime::LifeKeeper::get(), &Lifetime::LifeKeeper::changed, this, [this] {
        m_life.clear();
        emit lifeChanged();
    });

    Service* at = service();
    if (!at)
        return;
    m_account = at->id();
    connect(at, &Service::stateChanged, this, [this, at] {
        if (at->id() != m_account)
            startOver();
        emit accountChanged();
        bump();
    });
    connect(at, &Service::meChanged, this, &PeopleBackend::accountChanged);
    // Statistics were turned on or off, here or on another PC: what is said about who sees them turns with it.
    connect(at, &Service::meChanged, this, [this, at] {
        const Lifetime::LifeKeeper* keeper = Lifetime::LifeKeeper::get();
        if (m_life.isEmpty() || (m_life.value(str("kept")).toBool() == (!available() || keeper->sharing(at->id())) && m_life.value(str("tell")).toBool() == keeper->tellDue()))
            return;
        m_life.clear();
        emit lifeChanged();
    });
    // The service gave a badge while Portal was not running. Your own profile says which, and the bell says it from there.
    connect(at, &Service::meChanged, this, [this, at] {
        if (at->me().value(str("badgeNews")).toBool() && m_mine.isEmpty())
            loadMine();
    });
    // Somebody came, went or was blocked: what they show this player is another thing now.
    connect(at, &Service::heard, this, [this](const QJsonObject& message) {
        const QString kind = message.value(str("t")).toString();
        const QString id = message.value(str("id")).toString();
        if (kind == QLatin1String("friend") || kind == QLatin1String("friend.gone") || kind == QLatin1String("compare")) {
            m_people.remove(id);
            m_comparisons.remove(id);
            bump();
        }
        // A badge was given, or an account was connected in the browser.
        if (kind == QLatin1String("badge") || kind == QLatin1String("links"))
            loadMine();
        // The account says what a badge brings: with Tester, early versions of Portal.
        if (kind == QLatin1String("badge"))
            PortalAccount::Service::get()->refreshMe();
        if (kind == QLatin1String("guest")) {
            // On this player's profile, or an answer on a friend's. What is on the screen stays until the new one is there.
            for (Answer& known : m_guests)
                known.asked = 0;
            m_latelyAt = 0;
            loadMine();
            bump();
            emit guestCame();
        }
        if (kind == QLatin1String("friend") || kind == QLatin1String("friend.gone")) {
            m_guests.remove(id);
            m_latelyAt = 0;
        }
        if (kind == QLatin1String("compare") || kind == QLatin1String("hello") || kind == QLatin1String("friend.gone"))
            emit comparesChanged();
    });
}

bool PeopleBackend::available() const
{
    return service() && service()->signedIn();
}

QString PeopleBackend::myId() const
{
    return service() ? service()->id() : QString();
}

QString PeopleBackend::myName() const
{
    return service() ? service()->name() : QString();
}

int PeopleBackend::myNumber() const
{
    // 0 is somebody's number, so what is not there is not 0.
    return service() ? service()->me().value(str("number")).toInt(-1) : -1;
}

// Another account: nothing one player was shown is shown to the next.
void PeopleBackend::startOver()
{
    m_account = myId();
    m_people.clear();
    m_comparisons.clear();
    m_views.clear();
    m_mine.clear();
    m_mineKept.clear();
    m_saving.clear();
    m_sending = 0;
    m_follows.clear();
    m_followsAsking = false;
    m_capesTold.clear();
    m_guests.clear();
    m_circles.clear();
    m_lately.clear();
    m_latelyAt = 0;
    m_latelyAsking = false;
    m_skinSoon.stop();
    m_minecraftAsked = false;
    setCheckingCreator(false);
    emit mineChanged();
    emit followsChanged();
    emit comparesChanged();
    emit latelyChanged();
}

// Several answers in one turn redraw once.
void PeopleBackend::bump()
{
    if (m_bumping)
        return;
    m_bumping = true;
    QMetaObject::invokeMethod(
        this,
        [this] {
            m_bumping = false;
            m_revision++;
            emit changed();
        },
        Qt::QueuedConnection);
}

void PeopleBackend::say(const QString& kind, const QString& title, const QString& detail)
{
    if (m_app)
        m_app->toast(kind, title, detail);
}

void PeopleBackend::sayProblem(const QString& title, const Reply& reply)
{
    say(str("error"), title, reply.status == 0 ? tr("Portal could not be reached. Nothing was changed.") : reply.message);
}

// ---------------------------------------------------------------------------
// Looking at people

void PeopleBackend::open(const QString& id, const QString& name)
{
    const QString plain = PortalSocial::plainUuid(id);
    if (plain.isEmpty())
        return;
    if (plain != m_account)
        PortalAccount::PlayLedger::count(str("profile.open"));
    emit openRequested(plain, name);
}

QVariantList PeopleBackend::known(const QString& text, int limit) const
{
    QVariantList out;
    QSet<QString> there{ PortalSocial::plainUuid(myId()) };
    const QString wanted = text.trimmed().toLower();
    if (!wanted.isEmpty()) {
        for (const QVariant& one : m_follows.value(QStringLiteral("following")).toList()) {
            const QVariantMap person = one.toMap();
            const QString id = PortalSocial::plainUuid(person.value(QStringLiteral("id")).toString());
            const QString name = person.value(QStringLiteral("name")).toString();
            if (there.contains(id) || !name.toLower().contains(wanted) || out.size() >= limit)
                continue;
            there.insert(id);
            out.append(QVariantMap{ { "id", id }, { "name", name }, { "was", QString() }, { "met", 0 }, { "follows", true } });
        }
    }
    for (const PortalSocial::PlayerLog::Known& one : PlayerWatch::instance()->search(text, limit + static_cast<int>(there.size()))) {
        if (there.contains(one.uuid) || out.size() >= limit)
            continue;
        out.append(QVariantMap{ { "id", one.uuid }, { "name", one.name }, { "was", one.was }, { "met", static_cast<double>(one.met) }, { "follows", false } });
    }
    return out;
}

void PeopleBackend::setLooking(const QString& name, const QString& state)
{
    const QVariantMap next = state.isEmpty() ? QVariantMap() : QVariantMap{ { str("name"), name }, { str("state"), state } };
    if (next == m_looking)
        return;
    m_looking = next;
    emit lookingChanged();
}

void PeopleBackend::stopLooking()
{
    m_look++;
    setLooking({}, {});
}

void PeopleBackend::lookUp(const QString& typed)
{
    static const QRegularExpression Name(str("^[A-Za-z0-9_]{1,16}$"));
    const QString name = typed.trimmed();
    // Asked already: a second press of Enter is no second question.
    if (m_looking.value(str("state")).toString() == QLatin1String("asking") && m_looking.value(str("name")).toString().compare(name, Qt::CaseInsensitive) == 0)
        return;
    const int look = ++m_look;
    if (!Name.match(name).hasMatch()) {
        setLooking(name, str("nobody"));
        return;
    }
    setLooking(name, str("asking"));
    PlayerWatch::instance()->lookupName(name, this, [this, look, name](const QString& uuid, const QString& proper, int status) {
        if (look != m_look)
            return;
        if (!uuid.isEmpty()) {
            setLooking({}, {});
            open(uuid, proper);
            return;
        }
        setLooking(name, status == 404 || status == 204 || status == 400 ? str("nobody") : status == 429 ? str("limited") : str("offline"));
    });
}

QVariantMap PeopleBackend::show(const Answer& answer, const QString& part) const
{
    QVariantMap out{ { str("state"), answer.state }, { str("message"), answer.message }, { str("at"), static_cast<double>(answer.at) } };
    if (part.isEmpty())
        out.insert(answer.body);
    else
        out.insert(part, answer.body.value(part));
    return out;
}

// Asks for one thing and keeps the answer. A question that is on its way is not asked twice, and one that failed is
// asked again by itself only after a while.
void PeopleBackend::ask(Answers& into, const QString& key, const QString& path)
{
    if (into.size() >= kKept && !into.contains(key)) {
        const auto oldest = std::min_element(into.cbegin(), into.cend(), [](const Answer& a, const Answer& b) { return a.asked < b.asked; });
        into.erase(oldest);
    }
    Answer& answer = into[key];
    if (answer.asking)
        return;
    answer.asking = true;
    answer.asked = now();
    if (answer.body.isEmpty())
        answer.state = str("loading");
    const QString account = m_account;
    Answers* const table = &into;
    // A turn later: this is reached from a binding, which must not change what it reads.
    QMetaObject::invokeMethod(
        this,
        [this, account, key, path, table] {
            if (!available() || account != m_account)
                return;
            service()->call(this, "GET", path, {}, [this, account, key, table](const Reply& reply) {
                if (account != m_account)
                    return;
                const auto at = table->find(key);
                if (at == table->end())
                    return;
                at->asking = false;
                if (reply.ok) {
                    at->state = str("ready");
                    at->message.clear();
                    at->at = now();
                    at->body = reply.body.toVariantMap();
                } else {
                    at->state = reply.status == 0 ? str("offline") : str("failed");
                    at->message = reply.message;
                    // The service answered that there is nothing: what was shown before is not shown any more.
                    if (reply.status == 404)
                        at->body.clear();
                }
                bump();
            });
        },
        Qt::QueuedConnection);
}

QVariantMap PeopleBackend::person(const QString& id)
{
    const QString plain = PortalSocial::plainUuid(id);
    if (plain.isEmpty() || !available())
        return { { str("state"), str("off") } };
    const auto known = m_people.constFind(plain);
    if (known == m_people.cend() || (!known->asking && now() - known->asked > kFreshMs))
        ask(m_people, plain, str("/people/") + plain);
    return show(m_people.value(plain), str("profile"));
}

void PeopleBackend::tellSeen(const QString& plain, const QString& value, const QString& signature)
{
    // Only somebody whose profile is or was open here. Portal is not told whom else this PC asks Mojang about, such as
    // the players on a server.
    if (!available() || plain == m_account || !m_people.contains(plain))
        return;
    const QJsonObject profile{ { str("value"), value }, { str("signature"), signature } };
    service()->call(this, "POST", QStringLiteral("/people/%1/seen").arg(plain), { { str("profile"), profile } }, [this, plain, account = m_account](const Reply& reply) {
        const auto at = m_people.find(plain);
        // Not said when it fails: the page has what it asked for itself.
        if (!reply.ok || account != m_account || at == m_people.end())
            return;
        at->body = reply.body.toVariantMap();
        at->state = str("ready");
        at->message.clear();
        at->at = now();
        bump();
    });
}

void PeopleBackend::refresh(const QString& id)
{
    const QString plain = PortalSocial::plainUuid(id);
    if (plain.isEmpty() || !available())
        return;
    ask(m_people, plain, str("/people/") + plain);
    if (m_comparisons.contains(plain))
        ask(m_comparisons, plain, str("/compares/") + plain);
    bump();
}

void PeopleBackend::report(const QString& id, const QString& why, const QString& version)
{
    if (!available())
        return;
    service()->call(this, "POST", QStringLiteral("/people/%1/report").arg(PortalSocial::plainUuid(id)), { { str("why"), why }, { str("version"), version } }, [this](const Reply& reply) {
        if (reply.ok)
            say(str("success"), tr("Report sent"), tr("Portal staff will check it. The player isn't told who reported them."));
        else
            sayProblem(tr("The report could not be sent"), reply);
    });
}

// ---------------------------------------------------------------------------
// Following

void PeopleBackend::follow(const QString& id, const QString& name, bool on)
{
    const QString plain = PortalSocial::plainUuid(id);
    if (plain.isEmpty() || !available())
        return;
    const auto show = [this, plain](bool follows) {
        const auto at = m_people.find(plain);
        if (at != m_people.end()) {
            QVariantMap profile = at->body.value(str("profile")).toMap();
            // The number beside it goes along, before the service has said it.
            QVariantMap counts = profile.value(str("counts")).toMap();
            if (counts.contains(str("followers")) && profile.value(str("follows")).toBool() != follows) {
                counts.insert(str("followers"), std::max(0, counts.value(str("followers")).toInt() + (follows ? 1 : -1)));
                profile.insert(str("counts"), counts);
            }
            profile.insert(str("follows"), follows);
            at->body.insert(str("profile"), profile);
        }
        bump();
    };
    show(on);
    service()->call(this, on ? "PUT" : "DELETE", str("/follows/") + plain, {}, [this, show, on, name, plain, account = m_account](const Reply& reply) {
        if (account != m_account)
            return;
        if (!reply.ok) {
            show(!on);
            sayProblem(on ? tr("Could not follow %1").arg(name) : tr("Could not unfollow %1").arg(name), reply);
            return;
        }
        emit followed(plain, on);
        // Both lists are other than they were.
        m_circles.remove(plain + str("/people/followers"));
        m_circles.remove(m_account + str("/people/following"));
        if (on)
            say(str("success"), tr("Following %1").arg(name), tr("You'll see what they make public first, such as reviews in Discover. They can see that you follow them."));
        if (!m_follows.isEmpty())
            loadFollows(false);
    });
}

QVariantMap PeopleBackend::circle(const QString& id, const QString& list)
{
    const QString plain = PortalSocial::plainUuid(id);
    if (plain.isEmpty() || !available())
        return { { str("state"), str("off") } };
    const QString key = plain + str("/people/") + list;
    const auto known = m_circles.constFind(key);
    if (known == m_circles.cend() || (!known->asking && now() - known->asked > kFreshMs))
        ask(m_circles, key, str("/people/") + key);
    const Answer answer = m_circles.value(key);
    QVariantMap out = answer.body;
    out.insert(str("state"), answer.state);
    return out;
}

void PeopleBackend::moreCircle(const QString& id, const QString& list)
{
    const QString key = PortalSocial::plainUuid(id) + str("/people/") + list;
    const auto known = m_circles.find(key);
    if (!available() || known == m_circles.end() || known->asking || !known->body.contains(str("next")))
        return;
    known->asking = true;
    known->body.insert(str("more"), true);
    bump();
    const int from = known->body.value(str("next")).toInt();
    service()->call(this, "GET", QStringLiteral("/people/%1?from=%2").arg(key).arg(from), {}, [this, key, from, account = m_account](const Reply& reply) {
        if (account != m_account)
            return;
        const auto at = m_circles.find(key);
        if (at == m_circles.end())
            return;
        at->asking = false;
        at->body.remove(str("more"));
        // Read again from the start in between: what came belongs to the list before.
        if (reply.ok && at->body.value(str("next")).toInt() == from) {
            const QVariantMap page = reply.body.toVariantMap();
            at->body.insert(str("people"), at->body.value(str("people")).toList() + page.value(str("people")).toList());
            at->body.insert(str("hidden"), at->body.value(str("hidden")).toInt() + page.value(str("hidden")).toInt());
            if (page.contains(str("next")))
                at->body.insert(str("next"), page.value(str("next")));
            else
                at->body.remove(str("next"));
        } else if (!reply.ok) {
            sayProblem(tr("The rest of the list could not be loaded"), reply);
        }
        bump();
    });
}

void PeopleBackend::reloadCircle(const QString& id, const QString& list)
{
    const QString key = PortalSocial::plainUuid(id) + str("/people/") + list;
    if (!available())
        return;
    ask(m_circles, key, str("/people/") + key);
    bump();
}

void PeopleBackend::dropFollower(const QString& id)
{
    if (!available())
        return;
    const QString plain = PortalSocial::plainUuid(id);
    service()->call(this, "DELETE", str("/followers/") + plain, {}, [this](const Reply& reply) {
        if (!reply.ok)
            sayProblem(tr("Could not remove them from your followers"), reply);
        loadFollows(false);
    });
}

void PeopleBackend::loadFollows(bool seen)
{
    if (!available() || m_followsAsking)
        return;
    m_followsAsking = true;
    if (m_follows.isEmpty()) {
        m_follows = { { str("state"), str("loading") } };
        emit followsChanged();
    }
    service()->call(this, "GET", seen ? str("/follows?seen=1") : str("/follows"), {}, [this, account = m_account](const Reply& reply) {
        if (account != m_account)
            return;
        m_followsAsking = false;
        if (reply.ok) {
            m_follows = reply.body.toVariantMap();
            const QVariantList followers = m_follows.value(str("followers")).toList();
            m_follows.insert(str("fresh"), static_cast<int>(std::count_if(followers.cbegin(), followers.cend(), [](const QVariant& one) { return one.toMap().value(QStringLiteral("isNew")).toBool(); })));
            m_follows.insert(str("state"), str("ready"));
        } else {
            m_follows.insert(str("state"), reply.status == 0 ? str("offline") : str("failed"));
        }
        emit followsChanged();
    });
}

// ---------------------------------------------------------------------------
// Comparing

QVariantList PeopleBackend::compares() const
{
    QVariantList out;
    if (!available())
        return out;
    for (const PortalAccount::Comparing& one : service()->people().comparing())
        out.append(QVariantMap{ { str("id"), one.id }, { str("name"), one.name }, { str("state"), one.state } });
    return out;
}

QString PeopleBackend::comparing(const QString& id) const
{
    if (!available())
        return {};
    const QString plain = PortalSocial::plainUuid(id);
    for (const PortalAccount::Comparing& one : service()->people().comparing()) {
        if (one.id == plain)
            return one.state;
    }
    return {};
}

QVariantMap PeopleBackend::comparison(const QString& id)
{
    const QString plain = PortalSocial::plainUuid(id);
    if (comparing(plain) != QLatin1String("on"))
        return { { str("state"), str("off") } };
    const auto known = m_comparisons.constFind(plain);
    if (known == m_comparisons.cend() || (!known->asking && now() - known->asked > kFreshMs))
        ask(m_comparisons, plain, str("/compares/") + plain);
    QVariantMap out = show(m_comparisons.value(plain), {});
    // Your side is on this PC, and newer than the service's copy: the sum has to be that of the two profiles beside it.
    // Only what you let friends see, as there, and what the service said before you chose otherwise is gone with the choice.
    QVariantMap me = out.value(str("me")).toMap();
    if (!me.isEmpty() && m_mine.value(str("state")).toString() == QLatin1String("ready")) {
        const Lifetime::LifeKeeper* keeper = Lifetime::LifeKeeper::get();
        const bool kept = keeper->sharing(myId());
        const QVariantMap who = m_mine.value(str("who")).toMap();
        const auto seen = [&who, kept](const char* part) { return kept && who.value(QLatin1String(part)).toString() != QLatin1String("nobody"); };
        const QVariantMap card = keeper->ownCard().toVariantMap();
        for (const char* part : { "hours", "stats", "firsts", "packs" }) {
            // The firsts are part of the statistics, as on the profile.
            if (!seen(qstrcmp(part, "firsts") == 0 ? "stats" : part))
                me.remove(QLatin1String(part));
            else if (card.contains(QLatin1String(part)))
                me.insert(QLatin1String(part), card.value(QLatin1String(part)));
        }
        QVariantList packs = me.value(str("packs")).toList();
        for (QVariant& one : packs) {
            QVariantMap pack = one.toMap();
            if (!seen("hours")) {
                for (const char* hours : { "seconds", "counted", "built" })
                    pack.remove(QLatin1String(hours));
            }
            if (!seen("stats"))
                pack.remove(str("stats"));
            one = pack;
        }
        if (!packs.isEmpty())
            me.insert(str("packs"), packs);
        out.insert(str("me"), me);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Your own

void PeopleBackend::takeMine(const QVariantMap& body)
{
    m_mineKept = body;
    m_mineKept.insert(str("state"), str("ready"));
    nameCapes();
    showMine();
    m_views.clear();
    emit mineChanged();
    bump();
    tellMinecraft();
}

void PeopleBackend::setCheckingCreator(bool on)
{
    if (m_checkingCreator == on)
        return;
    m_checkingCreator = on;
    emit checkingCreatorChanged();
}

void PeopleBackend::checkCreator()
{
    if (!available() || m_checkingCreator)
        return;
    setCheckingCreator(true);
    service()->call(this, "POST", str("/people/me/creator"), {}, [this, account = m_account](const Reply& reply) {
        if (account != m_account)
            return;
        setCheckingCreator(false);
        if (reply.ok)
            takeMine(reply.body.toVariantMap());
        emit creatorChecked(reply.ok ? QString() : reply.error.isEmpty() ? str("no_answer") : reply.error, reply.status == 0 ? tr("Portal could not be reached.") : reply.message);
    });
}

void PeopleBackend::connectSite(const QString& site)
{
    if (!available() || !m_connecting.isEmpty())
        return;
    m_connecting = site;
    emit connectingChanged();
    service()->call(this, "POST", str("/connect/") + QString::fromLatin1(QUrl::toPercentEncoding(site)), {}, [this, site](const Reply& reply) {
        m_connecting.clear();
        emit connectingChanged();
        const QUrl url(reply.body.value(str("url")).toString(), QUrl::StrictMode);
        const bool good = reply.ok && url.isValid() && url.scheme() == QLatin1String("https");
        if (good)
            m_app->openExternal(url.toString(QUrl::FullyEncoded));
        emit connectAnswered(site, good                ? QString()
                                   : reply.status == 0 ? tr("Portal could not be reached.")
                                   : reply.message.isEmpty() ? tr("That did not work. Try again in a moment.")
                                                             : reply.message);
    });
}

void PeopleBackend::disconnectSite(const QString& site)
{
    if (!available())
        return;
    service()->call(this, "DELETE", str("/connect/") + QString::fromLatin1(QUrl::toPercentEncoding(site)), {}, [this, account = m_account](const Reply& reply) {
        if (account != m_account)
            return;
        if (!reply.ok)
            sayProblem(tr("The account is still connected"), reply);
        loadMine();
    });
}

// When this player's Minecraft profile was made. Mojang tells that to its owner alone, so it is asked with their own
// sign-in, once, and only after they said that their page may be seen. Who sees it is a part of the page like any other.
void PeopleBackend::tellMinecraft()
{
    if (m_minecraftAsked || !available() || Lifetime::LifeKeeper::get()->tellDue())
        return;
    if (!m_mineKept.contains(str("minecraft")) || m_mineKept.value(str("minecraft")).toDouble() > 0)
        return;
    AccountList* accounts = APPLICATION->accounts();
    const int row = accounts->findAccountByProfileId(m_account);
    if (row < 0 || !APPLICATION->network())
        return;
    const MinecraftAccountPtr player = accounts->at(row);
    if (player->accountState() != AccountState::Online || player->accessToken().isEmpty())
        return;
    m_minecraftAsked = true;
    QNetworkRequest request(QUrl(str("https://api.minecraftservices.com/minecraft/profile/namechange")));
    request.setRawHeader("Authorization", "Bearer " + player->accessToken().toUtf8());
    request.setTransferTimeout(15000);
    // The sign-in goes to Mojang and nowhere else.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    QNetworkReply* reply = APPLICATION->network()->get(request);
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    connect(reply, &QNetworkReply::finished, this, [this, reply, account = m_account] {
        if (account != m_account || !available() || reply->error() != QNetworkReply::NoError)
            return;
        const QString said = QJsonDocument::fromJson(reply->read(16 * 1024)).object().value(str("createdAt")).toString();
        const QDateTime made = QDateTime::fromString(said, Qt::ISODate);
        if (made.isValid())
            change({ { str("minecraft"), static_cast<double>(made.toMSecsSinceEpoch()) } });
    });
}

// What a cape is called is only known to those who own it: their account says. Shown on your own page at once, and told
// to the service, which calls it that for everybody once three owners' accounts agree.
void PeopleBackend::nameCapes()
{
    AccountList* accounts = APPLICATION->accounts();
    const int row = accounts->findAccountByProfileId(m_account);
    if (row < 0)
        return;
    QHash<QString, QString> called;
    for (const ::Cape& cape : std::as_const(accounts->at(row)->accountData()->minecraftProfile.capes))
        called.insert(cape.url.section(QLatin1Char('/'), -1), cape.alias);
    QVariantMap profile = m_mineKept.value(str("profile")).toMap();
    QVariantList capes = profile.value(str("capes")).toList();
    QJsonObject told;
    for (QVariant& one : capes) {
        QVariantMap cape = one.toMap();
        const QString hash = cape.value(str("hash")).toString();
        const QString name = called.value(hash);
        if (name.isEmpty() || !cape.value(str("name")).toString().isEmpty())
            continue;
        cape.insert(str("name"), name);
        one = cape;
        // Once in each run is plenty: the service counts each owner once.
        if (!m_capesTold.contains(hash)) {
            m_capesTold.insert(hash);
            told.insert(hash, name);
        }
    }
    profile.insert(str("capes"), capes);
    m_mineKept.insert(str("profile"), profile);
    if (!told.isEmpty())
        service()->call(this, "PATCH", str("/people/me"), { { str("capeNames"), told } }, [](const Reply&) {});
}

void PeopleBackend::loadMine()
{
    if (!available())
        return;
    if (m_mine.isEmpty()) {
        m_mine = { { str("state"), str("loading") } };
        emit mineChanged();
    }
    // Asked who may see it while another PC may have the answer already.
    if (Lifetime::LifeKeeper::get()->tellDue())
        service()->refreshMe();
    service()->call(this, "GET", str("/people/me"), {}, [this, account = m_account, choice = m_choice](const Reply& reply) {
        if (account != m_account)
            return;
        // Asked before a choice was made since, whose own answer is newer.
        if (reply.ok && choice != m_choice)
            return;
        if (reply.ok) {
            takeMine(reply.body.toVariantMap());
            return;
        }
        m_mine.insert(str("state"), reply.status == 0 ? str("offline") : str("failed"));
        m_mine.insert(str("message"), reply.message);
        emit mineChanged();
    });
}

// What the account has, with the choices that are still on their way: one that is refused is off the screen at once, also
// while another is being saved.
void PeopleBackend::showMine()
{
    m_mine = m_mineKept;
    for (const auto& [id, change] : std::as_const(m_saving)) {
        for (const char* key : { "who", "pins" }) {
            if (!change.contains(str(key)))
                continue;
            QVariantMap value = m_mine.value(str(key)).toMap();
            value.insert(change.value(str(key)).toMap());
            m_mine.insert(str(key), value);
        }
        QVariantMap profile = m_mine.value(str("profile")).toMap();
        // What is taken away is not sent back empty: it is not there at all.
        for (const char* key : { "words", "as", "pronouns", "place", "links" }) {
            if (!change.contains(str(key)))
                continue;
            QVariant value = change.value(str(key));
            // Links are sent as the sites in their order; who the player is there is known from what is connected.
            if (qstrcmp(key, "links") == 0) {
                QVariantList links;
                const QVariantList connected = m_mineKept.value(str("connections")).toList();
                for (const QVariant& site : value.toList()) {
                    for (const QVariant& one : connected) {
                        if (one.toMap().value(str("site")) == site)
                            links.append(one);
                    }
                }
                value = links;
            }
            const bool list = value.canConvert<QVariantList>() && value.typeId() != QMetaType::QString;
            if (list ? value.toList().isEmpty() : value.toString().isEmpty())
                profile.remove(str(key));
            else
                profile.insert(str(key), value);
        }
        m_mine.insert(str("profile"), profile);
    }
    if (!m_saving.isEmpty())
        m_mine.insert(str("saving"), true);
}

void PeopleBackend::change(const QVariantMap& change)
{
    if (!available())
        return;
    if (m_mineKept.isEmpty())
        m_mineKept = m_mine;
    m_saving.append({ ++m_choice, change });
    showMine();
    emit mineChanged();
    sendChoice();
}

// One at a time and in the order they were made: two on the way together could each be written over what the other found.
void PeopleBackend::sendChoice()
{
    if (m_sending > 0 || m_saving.isEmpty())
        return;
    const auto [id, change] = m_saving.first();
    m_sending = id;
    QVariantMap body = change;
    // Pins are kept whole, so one changed pin goes with the others.
    if (change.contains(str("pins"))) {
        QVariantMap pins = m_mineKept.value(str("pins")).toMap();
        pins.insert(change.value(str("pins")).toMap());
        body.insert(str("pins"), pins);
    }
    service()->call(this, "PATCH", str("/people/me"), QJsonObject::fromVariantMap(body), [this, sent = id, change = change](const Reply& reply) {
        // Another account since, or signed out and in again: nobody waits for this one any more.
        if (sent != m_sending)
            return;
        m_sending = 0;
        m_saving.removeFirst();
        if (reply.ok) {
            // From now on your skins are noted, beginning with the one you wear.
            const bool noted = change.value(str("who")).toMap().contains(str("skins"));
            takeMine(reply.body.toVariantMap());
            PortalAccount::PlayLedger::count(str("profile.edit"));
            if (noted)
                m_skinSoon.start(1000);
        } else {
            // Nobody knows whether it got there: until the account has been read again, what is here is only what was.
            m_mineKept.insert(str("state"), str("loading"));
            showMine();
            // Said before the old choice is back on the screen: whoever waits for a choice to be saved must not take
            // that for the answer.
            emit refused(reply.status == 0 ? tr("Portal did not answer. Checking whether your choice was saved.") : reply.message);
            emit mineChanged();
            if (m_saving.isEmpty())
                loadMine();
        }
        sendChoice();
    });
}

QVariantMap PeopleBackend::seenAs(const QString& who)
{
    if (!available())
        return { { str("state"), str("off") } };
    if (!m_views.contains(who))
        ask(m_views, who, str("/people/me?as=") + who);
    return show(m_views.value(who), str("profile"));
}

// ---------------------------------------------------------------------------
// Packs and capes

QVariantMap PeopleBackend::pack(const QString& key)
{
    const auto known = m_packs.constFind(key);
    if (known != m_packs.cend())
        return *known;
    if (!key.startsWith(QLatin1String("modrinth:")) && !key.startsWith(QLatin1String("curseforge:")))
        return { { str("state"), str("unknown") } };
    if (!m_packsWanted.contains(key)) {
        m_packsWanted.append(key);
        QMetaObject::invokeMethod(&m_packsSoon, qOverload<>(&QTimer::start), Qt::QueuedConnection);
    }
    return { { str("state"), str("loading") } };
}

namespace {
// The picture a pack's makers put on its page, before the others.
QJsonObject featuredFirst(QJsonObject project)
{
    QJsonArray gallery = project.value(str("gallery")).toArray();
    for (qsizetype i = 0; i < gallery.size(); i++) {
        QJsonObject one = gallery.at(i).toObject();
        if (one.value(str("featured")).toBool()) {
            one.insert(str("ordering"), -1e9);
            gallery[i] = one;
        }
    }
    project.insert(str("gallery"), gallery);
    return project;
}
}  // namespace

void PeopleBackend::lookUpPacks()
{
    QStringList modrinth;
    QJsonArray curseforge;
    const QStringList wanted = std::exchange(m_packsWanted, {});
    for (const QString& key : wanted) {
        const QString id = key.section(QLatin1Char(':'), 1);
        m_packs.insert(key, QVariantMap{ { str("state"), str("loading") } });
        if (key.startsWith(QLatin1String("modrinth:")))
            modrinth.append(id);
        else
            curseforge.append(id.toLongLong());
    }
    const auto take = [this](const QStringList& asked, const QHash<QString, QVariantMap>& found, const Discovery::Reply& reply) {
        for (const QString& key : asked) {
            if (found.contains(key))
                m_packs.insert(key, found.value(key));
            else if (reply.ok)
                m_packs.insert(key, QVariantMap{ { str("state"), str("unknown") } });
            else
                // Not reached: asked again the next time somebody looks.
                m_packs.remove(key);
        }
        if (reply.ok)
            bump();
    };
    // `shots`: its gallery, the best first. The small copy that lists use is not enough for a picture as wide as a page.
    const auto entry = [](const QVariantMap& hit, const QVariantList& shots) {
        const QVariant picture = shots.isEmpty() ? hit.value(str("cover")) : shots.first().toMap().value(str("url"));
        return QVariantMap{ { str("state"), str("ready") }, { str("title"), hit.value(str("title")) }, { str("icon"), hit.value(str("icon")) }, { str("picture"), picture } };
    };
    if (!modrinth.isEmpty()) {
        const QString ids = QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(modrinth)).toJson(QJsonDocument::Compact));
        QUrl url(Discovery::modrinthBase() + str("/projects?ids=") + QString::fromLatin1(QUrl::toPercentEncoding(ids)), QUrl::StrictMode);
        QStringList keys;
        for (const QString& id : modrinth)
            keys.append(str("modrinth:") + id);
        Discovery::fetch(this, url, [take, entry, keys](const Discovery::Reply& reply) {
            QHash<QString, QVariantMap> found;
            for (const QJsonValue& value : QJsonDocument::fromJson(reply.body).array()) {
                const QJsonObject project = value.toObject();
                found.insert(str("modrinth:") + project.value(str("id")).toString(), entry(Discovery::modrinthProject(project, str("modpack")), Discovery::modrinthGallery(featuredFirst(project))));
            }
            take(keys, found, reply);
        });
    }
    if (!curseforge.isEmpty()) {
        QStringList keys;
        for (const QJsonValue& id : std::as_const(curseforge))
            keys.append(str("curseforge:") + QString::number(id.toInteger()));
        const QByteArray body = QJsonDocument(QJsonObject{ { str("modIds"), curseforge } }).toJson(QJsonDocument::Compact);
        Discovery::fetchPost(this, QUrl(Discovery::curseforgeBase() + str("/mods")), body, [take, entry, keys](const Discovery::Reply& reply) {
            QHash<QString, QVariantMap> found;
            for (const QJsonValue& value : QJsonDocument::fromJson(reply.body).object().value(str("data")).toArray()) {
                const QJsonObject project = value.toObject();
                found.insert(str("curseforge:") + QString::number(project.value(str("id")).toInteger()), entry(Discovery::curseforgeProject(project, str("modpack")), Discovery::curseforgeGallery(project)));
            }
            take(keys, found, reply);
        });
    }
}

QUrl PeopleBackend::cape(const QString& hash)
{
    texture(hash, true, m_capes, m_capesAsked);
    return m_capes.value(hash);
}

QUrl PeopleBackend::skin(const QString& hash)
{
    texture(hash, false, m_skins, m_skinsAsked);
    return m_skins.value(hash);
}

// A picture by the name Mojang's texture host gave it. One that is on this PC already is not fetched again.
void PeopleBackend::texture(const QString& hash, bool cape, QHash<QString, QUrl>& into, QSet<QString>& asked)
{
    if (hash.isEmpty() || asked.contains(hash))
        return;
    asked.insert(hash);
    auto* const table = &into;
    auto* const once = &asked;
    // A turn later: this is reached from a binding.
    QMetaObject::invokeMethod(
        this,
        [this, hash, cape, table, once] {
            const auto done = [this, hash, table, once](const QString& file) {
                if (file.isEmpty()) {
                    // The picture host did not answer: a few times more, for whoever is still looking.
                    if (++m_textureTries[hash] > 4)
                        return;
                    QTimer::singleShot(30 * 1000, this, [this, hash, once] {
                        once->remove(hash);
                        bump();
                    });
                    return;
                }
                table->insert(hash, QUrl::fromLocalFile(file));
                bump();
            };
            if (cape)
                PlayerWatch::instance()->wantCape(hash, this, done);
            else
                PlayerWatch::instance()->wantSkin(hash, this, done);
        },
        Qt::QueuedConnection);
}

// ---------------------------------------------------------------------------
// Skins on your profile

void PeopleBackend::changeSkins(const QJsonObject& body, const QString& problem, std::function<void()> then)
{
    if (!available())
        return;
    service()->call(this, "POST", str("/people/me/skins"), body, [this, problem, then, account = m_account](const Reply& reply) {
        if (account != m_account)
            return;
        if (!reply.ok) {
            if (!problem.isEmpty())
                sayProblem(problem, reply);
            return;
        }
        if (m_mineKept.contains(str("profile"))) {
            QVariantMap profile = m_mineKept.value(str("profile")).toMap();
            profile.insert(str("skins"), reply.body.value(str("skins")).toArray().toVariantList());
            m_mineKept.insert(str("profile"), profile);
            showMine();
            emit mineChanged();
        }
        m_views.clear();
        bump();
        if (then)
            then();
    });
}

void PeopleBackend::addSkins(const QVariantList& skins)
{
    // The service looks each of them up at Mojang, and takes so many at once.
    constexpr qsizetype kAtOnce = 20;
    if (skins.isEmpty())
        return;
    QJsonArray add;
    for (const QVariant& one : skins.first(std::min(kAtOnce, skins.size()))) {
        const QVariantMap skin = one.toMap();
        add.append(QJsonObject{ { str("hash"), skin.value(str("hash")).toString() }, { str("slim"), skin.value(str("slim")).toBool() } });
    }
    changeSkins({ { str("add"), add } }, tr("Those skins were not added"), [this, rest = skins.mid(std::min(kAtOnce, skins.size())), count = add.size()] {
        emit skinsAdded(static_cast<int>(count));
        addSkins(rest);
    });
}

void PeopleBackend::removeSkin(const QString& hash)
{
    changeSkins({ { str("remove"), hash } }, tr("That skin is still on your profile"), {});
}

void PeopleBackend::skinChanged()
{
    m_skinSoon.start(75 * 1000);
}

void PeopleBackend::reportSkin(const QString& id, const QString& hash, const QString& why)
{
    if (!available())
        return;
    service()->call(this, "POST", QStringLiteral("/people/%1/skins/%2/report").arg(PortalSocial::plainUuid(id), hash), { { str("why"), why } }, [this](const Reply& reply) {
        if (reply.ok)
            say(str("success"), tr("Report sent"), tr("Portal staff will check it. The player isn't told who reported them."));
        else
            sayProblem(tr("The report could not be sent"), reply);
    });
}

// ---------------------------------------------------------------------------
// Comments on profiles

QVariantMap PeopleBackend::guests(const QString& id)
{
    const QString plain = PortalSocial::plainUuid(id);
    if (plain.isEmpty() || !available())
        return { { str("state"), str("off") } };
    const auto known = m_guests.constFind(plain);
    if (known == m_guests.cend() || (!known->asking && now() - known->asked > kFreshMs))
        ask(m_guests, plain, QStringLiteral("/people/%1/guests").arg(plain));
    const Answer answer = m_guests.value(plain);
    QVariantMap out = answer.body;
    out.insert(str("state"), answer.state);
    return out;
}

void PeopleBackend::takeGuests(const QString& id, const QVariantMap& body)
{
    Answer& answer = m_guests[id];
    answer.state = str("ready");
    answer.at = answer.asked = now();
    answer.asking = false;
    answer.body = body;
    bump();
}

void PeopleBackend::writeGuest(const QString& id, const QString& words, int to)
{
    const QString plain = PortalSocial::plainUuid(id);
    if (!available())
        return;
    QJsonObject said{ { str("words"), words } };
    if (to > 0)
        said.insert(str("to"), to);
    service()->call(this, "POST", QStringLiteral("/people/%1/guests").arg(plain), said, [this, plain, account = m_account](const Reply& reply) {
        if (account != m_account)
            return;
        if (!reply.ok) {
            emit guestRefused(plain, reply.status == 0 ? tr("Portal could not be reached. Your comment was not posted.") : reply.message);
            return;
        }
        takeGuests(plain, reply.body.toVariantMap());
        PortalAccount::PlayLedger::count(str("comment.write"));
        emit guestWritten(plain);
    });
}

void PeopleBackend::removeGuest(const QString& id, int line)
{
    const QString plain = PortalSocial::plainUuid(id);
    if (!available())
        return;
    service()->call(this, "DELETE", QStringLiteral("/people/%1/guests/%2").arg(plain).arg(line), {}, [this, plain, account = m_account](const Reply& reply) {
        if (account != m_account)
            return;
        if (reply.ok)
            takeGuests(plain, reply.body.toVariantMap());
        else
            sayProblem(tr("The comment was not deleted"), reply);
    });
}

void PeopleBackend::reportGuest(const QString& id, int line, const QString& why)
{
    const QString plain = PortalSocial::plainUuid(id);
    if (!available())
        return;
    service()->call(this, "POST", QStringLiteral("/people/%1/guests/%2/report").arg(plain).arg(line), { { str("why"), why } }, [this, plain](const Reply& reply) {
        if (!reply.ok) {
            sayProblem(tr("The report could not be sent"), reply);
            return;
        }
        const bool own = plain == m_account;
        say(str("success"), tr("Report sent"), own ? tr("The comment is hidden from your profile, and Portal staff will check it. The person who wrote it isn't told.") : tr("Portal staff will check it. The person who wrote it isn't told."));
        ask(m_guests, plain, QStringLiteral("/people/%1/guests").arg(plain));
    });
}

void PeopleBackend::readGuests()
{
    if (!available() || m_mineKept.value(str("newLines")).toInt() == 0)
        return;
    m_mineKept.insert(str("newLines"), 0);
    showMine();
    emit mineChanged();
    service()->call(this, "GET", QStringLiteral("/people/%1/guests?seen=1").arg(m_account), {}, [this, account = m_account](const Reply& reply) {
        if (account == m_account && reply.ok)
            takeGuests(account, reply.body.toVariantMap());
    });
}

void PeopleBackend::readAnswers(const QString& id)
{
    const QString plain = PortalSocial::plainUuid(id);
    QVariantList left = m_mineKept.value(str("newAnswers")).toList();
    const auto here = [&plain](const QVariant& one) { return one.toMap().value(str("page")).toMap().value(str("id")).toString() == plain; };
    if (!available() || left.removeIf(here) == 0)
        return;
    m_mineKept.insert(str("newAnswers"), left);
    showMine();
    emit mineChanged();
    service()->call(this, "GET", QStringLiteral("/people/%1/guests?seen=1").arg(plain), {}, [this, plain, account = m_account](const Reply& reply) {
        if (account == m_account && reply.ok)
            takeGuests(plain, reply.body.toVariantMap());
    });
}

// ---------------------------------------------------------------------------
// What friends did lately

void PeopleBackend::loadLately(bool again)
{
    if (!available() || m_latelyAsking || (!again && now() - m_latelyAt < kFreshMs))
        return;
    m_latelyAsking = true;
    if (m_lately.isEmpty()) {
        m_lately = { { str("state"), str("loading") } };
        emit latelyChanged();
    }
    service()->call(this, "GET", str("/lately"), {}, [this, account = m_account](const Reply& reply) {
        if (account != m_account)
            return;
        m_latelyAsking = false;
        if (reply.ok) {
            m_latelyAt = now();
            m_lately = reply.body.toVariantMap();
            m_lately.insert(str("state"), str("ready"));
        } else {
            m_lately.insert(str("state"), reply.status == 0 ? str("offline") : str("failed"));
        }
        emit latelyChanged();
    });
}

namespace {
// A hue as light. Every one comes out as bright to the eye as the next (by OKLab, where a green and a violet of one
// lightness look it), and with no more colour than light on a wall has: a green skin does not get a neon page.
QColor asLight(const QColor& hue)
{
    constexpr double Bright = 0.80, Least = 0.05, Most = 0.125;
    const auto linear = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    const auto shown = [](double v) { return v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055; };
    const double r = linear(hue.redF()), g = linear(hue.greenF()), b = linear(hue.blueF());
    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    const double a = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s;
    const double c = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;
    const double strength = std::hypot(a, c);
    if (strength < 1e-6)
        return hue;
    // A screen has less room for some hues: those give up strength, never brightness.
    for (double keep = std::clamp(strength, Least, Most); keep > 0.01; keep *= 0.94) {
        const double x = a / strength * keep, y = c / strength * keep;
        const double l3 = std::pow(Bright + 0.3963377774 * x + 0.2158037573 * y, 3);
        const double m3 = std::pow(Bright - 0.1055613458 * x - 0.0638541728 * y, 3);
        const double s3 = std::pow(Bright - 0.0894841775 * x - 1.2914855480 * y, 3);
        const double red = 4.0767416621 * l3 - 3.3077115913 * m3 + 0.2309699292 * s3;
        const double green = -1.2684380046 * l3 + 2.6097574011 * m3 - 0.3413193965 * s3;
        const double blue = -0.0041960863 * l3 - 0.7034186147 * m3 + 1.7076147010 * s3;
        if (std::min({ red, green, blue }) >= 0 && std::max({ red, green, blue }) <= 1)
            return QColor::fromRgbF(static_cast<float>(shown(red)), static_cast<float>(shown(green)), static_cast<float>(shown(blue)));
    }
    return hue;
}
}  // namespace

// The two colours a skin is remembered by: the hue most of its coloured pixels share, and the strongest one well away
// from it. Skin tones and greys say little about anybody, so a pixel counts by how much colour it has, and the browns
// and beiges of a face count a third.
QVariantMap PeopleBackend::light(const QUrl& skin)
{
    const QString file = skin.isLocalFile() ? skin.toLocalFile() : QString();
    if (file.isEmpty())
        return {};
    const auto known = m_lights.constFind(file);
    if (known != m_lights.cend())
        return *known;
    const QImage image = QImage(file).convertToFormat(QImage::Format_ARGB32);
    if (image.isNull() || image.width() > 1024 || image.height() > 1024)
        return {};

    constexpr int Bins = 36;
    std::array<double, Bins> weight{};
    std::array<double, Bins> saturation{};
    for (int y = 0; y < image.height(); y++) {
        const QRgb* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); x++) {
            if (qAlpha(line[x]) < 128)
                continue;
            float h = 0, s = 0, v = 0;
            QColor::fromRgb(line[x]).getHsvF(&h, &s, &v);
            if (h < 0 || s < 0.16f || v < 0.14f)
                continue;
            const bool face = h > 0.02f && h < 0.12f && s < 0.62f;
            const double counts = s * v * (face ? 0.33 : 1.0);
            const int bin = std::min(Bins - 1, static_cast<int>(h * Bins));
            weight[bin] += counts;
            saturation[bin] += counts * s;
        }
    }
    // A hue is rarely in one bin alone: its neighbours count with it.
    const auto around = [&](int bin) { return weight[(bin + Bins - 1) % Bins] * 0.6 + weight[bin] + weight[(bin + 1) % Bins] * 0.6; };
    const auto strongest = [&](int awayFrom) {
        int best = -1;
        for (int bin = 0; bin < Bins; bin++) {
            const int apart = awayFrom < 0 ? Bins : std::min(std::abs(bin - awayFrom), Bins - std::abs(bin - awayFrom));
            if (apart >= 4 && weight[bin] > 0 && (best < 0 || around(bin) > around(best)))
                best = bin;
        }
        return best;
    };
    const auto colour = [&](int bin) {
        const double s = saturation[bin] / weight[bin];
        return asLight(QColor::fromHsvF(static_cast<float>((bin + 0.5) / Bins), static_cast<float>(std::clamp(s, 0.38, 0.72)), 1.0f));
    };
    QVariantMap out;
    const int key = strongest(-1);
    if (key >= 0 && around(key) >= 12) {
        const int fill = strongest(key);
        out.insert(str("key"), colour(key));
        out.insert(str("fill"), fill >= 0 && around(fill) > around(key) * 0.18 ? colour(fill) : colour(key));
    }
    m_lights.insert(file, out);
    return out;
}

// ---- your own life, from this PC's record

QVariantMap PeopleBackend::life() const
{
#ifdef LAUNCHER_UI_DRIVER
    if (!m_lifeLab.isEmpty())
        return m_lifeLab;
#endif
    if (!m_life.isEmpty())
        return m_life;
    const Lifetime::LifeKeeper* keeper = Lifetime::LifeKeeper::get();
    const Lifetime::Life& life = keeper->life();
    const auto n = [](qint64 value) { return static_cast<double>(value); };
    QVariantMap years, months, packs;
    for (auto it = life.years.cbegin(); it != life.years.cend(); ++it)
        years.insert(QString::number(it.key()), n(it.value()));
    for (auto it = life.months.cbegin(); it != life.months.cend(); ++it)
        months.insert(QString::number(it.key()), n(it.value()));
    for (auto it = life.packs.cbegin(); it != life.packs.cend(); ++it)
        packs.insert(it.key(), n(it.value()));
    QVariantList doubts;
    const QHash<QString, QString> names = keeper->originNames();
    for (const Lifetime::Doubt& doubt : keeper->doubts())
        doubts.append(QVariantMap{ { str("instance"), doubt.instance }, { str("name"), doubt.name }, { str("of"), names.value(doubt.origin) }, { str("seconds"), n(doubt.seconds) } });
    // By instance, as far as it was measured.
    QHash<QString, std::pair<qint64, qint64>> measured;
    for (const Lifetime::Session& one : keeper->sessions()) {
        if (one.on + one.off > 0) {
            measured[one.instance].first += one.on;
            measured[one.instance].second += one.off;
        }
    }
    QVariantMap hands;
    for (auto it = measured.cbegin(); it != measured.cend(); ++it)
        hands.insert(it.key(), QVariantMap{ { str("on"), n(it->first) }, { str("off"), n(it->second) } });
    m_life = { { str("player"), keeper->player() },
               { str("hands"), hands },
               { str("total"), n(life.total) },
               { str("dated"), n(life.dated) },
               { str("undated"), n(life.undated) },
               { str("worlds"), n(life.worlds) },
               { str("since"), n(life.since) },
               { str("years"), years },
               { str("months"), months },
               { str("packs"), packs },
               { str("on"), n(life.on) },
               { str("off"), n(life.off) },
               { str("pcs"), life.pcs },
               { str("shared"), keeper->shared() },
               { str("unnamed"), n(keeper->unnamed()) },
               { str("perhaps"), n(keeper->perhaps()) },
               { str("reading"), keeper->reading() },
               { str("card"), Lifetime::cardOf(life).toVariantMap() },
               { str("doubts"), doubts },
               { str("folder"), QVariantMap{ { str("there"), keeper->ownFolderThere() }, { str("on"), keeper->ownFolder() } } },
               { str("kept"), !available() || keeper->sharing(service()->id()) },
               { str("tell"), keeper->tellDue() } };
    return m_life;
}

void PeopleBackend::claimHours()
{
    Lifetime::LifeKeeper::get()->nameUnnamed();
}

void PeopleBackend::countPerhaps()
{
    Lifetime::LifeKeeper::get()->countPerhaps();
}

void PeopleBackend::countToo(const QString& instance)
{
    Lifetime::LifeKeeper::get()->countDoubt(instance);
}

void PeopleBackend::readOwnFolder(bool on)
{
    Lifetime::LifeKeeper::get()->setOwnFolder(on);
}

void PeopleBackend::toldWhoSees()
{
    if (!available())
        return;
    service()->setPref(this, str("told"), true, [this](const Reply& reply) {
        if (!reply.ok)
            emit refused(reply.status == 0 ? tr("Portal did not answer. This setting will update when it does.") : reply.message);
    });
}

#ifdef LAUNCHER_UI_DRIVER
void PeopleBackend::lab(const QVariantMap& command)
{
    if (command.contains(str("life"))) {
        m_lifeLab = command.value(str("life")).toMap();
        emit lifeChanged();
    }
    if (command.contains(str("person"))) {
        Answer answer;
        answer.state = command.value(str("state"), str("ready")).toString();
        answer.at = answer.asked = now();
        answer.body = { { str("profile"), command.value(str("profile")) } };
        // "loading" stays: nothing is asked.
        answer.asking = answer.state == QLatin1String("loading");
        m_people.insert(PortalSocial::plainUuid(command.value(str("person")).toString()), answer);
        bump();
    }
    if (command.contains(str("mine")))
        takeMine(command.value(str("mine")).toMap());
}
#endif

}  // namespace Portal
