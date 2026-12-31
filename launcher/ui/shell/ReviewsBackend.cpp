// SPDX-License-Identifier: GPL-3.0-only
#include "ReviewsBackend.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <memory>
#include <utility>

#include "DiscoverBackend.h"
#include "InstanceItem.h"
#include "NoticesBackend.h"
#include "PeopleBackend.h"
#include "ShellLibrary.h"
#include "ShellWindow.h"
#include "StorefrontBackend.h"
#include "discover/DiscoverMatch.h"
#include "discover/ReviewWords.h"
#include "portalaccount/AccountStore.h"
#include "portalaccount/PlayLedger.h"
#include "portalaccount/Service.h"

namespace Portal {

namespace {

constexpr qint64 kMinute = 60 * 1000;
constexpr qint64 kDay = 24 * 60 * kMinute;
constexpr qint64 kPageFresh = 5 * kMinute;
constexpr qint64 kPersonFresh = 10 * kMinute;
// What friends said of a project: they rate seldom, and a new friend, or one who went, asks again at once.
constexpr qint64 kFriendlyFresh = 60 * kMinute;
constexpr qint64 kCircleFresh = 6 * 60 * kMinute;
constexpr int kPeopleKept = 100;
// Kept with the account on this PC: that there is a review to hear about, and which answers were told of.
const QString kWrote = QStringLiteral("reviews.wrote");
const QString kAsked = QStringLiteral("reviews.asked");
const QString kTold = QStringLiteral("reviews.told");
const QString kWaiting = QStringLiteral("reviews.waiting");

qint64 now()
{
    return QDateTime::currentMSecsSinceEpoch();
}

PortalAccount::Service* service()
{
    return PortalAccount::Service::get();
}

QString str(const QVariantMap& map, const char* key)
{
    return map.value(QLatin1String(key)).toString();
}

QString project(const QVariantMap& review)
{
    return str(review, "project");
}

QSet<QString> blockedNow()
{
    QSet<QString> out;
    for (const PortalAccount::Request& one : service()->people().blocked())
        out.insert(one.id);
    return out;
}

// Friends and blocked people, in an order that only changes when they do.
QStringList circleNow()
{
    QStringList friends;
    for (const PortalAccount::Person& one : service()->people().friends())
        friends.append(one.id);
    friends.sort();
    QStringList blocked;
    for (const PortalAccount::Request& one : service()->people().blocked())
        blocked.append(one.id);
    blocked.sort();
    return friends << QStringLiteral("|") << blocked;
}

}  // namespace

ReviewsBackend::ReviewsBackend(Library* library, Discover* discover, StorefrontBackend* store, QObject* parent)
    : QObject(parent), m_library(library), m_discover(discover), m_store(store)
{
    m_page.insert(QStringLiteral("state"), QStringLiteral("off"));
    m_saidSoon.setSingleShot(true);
    m_saidSoon.setInterval(1500);
    connect(&m_saidSoon, &QTimer::timeout, this, &ReviewsBackend::sendSaid);
    m_friendlySoon.setSingleShot(true);
    // Rows come one at a time while a list scrolls: what they want is gathered, and asked for in one call.
    m_friendlySoon.setInterval(1500);
    connect(&m_friendlySoon, &QTimer::timeout, this, &ReviewsBackend::askFriends);
    m_seenSoon.setSingleShot(true);
    m_seenSoon.setInterval(15000);
    connect(&m_seenSoon, &QTimer::timeout, this, &ReviewsBackend::sendSeen);
    startOver();
    connect(service(), &PortalAccount::Service::socialChanged, this, [this] {
        emit accountChanged();
        bump();
        takeUpSaid();
    });
    connect(service(), &PortalAccount::Service::stateChanged, this, [this] {
        if (service()->signedIn() != m_signedIn || service()->id() != m_account)
            startOver();
    });
    connect(m_store, &StorefrontBackend::documentChanged, this, [this] {
        if (m_offered)
            bump();
        else
            startOver();
    });
    // Whose words may be read is decided by who is a friend, blocked or followed. What was kept goes when that changes.
    connect(service(), &PortalAccount::Service::peopleChanged, this, [this](bool list) {
        if (!list)
            return;
        QStringList circle = circleNow();
        if (circle == m_circle)
            return;
        m_circle = std::move(circle);
        m_store->hide(blockedNow());
        othersMoved();
    });
    if (PeopleBackend* people = PeopleBackend::of(qobject_cast<Window*>(parent)))
        connect(people, &PeopleBackend::followed, this, &ReviewsBackend::othersMoved);

    // What friends play right now, and what the people somebody knows loved.
    m_store->addLive([this](const QString& type) {
        Discovery::Front::Shelf shelf;
        shelf.key = QStringLiteral("friends");
        shelf.form = QStringLiteral("row");
        shelf.title = tr("From people you know");
        shelf.owned = true;
        shelf.most = 12;
        shelf.each = 4;
        if (!m_signedIn)
            return QList<Discovery::Front::Shelf>{ shelf };
        loadCircle(type);

        QHash<QString, int> at;
        const auto add = [this, &shelf, &at](const QString& key, const QString& who, const QString& id, bool playing) {
            if (!m_hits.contains(key))
                return;
            if (!at.contains(key)) {
                at.insert(key, static_cast<int>(shelf.entries.size()));
                shelf.entries.append(QVariantMap{ { "hit", m_hits.value(key) }, { "people", QVariantList{} }, { "playing", playing } });
            }
            QVariantMap entry = shelf.entries.at(at.value(key)).toMap();
            // Somebody who plays it is said to play it; that they loved it is on its page.
            if (entry.value(QStringLiteral("playing")).toBool() != playing)
                return;
            QVariantList people = entry.value(QStringLiteral("people")).toList();
            people.append(QVariantMap{ { "id", id }, { "name", who } });
            entry.insert(QStringLiteral("people"), people);
            shelf.entries[at.value(key)] = entry;
        };
        if (type == QLatin1String("modpack")) {
            for (const PortalAccount::Person& one : service()->people().friends()) {
                const QStringList pack = one.game.pack.split(QLatin1Char(':'));
                if (one.state != PortalAccount::Person::State::Playing || pack.size() < 2)
                    continue;
                const bool flame = pack.at(0) == QLatin1String("flame") || pack.at(0) == QLatin1String("curseforge");
                if (flame || pack.at(0) == QLatin1String("modrinth"))
                    add(Discovery::projectKey(flame ? QStringLiteral("curseforge") : QStringLiteral("modrinth"), pack.at(1)), one.name, one.id, true);
            }
        }
        for (const QVariant& value : m_loved.value(type)) {
            const QVariantMap review = value.toMap();
            const QVariantMap by = review.value(QStringLiteral("by")).toMap();
            add(Discovery::keyFromReview(project(review)), str(by, "name"), str(by, "id"), false);
        }
        for (QVariant& value : shelf.entries) {
            QVariantMap entry = value.toMap();
            const QVariantList people = entry.value(QStringLiteral("people")).toList();
            const QString first = people.first().toMap().value(QStringLiteral("name")).toString();
            const qsizetype others = people.size() - 1;
            const bool playing = entry.value(QStringLiteral("playing")).toBool();
            entry.insert(QStringLiteral("why"), playing ? (others == 0 ? tr("%1 is playing it").arg(first) : others == 1 ? tr("%1 and 1 other are playing it").arg(first) : tr("%1 and %2 others are playing it").arg(first).arg(others))
                                                        : (others == 0 ? tr("%1 loved it").arg(first) : others == 1 ? tr("%1 and 1 other loved it").arg(first) : tr("%1 and %2 others loved it").arg(first).arg(others)));
            value = entry;
        }
        return QList<Discovery::Front::Shelf>{ shelf };
    });
}

ReviewsBackend* ReviewsBackend::of(Window* window)
{
    if (!window)
        return nullptr;
    if (auto* there = window->findChild<ReviewsBackend*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    StorefrontBackend* store = StorefrontBackend::of(window);
    Discover* discover = Discover::active();
    return store && discover ? new ReviewsBackend(window->library(), discover, store, window) : nullptr;
}

void ReviewsBackend::startFor(Window* window)
{
    if (!window || !PortalAccount::Service::available())
        return;
    // Long after the window: this is about news, and never in the way of the start.
    QTimer::singleShot(40 * 1000, window, [window] {
        if (service()->signedIn() && service()->box().note(service()->id(), kWrote).toBool())
            of(window);
    });
}

// ---- whose ----

void ReviewsBackend::startOver()
{
    m_signedIn = service()->signedIn();
    // Whoever is signed in has them at once: a profile, or a pack's list of mods, may be the first page they open.
    // Without an account, what the service works out each night says that it is there.
    m_offered = m_signedIn || !m_store->document().isEmpty();
    m_account = service()->id();
    m_round++;
    m_sending = false;
    m_mine.clear();
    m_mineKnown = false;
    m_mineAsking = false;
    m_kept.clear();
    m_people.clear();
    m_drafts.clear();
    m_said.clear();
    m_saidBefore.clear();
    m_sayingNow = false;
    m_sayingWhat = {};
    m_friendly.clear();
    m_friendlyWanted.clear();
    m_loved.clear();
    m_circleAt.clear();
    m_circle = circleNow();
    m_seenToday.clear();
    m_seenToTell.clear();
    m_store->hide(blockedNow());
    m_store->liveChanged();
    emit accountChanged();
    bump();
    if (available() && service()->box().note(m_account, kWrote).toBool())
        loadMine();
    takeUpSaid();
    if (!m_hit.isEmpty())
        open(m_hit);
}

void ReviewsBackend::othersMoved()
{
    m_friendly.clear();
    m_kept.clear();
    m_people.clear();
    m_loved.clear();
    m_circleAt.clear();
    m_store->liveChanged();
    bump();
    if (!m_hit.isEmpty() && available() && !keysOf(m_hit).isEmpty()) {
        m_round++;
        fetch(false);
    }
}

void ReviewsBackend::bump()
{
    m_revision++;
    emit changed();
}

QStringList ReviewsBackend::keysOf(const QVariantMap& hit) const
{
    QStringList out;
    for (const QString& key : { m_discover->idOf(str(hit, "id")), str(hit, "alsoId") }) {
        const QString named = Discovery::reviewKey(key);
        if (!named.isEmpty() && !out.contains(named))
            out.append(named);
    }
    return out;
}

QString ReviewsBackend::problemOf(const PortalAccount::Reply& reply) const
{
    return reply.status == 0 ? tr("Portal could not be reached. Check your connection and try again.") : !reply.message.isEmpty() ? reply.message : tr("Portal could not do that just now. Try again in a moment.");
}

void ReviewsBackend::refuse(const PortalAccount::Reply& reply)
{
    emit refused(reply.status == 0 ? QStringLiteral("offline") : reply.error, problemOf(reply));
}

// ---- what is known without asking ----

QVariantMap ReviewsBackend::rating(const QVariantMap& hit) const
{
    return Discovery::ratingOf(m_store->document().value(QStringLiteral("ratings")).toObject(), keysOf(hit));
}

QVariantMap ReviewsBackend::played(const QVariantMap& hit) const
{
    const QString key = m_discover->idOf(str(hit, "id"));
    const QStringList either{ key, str(hit, "alsoId") };
    double seconds = 0;
    int count = 0;
    double last = -1;
    QString version;
    QString game;
    const auto take = [&](const InstanceItem* item, const QString& has) {
        seconds += item->playtime();
        count++;
        // What they can speak for is the one they played last.
        if (item->lastPlayed() > last) {
            last = item->lastPlayed();
            version = has;
            game = item->versionKnown() ? item->mcVersion() : QString();
        }
    };
    if (str(hit, "type") == QLatin1String("modpack")) {
        for (const InstanceItem* item : m_library->instances()) {
            const QVariantMap pack = item->pack();
            if (pack.isEmpty())
                continue;
            const QString type = str(pack, "type");
            const QString made = type == QLatin1String("flame")      ? Discovery::projectKey(QStringLiteral("curseforge"), str(pack, "project"))
                                 : type == QLatin1String("modrinth") ? str(pack, "project")
                                                                     : QString();
            if (!made.isEmpty() && either.contains(made))
                take(item, str(pack, "version"));
        }
    } else {
        QSet<QString> counted;
        for (const QString& one : either) {
            if (one.isEmpty())
                continue;
            for (const QVariant& value : m_discover->installedIn(one)) {
                const QVariantMap in = value.toMap();
                const QString id = str(in, "instanceId");
                const InstanceItem* item = m_library->itemFor(id);
                if (!item || counted.contains(id))
                    continue;
                counted.insert(id);
                take(item, str(in, "version"));
            }
        }
    }
    const int minutes = static_cast<int>(seconds / 60);
    return { { QStringLiteral("minutes"), minutes },
             { QStringLiteral("left"), std::max(0, kLeastMinutes - minutes) },
             { QStringLiteral("version"), version },
             { QStringLiteral("game"), game },
             { QStringLiteral("instances"), count } };
}

QVariantMap ReviewsBackend::mine(const QVariantMap& hit) const
{
    for (const QString& key : keysOf(hit)) {
        if (const auto there = m_mine.constFind(key); there != m_mine.constEnd())
            return there.value();
    }
    return {};
}

void ReviewsBackend::setDraft(const QString& key, const QVariantMap& draft)
{
    if (draft.isEmpty())
        m_drafts.remove(key);
    else
        m_drafts.insert(key, draft);
}

// ---- a project's reviews ----

void ReviewsBackend::open(const QVariantMap& hit)
{
    m_hit = hit;
    m_round++;
    const QStringList keys = keysOf(hit);
    const QString key = keys.value(0);
    const int answer = str(m_page, "key") == key ? m_page.value(QStringLiteral("answer")).toInt() : 0;
    const auto kept = m_kept.constFind(key + QLatin1Char('|') + QString::number(answer));
    const auto start = [&](const QString& state) {
        m_page = { { QStringLiteral("key"), key }, { QStringLiteral("state"), state }, { QStringLiteral("answer"), answer }, { QStringLiteral("mine"), mine(hit) }, { QStringLiteral("reviews"), QVariantList() } };
    };
    if (!available()) {
        start(QStringLiteral("off"));
    } else if (keys.isEmpty()) {
        // Its page has not said yet which project this is.
        start(QStringLiteral("loading"));
    } else if (kept != m_kept.constEnd() && now() - kept->at < kPageFresh) {
        m_page = kept->page;
    } else {
        if (kept != m_kept.constEnd())
            m_page = kept->page;
        else
            start(QStringLiteral("loading"));
        fetch(false);
    }
    emit pageChanged();
}

void ReviewsBackend::close()
{
    m_hit.clear();
    m_round++;
}

void ReviewsBackend::retry()
{
    if (m_hit.isEmpty())
        return;
    m_page.insert(QStringLiteral("state"), QStringLiteral("loading"));
    emit pageChanged();
    fetch(false);
}

void ReviewsBackend::show(int answer)
{
    if (m_hit.isEmpty() || m_page.value(QStringLiteral("answer")).toInt() == answer)
        return;
    m_page.insert(QStringLiteral("answer"), answer);
    open(m_hit);
}

void ReviewsBackend::more()
{
    if (m_page.value(QStringLiteral("next")).toInt() > 0 && !m_page.value(QStringLiteral("loadingMore")).toBool())
        fetch(true);
}

void ReviewsBackend::fetch(bool more)
{
    const QStringList keys = keysOf(m_hit);
    if (keys.isEmpty() || !available())
        return;
    const int answer = m_page.value(QStringLiteral("answer")).toInt();
    QUrlQuery query;
    for (const QString& key : keys)
        query.addQueryItem(QStringLiteral("project"), key);
    if (answer > 0)
        query.addQueryItem(QStringLiteral("answer"), answer == 1 ? QStringLiteral("no") : QStringLiteral("yes"));
    if (more) {
        query.addQueryItem(QStringLiteral("from"), m_page.value(QStringLiteral("next")).toString());
        m_page.insert(QStringLiteral("loadingMore"), true);
        emit pageChanged();
    }
    const int round = m_round;
    service()->call(this, "GET", QStringLiteral("/reviews?") + query.toString(QUrl::FullyEncoded), {}, [this, round, more, answer, key = keys.first()](const PortalAccount::Reply& reply) {
        if (round != m_round)
            return;
        m_page.insert(QStringLiteral("loadingMore"), false);
        if (!reply.ok) {
            // What is already on screen stays; only an empty page says why it is empty.
            if (!more && m_page.value(QStringLiteral("reviews")).toList().isEmpty()) {
                m_page.insert(QStringLiteral("state"), reply.status == 0 ? QStringLiteral("offline") : QStringLiteral("failed"));
                m_page.insert(QStringLiteral("message"), problemOf(reply));
            } else if (more) {
                refuse(reply);
            }
            emit pageChanged();
            return;
        }
        // Somebody the reader knows comes first, and may come again where they would have stood.
        QVariantList all = more ? m_page.value(QStringLiteral("reviews")).toList() : QVariantList();
        QSet<int> there;
        for (const QVariant& one : std::as_const(all))
            there.insert(one.toMap().value(QStringLiteral("id")).toInt());
        for (const QJsonValue& one : reply.body.value(QStringLiteral("reviews")).toArray()) {
            const QVariantMap review = one.toObject().toVariantMap();
            const int id = review.value(QStringLiteral("id")).toInt();
            if (!there.contains(id)) {
                there.insert(id);
                all.append(review);
            }
        }
        const QVariantMap own = reply.body.value(QStringLiteral("mine")).toObject().toVariantMap();
        m_page.insert(QStringLiteral("state"), QStringLiteral("ready"));
        m_page.insert(QStringLiteral("reviews"), all);
        m_page.insert(QStringLiteral("next"), reply.body.value(QStringLiteral("next")).toInt());
        m_page.insert(QStringLiteral("more"), reply.body.value(QStringLiteral("next")).isDouble());
        m_page.insert(QStringLiteral("mine"), own);
        m_kept.insert(key + QLatin1Char('|') + QString::number(answer), { m_page, now() });
        if (!own.isEmpty())
            setMine(own);
        emit pageChanged();
        if (!more)
            askMaker();
    });
}

// Whether the reader makes this one, and so may answer. Only asked where somebody has written something.
void ReviewsBackend::askMaker()
{
    if (m_page.contains(QStringLiteral("makes")) || m_page.value(QStringLiteral("reviews")).toList().isEmpty())
        return;
    const QString key = str(m_page, "key");
    // Somebody may be known as its maker on one of the two sites only, and answers the reviews that stand there.
    QStringList either;
    for (const QString& one : keysOf(m_hit))
        either.append(QStringLiteral("project=") + QString::fromLatin1(QUrl::toPercentEncoding(one)));
    if (either.isEmpty())
        return;
    service()->call(this, "GET", QStringLiteral("/reviews/maker?") + either.join(QLatin1Char('&')), {}, [this, key](const PortalAccount::Reply& reply) {
        if (!reply.ok || str(m_page, "key") != key)
            return;
        m_page.insert(QStringLiteral("makes"), reply.body.value(QStringLiteral("makes")).toArray().toVariantList());
        const QString kept = key + QLatin1Char('|') + QString::number(m_page.value(QStringLiteral("answer")).toInt());
        if (m_kept.contains(kept))
            m_kept[kept].page = m_page;
        emit pageChanged();
    });
}

// One review changed: the same one on screen changes with it.
void ReviewsBackend::putInPage(const QVariantMap& review)
{
    const int id = review.value(QStringLiteral("id")).toInt();
    QVariantList all = m_page.value(QStringLiteral("reviews")).toList();
    for (QVariant& one : all) {
        if (one.toMap().value(QStringLiteral("id")).toInt() == id)
            one = review;
    }
    m_page.insert(QStringLiteral("reviews"), all);
    m_kept.clear();
    emit pageChanged();
}

// ---- writing ----

void ReviewsBackend::say(const QVariantMap& hit, int answer)
{
    const QStringList keys = keysOf(hit);
    if (keys.isEmpty() || !available())
        return;
    const QString key = keys.first();
    const QVariantMap before = mine(hit);
    const QVariantMap time = played(hit);
    // Rated before and since deleted here: what they had played then still holds.
    const int minutes = std::max(time.value(QStringLiteral("minutes")).toInt(), before.value(QStringLiteral("minutes")).toInt());
    QJsonObject body{ { "project", key }, { "kind", str(hit, "type") }, { "answer", answer }, { "minutes", minutes }, { "version", str(time, "version") }, { "game", str(time, "game") } };
    if (keys.size() > 1)
        body.insert(QStringLiteral("twin"), keys.at(1));
    if (!m_said.contains(key))
        m_saidBefore.insert(key, before);
    m_said.insert(key, body);
    keepSaid();
    QVariantMap shown = before;
    if (answer == 0 && str(before, "words").isEmpty()) {
        for (const QString& one : keys)
            m_mine.remove(one);
        bump();
    } else {
        shown.insert(QStringLiteral("project"), key);
        shown.insert(QStringLiteral("kind"), str(hit, "type"));
        if (answer > 0)
            shown.insert(QStringLiteral("answer"), answer);
        setMine(shown);
    }
    m_saidSoon.start();
}

bool ReviewsBackend::thumbs() const
{
    return available() && service()->social();
}

void ReviewsBackend::keepSaid()
{
    QJsonArray waiting = m_sayingWhat;
    for (const QJsonObject& one : std::as_const(m_said))
        waiting.append(one);
    service()->box().setNote(m_account, kWaiting, waiting.isEmpty() ? QJsonValue() : QJsonValue(waiting));
}

// Pressed the last time, just before Portal was closed.
void ReviewsBackend::takeUpSaid()
{
    if (!thumbs() || !m_said.isEmpty() || m_sayingNow)
        return;
    for (const QJsonValue& one : service()->box().note(m_account, kWaiting).toArray())
        m_said.insert(one.toObject().value(QStringLiteral("project")).toString(), one.toObject());
    if (!m_said.isEmpty())
        m_saidSoon.start();
}

void ReviewsBackend::sendSaid()
{
    // As many as the service takes at once. The rest goes with the next round.
    constexpr int kAtOnce = 50;
    if (m_said.isEmpty() || m_sayingNow || !available())
        return;
    QJsonArray answers;
    QHash<QString, QVariantMap> before;
    for (const QString& key : m_said.keys().first(std::min<qsizetype>(kAtOnce, m_said.size()))) {
        answers.append(m_said.take(key));
        before.insert(key, m_saidBefore.take(key));
    }
    m_sayingNow = true;
    m_sayingWhat = answers;
    service()->call(this, "PUT", QStringLiteral("/reviews/answers"), { { "answers", answers } }, [this, before, account = m_account](const PortalAccount::Reply& reply) {
        if (account != m_account)
            return;
        m_sayingNow = false;
        m_sayingWhat = {};
        keepSaid();
        const auto putBack = [this, &before](const QString& key) {
            // Pressed again since: that is on its way, and not to be undone by this.
            if (m_said.contains(key))
                return;
            m_mine.remove(key);
            if (const QVariantMap was = before.value(key); !was.isEmpty())
                m_mine.insert(project(was), was);
        };
        if (!reply.ok) {
            for (auto it = before.keyBegin(); it != before.keyEnd(); ++it)
                putBack(*it);
            bump();
            refuse(reply);
        } else {
            for (const QJsonValue& one : reply.body.value(QStringLiteral("reviews")).toArray()) {
                const QVariantMap review = one.toObject().toVariantMap();
                if (!m_said.contains(project(review)))
                    m_mine.insert(project(review), review);
            }
            bool own = false;
            const QJsonArray refused_ = reply.body.value(QStringLiteral("refused")).toArray();
            for (const QJsonValue& one : refused_) {
                putBack(one.toObject().value(QStringLiteral("project")).toString());
                own = own || one.toObject().value(QStringLiteral("why")).toString() == QLatin1String("own");
            }
            if (!refused_.isEmpty())
                emit refused(own ? QStringLiteral("own") : QStringLiteral("too_early"), own ? tr("You can't review your own project.") : tr("Play it for half an hour first."));
            service()->box().setNote(m_account, kWrote, true);
            renewOwn();
            m_kept.clear();
            if (const QVariantMap now_ = mine(m_hit); !m_hit.isEmpty() && before.contains(str(m_page, "key"))) {
                m_page.insert(QStringLiteral("mine"), now_);
                emit pageChanged();
            }
            bump();
        }
        if (!m_said.isEmpty())
            m_saidSoon.start();
    });
}

QVariantMap ReviewsBackend::friendsSay(const QVariantMap& hit)
{
    if (!thumbs())
        return {};
    // Only friends are asked about, so somebody with none has nothing to ask.
    if (service()->people().friends().isEmpty())
        return {};
    QVariantMap out;
    for (const QString& key : keysOf(hit)) {
        const auto known = m_friendly.constFind(key);
        if (known == m_friendly.cend() || now() - known->at > kFriendlyFresh) {
            m_friendlyWanted.insert(key);
            // Reached from a binding. A round that is planned already takes this one too: it is not put off by
            // every row that comes after it.
            QMetaObject::invokeMethod(
                this,
                [this] {
                    if (!m_friendlySoon.isActive())
                        m_friendlySoon.start();
                },
                Qt::QueuedConnection);
        }
        if (known != m_friendly.cend() && !known->said.isEmpty())
            out = known->said;
    }
    return out;
}

void ReviewsBackend::askFriends()
{
    constexpr int kAtOnce = 200;
    if (m_friendlyWanted.isEmpty() || !available())
        return;
    const QStringList some = m_friendlyWanted.values().first(std::min<qsizetype>(kAtOnce, m_friendlyWanted.size()));
    for (const QString& key : some) {
        m_friendlyWanted.remove(key);
        // Asked is as good as known for an hour: a service that does not answer is not asked by every row.
        m_friendly[key].at = now();
    }
    const QJsonObject asked{ { QStringLiteral("projects"), QJsonArray::fromStringList(some) } };
    const PortalAccount::Account::Callback answered = [this, some, account = m_account](const PortalAccount::Reply& reply) {
        if (account != m_account)
            return;
        // Not answered: asked again in ten minutes, not in an hour.
        if (!reply.ok) {
            for (const QString& key : some)
                m_friendly[key].at = now() - kFriendlyFresh + 10 * kMinute;
            return;
        }
        const QJsonObject said = reply.body.value(QStringLiteral("projects")).toObject();
        for (const QString& key : some)
            m_friendly[key].said = said.value(key).toObject().toVariantMap();
        if (!said.isEmpty())
            bump();
    };
    // On the open line the answer comes without a request of its own. Without a line, a question too long for one
    // message, or a service that does not know the question yet, it is asked the old way.
    QJsonObject message = asked;
    message.insert(QStringLiteral("t"), QStringLiteral("reviews.friends"));
    if (!service()->online() || QJsonDocument(message).toJson(QJsonDocument::Compact).size() > 7000) {
        service()->call(this, "POST", QStringLiteral("/reviews/friends"), asked, answered);
    } else {
        service()->ask(this, message, [this, asked, answered](const PortalAccount::Reply& reply) {
            if (!reply.ok && (reply.error == QLatin1String("unknown") || reply.error == QLatin1String("offline")))
                service()->call(this, "POST", QStringLiteral("/reviews/friends"), asked, answered);
            else
                answered(reply);
        });
    }
    if (!m_friendlyWanted.isEmpty())
        m_friendlySoon.start();
}

void ReviewsBackend::write(const QVariantMap& hit, const QVariantMap& review)
{
    const QStringList keys = keysOf(hit);
    if (keys.isEmpty() || m_sending)
        return;
    const QVariantMap time = played(hit);
    QJsonObject body{ { "project", keys.first() },
                      { "kind", str(hit, "type") },
                      { "answer", review.value(QStringLiteral("answer")).toInt() },
                      { "tags", QJsonArray::fromStringList(review.value(QStringLiteral("tags")).toStringList()) },
                      { "words", str(review, "words") },
                      { "audience", str(review, "audience") },
                      { "minutes", time.value(QStringLiteral("minutes")).toInt() },
                      { "version", str(time, "version") },
                      { "game", str(time, "game") } };
    if (keys.size() > 1)
        body.insert(QStringLiteral("twin"), keys.at(1));
    // Rated before and since deleted here: what they had played then still holds.
    if (const QVariantMap before = mine(hit); !before.isEmpty() && time.value(QStringLiteral("minutes")).toInt() < before.value(QStringLiteral("minutes")).toInt()) {
        body.insert(QStringLiteral("minutes"), before.value(QStringLiteral("minutes")).toInt());
        if (str(time, "version").isEmpty()) {
            body.insert(QStringLiteral("version"), str(before, "version"));
            body.insert(QStringLiteral("game"), str(before, "game"));
        }
    }
    m_sending = true;
    emit pageChanged();
    const QString account = m_account;
    const QString page = str(hit, "id");
    service()->call(this, "PUT", QStringLiteral("/reviews"), body, [this, account, keys, page](const PortalAccount::Reply& reply) {
        if (account != m_account)
            return;
        m_sending = false;
        if (!reply.ok) {
            emit pageChanged();
            refuse(reply);
            return;
        }
        const QVariantMap kept = reply.body.value(QStringLiteral("review")).toObject().toVariantMap();
        for (const QString& key : keys) {
            m_mine.remove(key);
            m_drafts.remove(Discovery::keyFromReview(key));
        }
        // Drafts go by the name the project's page has here, which is not the service's.
        m_drafts.remove(page);
        setMine(kept);
        PortalAccount::PlayLedger::count(QStringLiteral("review.write"));
        service()->box().setNote(m_account, kWrote, true);
        renewOwn();
        m_kept.clear();
        if (str(m_page, "key") == keys.first())
            m_page.insert(QStringLiteral("mine"), kept);
        emit pageChanged();
        emit written(kept);
    });
}

void ReviewsBackend::renewOwn(const QVariantMap& gone)
{
    const auto own = m_people.find(m_account);
    if (own == m_people.end())
        return;
    own->at = 0;
    if (gone.isEmpty())
        return;
    const QVariant id = gone.value(QStringLiteral("id"));
    own->reviews.removeIf([&id](const QVariant& one) { return one.toMap().value(QStringLiteral("id")) == id; });
}

void ReviewsBackend::remove(const QVariantMap& review)
{
    service()->call(this, "DELETE", QStringLiteral("/reviews/%1").arg(review.value(QStringLiteral("id")).toInt()), {}, [this, review](const PortalAccount::Reply& reply) {
        if (!reply.ok && reply.status != 404) {
            refuse(reply);
            return;
        }
        m_mine.remove(project(review));
        // What was begun as a change to it goes too, or its words would come back as a new review.
        m_drafts.remove(Discovery::keyFromReview(project(review)));
        renewOwn(review);
        m_kept.clear();
        if (m_page.value(QStringLiteral("mine")).toMap().value(QStringLiteral("id")) == review.value(QStringLiteral("id")))
            m_page.insert(QStringLiteral("mine"), QVariantMap());
        bump();
        emit pageChanged();
        emit removed(review);
    });
}

void ReviewsBackend::vote(const QVariantMap& review, int way)
{
    const int was = review.value(QStringLiteral("marked")).toBool() ? 1 : review.value(QStringLiteral("disliked")).toBool() ? -1 : 0;
    if (way == was)
        return;
    const auto count = [&review](const char* key, int more) { return std::max(0, review.value(QLatin1String(key)).toInt() + more); };
    // Shown at once, and put back when the service says no.
    QVariantMap voted = review;
    voted.insert(QStringLiteral("marked"), way > 0);
    voted.insert(QStringLiteral("disliked"), way < 0);
    voted.insert(QStringLiteral("helpful"), count("helpful", (way > 0) - (was > 0)));
    voted.insert(QStringLiteral("nays"), count("nays", (way < 0) - (was < 0)));
    putInPage(voted);
    const QString path = QStringLiteral("/reviews/%1/%2").arg(review.value(QStringLiteral("id")).toInt()).arg(way < 0 || (way == 0 && was < 0) ? QStringLiteral("disliked") : QStringLiteral("helpful"));
    service()->call(this, way == 0 ? "DELETE" : "PUT", path, {}, [this, review, voted](const PortalAccount::Reply& reply) {
        if (!reply.ok) {
            putInPage(review);
            refuse(reply);
            return;
        }
        QVariantMap said = voted;
        said.insert(QStringLiteral("helpful"), reply.body.value(QStringLiteral("helpful")).toInt());
        said.insert(QStringLiteral("nays"), reply.body.value(QStringLiteral("nays")).toInt());
        putInPage(said);
    });
}

void ReviewsBackend::saw(const QVariantMap& review)
{
    const int id = review.value(QStringLiteral("id")).toInt();
    if (id <= 0 || !available() || m_seenToday.contains(id))
        return;
    m_seenToday.insert(id);
    m_seenToTell.insert(id);
    if (!m_seenSoon.isActive())
        m_seenSoon.start();
}

void ReviewsBackend::sendSeen()
{
    // As many as the service takes at once.
    constexpr int kAtOnce = 50;
    if (m_seenToTell.isEmpty() || !available())
        return;
    QJsonArray ids;
    for (auto it = m_seenToTell.begin(); it != m_seenToTell.end() && ids.size() < kAtOnce; it = m_seenToTell.erase(it))
        ids.append(*it);
    // One that does not arrive is a number too few and nothing else.
    service()->call(this, "POST", QStringLiteral("/reviews/seen"), { { "ids", ids } }, [](const PortalAccount::Reply&) {});
    if (!m_seenToTell.isEmpty())
        m_seenSoon.start();
}

void ReviewsBackend::report(const QVariantMap& review, const QString& why, const QString& what)
{
    service()->call(this, "POST", QStringLiteral("/reviews/%1/report").arg(review.value(QStringLiteral("id")).toInt()), { { "why", why }, { "what", what } }, [this](const PortalAccount::Reply& reply) {
        if (reply.ok)
            emit reported();
        else
            refuse(reply);
    });
}

void ReviewsBackend::answer(const QVariantMap& review, const QString& words)
{
    const bool on = !words.trimmed().isEmpty();
    m_sending = true;
    emit pageChanged();
    service()->call(this, on ? "PUT" : "DELETE", QStringLiteral("/reviews/%1/reply").arg(review.value(QStringLiteral("id")).toInt()), on ? QJsonObject{ { "words", words } } : QJsonObject(),
                    [this, review, on, words](const PortalAccount::Reply& reply) {
                        m_sending = false;
                        if (!reply.ok) {
                            emit pageChanged();
                            refuse(reply);
                            return;
                        }
                        QVariantMap answered = review;
                        if (on)
                            answered.insert(QStringLiteral("reply"), QVariantMap{ { QStringLiteral("words"), words.trimmed() }, { QStringLiteral("at"), static_cast<double>(now()) } });
                        else
                            answered.remove(QStringLiteral("reply"));
                        putInPage(answered);
                        emit answerKept(answered);
                    });
}

// ---- the player's own ----

void ReviewsBackend::setMine(const QVariantMap& review)
{
    m_mine.insert(project(review), review);
    bump();
}

// All of them, once for each run and at most a few times a day: for the instance page, and for a maker's answer.
void ReviewsBackend::loadMine(bool force)
{
    if (!available() || m_mineAsking || (m_mineKnown && !force))
        return;
    m_mineAsking = true;
    const QString account = m_account;
    service()->call(this, "GET", QStringLiteral("/reviews/mine"), {}, [this, account](const PortalAccount::Reply& reply) {
        if (account != m_account)
            return;
        m_mineAsking = false;
        if (!reply.ok)
            return;
        m_mineKnown = true;
        service()->box().setNote(m_account, kAsked, static_cast<double>(now()));
        takeMine(reply.body.value(QStringLiteral("reviews")).toArray().toVariantList());
    });
}

void ReviewsBackend::takeMine(const QVariantList& reviews)
{
    m_mine.clear();
    for (const QVariant& one : reviews)
        m_mine.insert(project(one.toMap()), one.toMap());
    if (!m_mine.isEmpty())
        service()->box().setNote(m_account, kWrote, true);
    bump();
    sayAnswers();
}

// A maker answered one of them since the last time.
void ReviewsBackend::sayAnswers()
{
    const double told = service()->box().note(m_account, kTold).toDouble();
    double newest = told;
    QHash<QString, QList<QVariantMap>> fresh;  // by kind
    for (const QVariantMap& review : std::as_const(m_mine)) {
        const double at = review.value(QStringLiteral("reply")).toMap().value(QStringLiteral("at")).toDouble();
        if (at <= told || at < now() - 30 * kDay)
            continue;
        newest = std::max(newest, at);
        fresh[str(review, "kind")].append(review);
    }
    if (newest <= told)
        return;
    // Written down as told only once every look-up has answered: with a site out of reach the next look says it
    // again, and one the notices have already is not said twice.
    const auto missed = std::make_shared<bool>(false);
    const auto left = std::make_shared<int>(static_cast<int>(fresh.size()));
    const QString account = m_account;
    for (auto it = fresh.constBegin(); it != fresh.constEnd(); ++it) {
        QStringList keys;
        for (const QVariantMap& review : it.value())
            keys.append(Discovery::keyFromReview(project(review)));
        const auto tell = [this, reviews = it.value(), account, newest, missed, left](const QHash<QString, QVariantMap>& hits) {
            if (account != m_account)
                return;
            for (const QVariantMap& review : reviews) {
                const QString key = Discovery::keyFromReview(project(review));
                const QVariantMap reply = review.value(QStringLiteral("reply")).toMap();
                const QVariantMap hit = hits.value(key);
                if (hit.isEmpty())
                    continue;
                m_discover->know(hit);
                Notices::Notice n;
                n.key = QStringLiteral("review.reply.") + key;
                n.stamp = str(reply, "at");
                n.act = Notices::Act::See;
                n.weight = Notices::Weight::Soon;
                n.title = tr("The maker of %1 answered your review").arg(str(hit, "title"));
                n.detail = str(reply, "words").simplified().left(160);
                n.image = str(hit, "icon");
                n.button = tr("Read it");
                n.page = QStringLiteral("discover");
                n.args = { { "projectId", key }, { "type", str(review, "kind") }, { "projectTab", "reviews" } };
                n.at = reply.value(QStringLiteral("at")).toLongLong();
                n.until = n.at + 30 * kDay;
                NoticeCentre::tell(n);
            }
            if (--*left == 0 && !*missed)
                service()->box().setNote(account, kTold, newest);
        };
        m_store->resolve(this, keys, it.key(), tell, missed);
    }
}

// ---- what the people somebody knows say ----

void ReviewsBackend::loadCircle(const QString& type)
{
    const qint64 at = m_circleAt.value(type);
    const auto resolve = [this, type] {
        QStringList keys;
        for (const QVariant& one : m_loved.value(type))
            keys.append(Discovery::keyFromReview(project(one.toMap())));
        if (type == QLatin1String("modpack")) {
            for (const PortalAccount::Person& one : service()->people().friends()) {
                const QStringList pack = one.game.pack.split(QLatin1Char(':'));
                if (one.state == PortalAccount::Person::State::Playing && pack.size() >= 2)
                    keys.append(Discovery::projectKey(pack.at(0) == QLatin1String("modrinth") ? QStringLiteral("modrinth") : QStringLiteral("curseforge"), pack.at(1)));
            }
        }
        keys.removeDuplicates();
        keys.removeIf([this](const QString& key) { return key.isEmpty() || m_hits.contains(key); });
        if (keys.isEmpty())
            return;
        m_store->resolve(this, keys, type, [this](const QHash<QString, QVariantMap>& hits) {
            if (hits.isEmpty())
                return;
            m_hits.insert(hits);
            m_store->liveChanged();
        });
    };
    // What friends play is known without asking for reviews.
    if (!available() || (at > 0 && now() - at < kCircleFresh)) {
        resolve();
        return;
    }
    m_circleAt.insert(type, now());
    const QString account = m_account;
    service()->call(this, "GET", QStringLiteral("/reviews/circle?kind=") + type, {}, [this, type, account, resolve](const PortalAccount::Reply& reply) {
        if (account != m_account)
            return;
        if (reply.ok) {
            const QVariantList loved = reply.body.value(QStringLiteral("reviews")).toArray().toVariantList();
            if (loved != m_loved.value(type)) {
                m_loved.insert(type, loved);
                m_store->liveChanged();
            }
        } else {
            // Asked again in a quarter of an hour, not at every look.
            m_circleAt.insert(type, now() - kCircleFresh + 15 * kMinute);
        }
        resolve();
    });
}

QVariantMap ReviewsBackend::person(const QString& id)
{
    if (!available())
        return { { QStringLiteral("state"), QStringLiteral("off") }, { QStringLiteral("reviews"), QVariantList() } };
    const auto answer = [this](const Person& one) {
        QVariantList out;
        for (const QVariant& value : one.reviews) {
            QVariantMap review = value.toMap();
            // One whose project is gone from its site has nothing to open.
            const auto hit = m_hits.constFind(Discovery::keyFromReview(project(review)));
            if (hit == m_hits.constEnd())
                continue;
            review.insert(QStringLiteral("hit"), hit.value());
            out.append(review);
        }
        return QVariantMap{ { QStringLiteral("state"), one.state }, { QStringLiteral("reviews"), out } };
    };
    const auto there = m_people.constFind(id);
    if (there != m_people.constEnd() && now() - there->at < kPersonFresh)
        return answer(there.value());
    if (m_people.size() >= kPeopleKept)
        m_people.clear();
    Person& asking = m_people[id];
    asking.at = now();
    if (asking.state.isEmpty())
        asking.state = QStringLiteral("loading");
    const QVariantMap known = answer(asking);
    const QString account = m_account;
    service()->call(this, "GET", QStringLiteral("/people/%1/reviews").arg(QString::fromLatin1(QUrl::toPercentEncoding(id))), {}, [this, id, account](const PortalAccount::Reply& reply) {
        if (account != m_account)
            return;
        Person& one = m_people[id];
        if (!reply.ok) {
            one.at = now() - kPersonFresh + kMinute;
            if (one.reviews.isEmpty())
                one.state = reply.status == 0 ? QStringLiteral("offline") : QStringLiteral("failed");
            bump();
            return;
        }
        one.at = now();
        const QVariantList reviews = reply.body.value(QStringLiteral("reviews")).toArray().toVariantList();
        QHash<QString, QStringList> wanted;
        for (const QVariant& value : reviews) {
            const QString key = Discovery::keyFromReview(project(value.toMap()));
            if (!key.isEmpty() && !m_hits.contains(key))
                wanted[str(value.toMap(), "kind")].append(key);
        }
        auto left = std::make_shared<int>(static_cast<int>(wanted.size()) + 1);
        const auto settle = [this, id, reviews, left] {
            if (--(*left) > 0)
                return;
            m_people[id].reviews = reviews;
            m_people[id].state = QStringLiteral("ready");
            bump();
        };
        for (auto it = wanted.constBegin(); it != wanted.constEnd(); ++it) {
            m_store->resolve(this, it.value(), it.key(), [this, settle](const QHash<QString, QVariantMap>& hits) {
                m_hits.insert(hits);
                for (const QVariantMap& hit : hits)
                    m_discover->know(hit);
                settle();
            });
        }
        settle();
    });
    return known;
}

QVariantMap ReviewsBackend::projectOf(const QVariantMap& review)
{
    const QString key = Discovery::keyFromReview(project(review));
    const auto there = m_hits.constFind(key);
    if (key.isEmpty() || there != m_hits.constEnd())
        return key.isEmpty() ? QVariantMap() : there.value();
    // Asked once: one its site no longer has stays without a name.
    if (m_projectsAsked.contains(key))
        return {};
    m_projectsAsked.insert(key);
    m_projectsWanted[str(review, "kind")].append(key);
    if (m_projectsWanted.size() == 1 && m_projectsWanted.constBegin().value().size() == 1) {
        QTimer::singleShot(0, this, [this] {
            const QHash<QString, QStringList> wanted = std::exchange(m_projectsWanted, {});
            for (auto it = wanted.constBegin(); it != wanted.constEnd(); ++it) {
                m_store->resolve(this, it.value(), it.key(), [this](const QHash<QString, QVariantMap>& hits) {
                    if (hits.isEmpty())
                        return;
                    m_hits.insert(hits);
                    for (const QVariantMap& hit : hits)
                        m_discover->know(hit);
                    bump();
                });
            }
        });
    }
    return {};
}

}  // namespace Portal
