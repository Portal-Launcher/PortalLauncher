// SPDX-License-Identifier: GPL-3.0-only
#include "ReviewsBackend.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <memory>
#include <utility>

#include "Application.h"
#include "DiscoverBackend.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "NoticesBackend.h"
#include "PeopleBackend.h"
#include "PlayedWith.h"
#include "ShellLibrary.h"
#include "ShellWindow.h"
#include "StorefrontBackend.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverMatch.h"
#include "discover/ReviewWords.h"
#include "net/Online.h"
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
constexpr qint64 kRatingsFresh = 60 * kMinute;
// Kept with the account on this PC: that there is a review to hear about, and which answers were told of.
const QString kWrote = QStringLiteral("reviews.wrote");
const QString kAsked = QStringLiteral("reviews.asked");
const QString kTold = QStringLiteral("reviews.told");
const QString kWaiting = QStringLiteral("reviews.waiting");

qint64 now()
{
    return QDateTime::currentMSecsSinceEpoch();
}

QString ratingsFile()
{
    return FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache"), QStringLiteral("discover"), QStringLiteral("ratings.json"));
}

PortalAccount::Service* service()
{
    return PortalAccount::Service::get();
}

QString mineFile()
{
    return FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache"), QStringLiteral("discover"), QStringLiteral("mine.json"));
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
    : QObject(parent), m_library(library), m_discover(discover), m_store(store), m_played(PlayedWith::of(qobject_cast<Window*>(parent)))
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
    connect(m_played, &PlayedWith::changed, this, &ReviewsBackend::bump);
    readRatings();
    startOver();
    connect(service(), &PortalAccount::Service::socialChanged, this, [this] {
        emit accountChanged();
        bump();
        takeUpSaid();
    });
    connect(Net::Online::get(), &Net::Online::cameBack, this, [this] {
        m_ratingsAsked = 0;
        if (!m_said.isEmpty())
            m_saidSoon.start(1500);
        else
            takeUpSaid();
        bump();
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
            return QList<Discovery::Front::Shelf>{ shelf, bestRated(type) };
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
        return QList<Discovery::Front::Shelf>{ shelf, bestRated(type) };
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
    // Tried a few times: what was played and what was answered have to be read first.
    auto* tries = new QTimer(window);
    tries->setProperty("left", 6);
    connect(tries, &QTimer::timeout, window, [window, tries] {
        const int left = tries->property("left").toInt() - 1;
        tries->setProperty("left", left);
        if (left <= 0)
            tries->deleteLater();
        if (service()->signedIn() && !service()->box().note(service()->id(), QStringLiteral("reviews.played.done")).toBool()) {
            if (ReviewsBackend* there = of(window))
                there->askAboutPlayed();
        }
    });
    tries->start(90 * 1000);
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
    m_known.clear();
    m_fresh.clear();
    m_mineKnown = false;
    m_mineAsking = false;
    m_kept.clear();
    m_people.clear();
    m_drafts.clear();
    readToRate();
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
    // Also the first time on this PC: what was rated on another one is not known here yet.
    if (m_account.isEmpty())
        QFile::remove(mineFile());
    else
        readMine();
    if (available() && (service()->box().note(m_account, kWrote).toBool() || service()->box().note(m_account, kAsked).toDouble() <= 0))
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
    // The same project on the other site: as the row says, or as Discover has found it since.
    QString also = str(hit, "alsoId");
    if (also.isEmpty())
        also = m_discover->twinOf(str(hit, "id"));
    for (const QString& key : { m_discover->idOf(str(hit, "id")), also }) {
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

QStringList ReviewsBackend::filedUnder(const QVariantMap& hit) const
{
    QStringList named = keysOf(hit);
    for (QString& one : named)
        one = m_filed.value(one, one);
    return m_ratings.under(named);
}

QVariantMap ReviewsBackend::rating(const QVariantMap& hit)
{
    if (!m_ratingsAsking && now() - m_ratingsAsked > kRatingsFresh) {
        // Reached from a binding.
        m_ratingsAsking = true;
        QMetaObject::invokeMethod(this, &ReviewsBackend::askRatings, Qt::QueuedConnection);
    }
    Discovery::Tally all;
    int counted = 0;
    int lately = -1;
    const QStringList names = filedUnder(hit);
    for (const QString& name : names) {
        const auto fresh = m_fresh.constFind(name);
        const bool newer = fresh != m_fresh.constEnd() && fresh->at >= m_ratings.made();
        const Discovery::Tally one = newer ? fresh->tally : m_ratings.tally(name);
        all.yes += one.yes;
        all.all += one.all;
        lately = std::max(lately, m_ratings.lately(name));
        const auto known = m_known.constFind(name);
        if (known == m_known.constEnd() || known->value(QStringLiteral("answer")).toInt() == 0)
            continue;
        // One for nobody joins overnight, and only among others: whether it has is not known here, so it changes nothing.
        const bool in = newer ? fresh->mine : str(*known, "audience") == QLatin1String("nobody") || known->value(QStringLiteral("changed")).toDouble() < static_cast<double>(m_ratings.made());
        if (in)
            counted = known->value(QStringLiteral("answer")).toInt();
    }
    return Discovery::ratingOf(Discovery::withAnswer(all, counted, mine(hit).value(QStringLiteral("answer")).toInt()), names.size() == 1 ? lately : -1);
}

// The last list is there from the start, read beside everything else: it may be long.
void ReviewsBackend::readRatings()
{
    Discovery::offThread<QJsonObject>(
        this,
        [path = ratingsFile()] {
            QFile kept(path);
            return kept.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(kept.readAll()).object() : QJsonObject();
        },
        [this](const QJsonObject& kept) {
            const QJsonObject list = kept.value(QStringLiteral("list")).toObject();
            // Something newer may have come while this was read.
            if (m_ratings.made() > 0 || !Discovery::RatingList::fits(list))
                return;
            m_ratingsTag = kept.value(QStringLiteral("tag")).toString().toLatin1();
            takeRatings(list);
        });
}

void ReviewsBackend::askRatings()
{
    const QString base = PortalAccount::Service::address();
    m_ratingsAsking = !base.isEmpty();
    m_ratingsAsked = now();
    if (base.isEmpty())
        return;
    Discovery::fetchNewer(this, QUrl(base + QStringLiteral("/ratings")), m_ratingsTag, [this](const Discovery::Reply& reply) {
        m_ratingsAsking = false;
        if (!reply.ok) {
            m_ratingsAsked = now() - kRatingsFresh + (reply.problem == QLatin1String("offline") ? kMinute : 10 * kMinute);
            return;
        }
        if (reply.status == 304)
            return;
        Discovery::offThread<QJsonObject>(
            this,
            [body = reply.body, tag = reply.tag, path = ratingsFile()] {
                const QJsonObject list = QJsonDocument::fromJson(body).object();
                if (!Discovery::RatingList::fits(list))
                    return QJsonObject();
                QDir().mkpath(QFileInfo(path).absolutePath());
                QSaveFile file(path);
                if (file.open(QIODevice::WriteOnly)) {
                    file.write(QJsonDocument(QJsonObject{ { "tag", QString::fromLatin1(tag) }, { "list", list } }).toJson(QJsonDocument::Compact));
                    file.commit();
                }
                return list;
            },
            [this, tag = reply.tag](const QJsonObject& list) {
                if (list.isEmpty())
                    return;
                m_ratingsTag = tag;
                takeRatings(list);
            });
    });
}

void ReviewsBackend::takeRatings(const QJsonObject& list)
{
    m_ratings = Discovery::RatingList(list);
    m_fresh.removeIf([this](QHash<QString, Fresh>::iterator one) { return one->at < m_ratings.made(); });
    m_store->liveChanged();
    bump();
}

// What the service says of a project after an answer, or with its reviews: newer than the list everybody has.
void ReviewsBackend::takeTotals(const QJsonObject& body)
{
    const qint64 at = static_cast<qint64>(body.value(QStringLiteral("at")).toDouble());
    const QJsonObject totals = body.value(QStringLiteral("totals")).toObject();
    for (auto it = totals.constBegin(); it != totals.constEnd(); ++it) {
        const QJsonArray one = it.value().toArray();
        m_fresh.insert(it.key(), { { one.at(0).toInt(), one.at(1).toInt() }, one.at(2).toBool(), at });
    }
    const QJsonObject under = body.value(QStringLiteral("under")).toObject();
    for (auto it = under.constBegin(); it != under.constEnd(); ++it)
        m_filed.insert(it.key(), it.value().toString());
}

void ReviewsBackend::know(const QVariantMap& review)
{
    if (!project(review).isEmpty())
        m_known.insert(project(review), review);
}

QVariantMap ReviewsBackend::played(const QVariantMap& hit) const
{
    const QString key = m_discover->idOf(str(hit, "id"));
    const QString also = str(hit, "alsoId");
    const QStringList either{ key, also.isEmpty() ? m_discover->twinOf(key) : also };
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
    // From the day it is written down what was in each game, that is what counts: an instance's hours are not those of a
    // mod that came yesterday. The time before is taken over once, from the instances as they stood.
    const Discovery::PlayedRecord& record = m_played->record();
    if (!record.begun())
        m_played->beginSoon(m_discover);
    Discovery::PlayedRecord::One with;
    for (const QString& one : either) {
        const Discovery::PlayedRecord::One there = one.isEmpty() ? Discovery::PlayedRecord::One() : record.of(one);
        with.seconds += there.seconds;
        if (there.last > with.last) {
            with.last = there.last;
            with.version = there.version;
            with.game = there.game;
        }
    }
    seconds = record.begun() ? static_cast<double>(with.seconds) : std::max(seconds, static_cast<double>(with.seconds));
    if (with.last > 0) {
        version = with.version;
        game = with.game;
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
    for (const QString& key : keysOf(hit) + filedUnder(hit)) {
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

QString ReviewsBackend::keptAs(const QString& key) const
{
    return key + QLatin1Char('|') + QString::number(m_page.value(QStringLiteral("answer")).toInt()) + QLatin1Char('|') + str(m_page, "tag");
}

void ReviewsBackend::open(const QVariantMap& hit)
{
    m_hit = hit;
    m_round++;
    const QStringList keys = keysOf(hit);
    const QString key = keys.value(0);
    const bool again = str(m_page, "key") == key;
    if (!again)
        m_page = { { QStringLiteral("key"), key } };
    const auto kept = m_kept.constFind(keptAs(key));
    const auto start = [&](const QString& state) {
        // Narrowed to an answer or a word, what is said of the project itself stays.
        QVariantMap page{ { QStringLiteral("key"), key }, { QStringLiteral("state"), state }, { QStringLiteral("mine"), mine(hit) }, { QStringLiteral("reviews"), QVariantList() } };
        for (const char* stays : { "answer", "tag", "words", "versions", "rush", "makes" }) {
            if (const auto there = m_page.constFind(QLatin1String(stays)); there != m_page.constEnd())
                page.insert(there.key(), there.value());
        }
        m_page = page;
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

void ReviewsBackend::showTag(const QString& tag)
{
    if (m_hit.isEmpty())
        return;
    m_page.insert(QStringLiteral("tag"), tag == str(m_page, "tag") ? QString() : tag);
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
    if (!str(m_page, "tag").isEmpty())
        query.addQueryItem(QStringLiteral("tag"), str(m_page, "tag"));
    if (more) {
        query.addQueryItem(QStringLiteral("from"), m_page.value(QStringLiteral("next")).toString());
        m_page.insert(QStringLiteral("loadingMore"), true);
        emit pageChanged();
    }
    const int round = m_round;
    service()->call(this, "GET", QStringLiteral("/reviews?") + query.toString(QUrl::FullyEncoded), {}, [this, round, more, key = keys.first()](const PortalAccount::Reply& reply) {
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
        if (!more) {
            for (const char* about : { "words", "versions", "rush" })
                m_page.insert(QLatin1String(about), reply.body.value(QLatin1String(about)).toVariant());
            takeTotals(reply.body);
        }
        m_kept.insert(keptAs(key), { m_page, now() });
        know(own);
        // One that is pressed and on its way is newer than what the service has.
        const bool pressed = std::any_of(m_said.keyBegin(), m_said.keyEnd(), [this](const QString& one) { return keysOf(m_hit).contains(one); }) || m_sayingNow;
        if (!own.isEmpty() && !pressed)
            setMine(own);
        else
            bump();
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
        const QString kept = keptAs(key);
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
    sayWith(hit, answer, nullptr);
}

void ReviewsBackend::describe(const QVariantMap& hit, const QStringList& tags)
{
    if (const int answer = mine(hit).value(QStringLiteral("answer")).toInt(); answer > 0)
        sayWith(hit, answer > 1 ? 3 : 1, &tags);
}

void ReviewsBackend::sayWith(const QVariantMap& hit, int answer, const QStringList* tags)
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
    // Words pressed a moment ago go along with a thumb that is pressed after them.
    if (tags)
        body.insert(QStringLiteral("tags"), QJsonArray::fromStringList(*tags));
    else if (const QJsonValue chosen = m_said.value(key).value(QStringLiteral("tags")); answer > 0 && chosen.isArray())
        body.insert(QStringLiteral("tags"), chosen);
    if (!m_said.contains(key))
        m_saidBefore.insert(key, before);
    m_said.insert(key, body);
    keepSaid();
    m_saidSoon.setInterval(1500);
    QVariantMap shown = before;
    if (answer == 0 && str(before, "words").isEmpty()) {
        for (const QString& one : keys + filedUnder(hit))
            m_mine.remove(one);
        bump();
    } else {
        // Rated before under another name, it stays there.
        if (project(before).isEmpty())
            shown.insert(QStringLiteral("project"), key);
        shown.insert(QStringLiteral("kind"), str(hit, "type"));
        if (answer > 0)
            shown.insert(QStringLiteral("answer"), answer);
        if (tags)
            shown.insert(QStringLiteral("tags"), *tags);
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
    service()->call(this, "PUT", QStringLiteral("/reviews/answers"), { { "answers", answers } }, [this, before, sent = answers, account = m_account](const PortalAccount::Reply& reply) {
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
        if (!reply.ok && (reply.status == 0 || reply.status == 429 || reply.status >= 500)) {
            sayLater(sent, before, reply.retryAfter);
            return;
        }
        if (!reply.ok) {
            for (auto it = before.keyBegin(); it != before.keyEnd(); ++it)
                putBack(*it);
            bump();
            refuse(reply);
        } else {
            takeTotals(reply.body);
            // Each stands under the name the service has it by; the one it was pressed under goes.
            QHash<QString, QString> sentAs;
            for (auto it = before.keyBegin(); it != before.keyEnd(); ++it) {
                const QString name = m_filed.value(*it, *it);
                sentAs.insert(name, *it);
                m_known.remove(name);
                if (name != *it && !m_said.contains(*it))
                    m_mine.remove(*it);
            }
            for (const QJsonValue& one : reply.body.value(QStringLiteral("reviews")).toArray()) {
                const QVariantMap review = one.toObject().toVariantMap();
                know(review);
                if (!m_said.contains(sentAs.value(project(review), project(review))))
                    m_mine.insert(project(review), review);
            }
            bool own = false;
            const QJsonArray refused_ = reply.body.value(QStringLiteral("refused")).toArray();
            for (const QJsonValue& one : refused_) {
                const QString name = one.toObject().value(QStringLiteral("project")).toString();
                putBack(sentAs.value(name, name));
                own = own || one.toObject().value(QStringLiteral("why")).toString() == QLatin1String("own");
            }
            if (!refused_.isEmpty())
                emit refused(own ? QStringLiteral("own") : QStringLiteral("too_early"), own ? tr("You can't review your own project.") : tr("Play it for half an hour first."));
            service()->box().setNote(m_account, kWrote, true);
            renewOwn();
            m_kept.clear();
            keepMine();
            if (const QVariantMap now_ = mine(m_hit); !m_hit.isEmpty() && before.contains(str(m_page, "key"))) {
                m_page.insert(QStringLiteral("mine"), now_);
                emit pageChanged();
            }
            bump();
        }
        if (!m_said.isEmpty())
            m_saidSoon.start(1500);
    });
}

void ReviewsBackend::sayLater(const QJsonArray& answers, const QHash<QString, QVariantMap>& before, int seconds)
{
    for (const QJsonValue& one : answers) {
        const QString key = one.toObject().value(QStringLiteral("project")).toString();
        // Pressed again since: that one goes, and what was there before is still the same.
        if (!m_said.contains(key))
            m_said.insert(key, one.toObject());
        m_saidBefore.insert(key, before.value(key));
    }
    keepSaid();
    m_saidSoon.start(std::clamp(seconds, 5 * 60, 6 * 60 * 60) * 1000);
}

void ReviewsBackend::keepMine() const
{
    QVariantList all;
    for (const QVariantMap& review : m_known)
        all.append(review);
    const QJsonObject kept{ { "v", 1 }, { "account", m_account }, { "reviews", QJsonArray::fromVariantList(all) } };
    QDir().mkpath(QFileInfo(mineFile()).absolutePath());
    QSaveFile file(mineFile());
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(kept).toJson(QJsonDocument::Compact));
        file.commit();
    }
}

void ReviewsBackend::readMine()
{
    QFile file(mineFile());
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject kept = QJsonDocument::fromJson(file.readAll()).object();
    if (kept.value(QStringLiteral("v")).toInt() != 1 || kept.value(QStringLiteral("account")).toString() != m_account)
        return;
    for (const QJsonValue& one : kept.value(QStringLiteral("reviews")).toArray()) {
        const QVariantMap review = one.toObject().toVariantMap();
        know(review);
        m_mine.insert(project(review), review);
    }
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
        m_drafts.remove(keys.first());
        if (project(kept) != keys.first())
            m_filed.insert(keys.first(), project(kept));
        takeTotals(reply.body);
        know(kept);
        keepMine();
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
        m_known.remove(project(review));
        keepMine();
        takeTotals(reply.body);
        m_people.remove(m_account);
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
    m_known.clear();
    for (const QVariant& one : reviews) {
        know(one.toMap());
        m_mine.insert(project(one.toMap()), one.toMap());
    }
    // Pressed and not sent yet: that is what stands here.
    for (auto it = m_said.cbegin(); it != m_said.cend(); ++it) {
        const QString name = m_filed.value(it.key(), it.key());
        const int answer = it.value().value(QStringLiteral("answer")).toInt();
        if (answer == 0) {
            m_mine.remove(name);
            continue;
        }
        QVariantMap& shown = m_mine[name];
        shown.insert(QStringLiteral("project"), name);
        shown.insert(QStringLiteral("kind"), it.value().value(QStringLiteral("kind")).toString());
        shown.insert(QStringLiteral("answer"), answer);
    }
    if (!m_mine.isEmpty())
        service()->box().setNote(m_account, kWrote, true);
    keepMine();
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

// The service has a list only where there are enough ratings to speak of a best. Its order weighs how many answered.
Discovery::Front::Shelf ReviewsBackend::bestRated(const QString& type)
{
    Discovery::Front::Shelf shelf;
    shelf.key = QStringLiteral("rated");
    shelf.form = QStringLiteral("row");
    shelf.title = tr("Best rated by players");
    shelf.least = 5;
    shelf.most = 12;
    QStringList missing;
    for (const QString& name : m_ratings.best(type).mid(0, 30)) {
        const QString key = Discovery::keyFromReview(name);
        const auto hit = m_hits.constFind(key);
        if (hit == m_hits.constEnd()) {
            if (!key.isEmpty() && !m_projectsAsked.contains(key))
                missing.append(key);
            continue;
        }
        const Discovery::Tally tally = m_ratings.tally(name);
        shelf.entries.append(QVariantMap{ { "hit", hit.value() }, { "why", tr("%1% of %2 players recommend it").arg(Discovery::percentOf(tally)).arg(QLocale().toString(tally.all)) } });
    }
    if (!missing.isEmpty()) {
        m_projectsAsked.unite(QSet<QString>(missing.cbegin(), missing.cend()));
        m_store->resolve(this, missing, type, [this](const QHash<QString, QVariantMap>& hits) {
            if (hits.isEmpty())
                return;
            m_hits.insert(hits);
            m_store->liveChanged();
        });
    }
    return shelf;
}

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
