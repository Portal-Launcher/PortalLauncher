// SPDX-License-Identifier: GPL-3.0-only
#include "StorefrontBackend.h"

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrlQuery>

#include <algorithm>
#include <utility>

#include "Application.h"
#include "DiscoverBackend.h"
#include "DiscoverImageProvider.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "SettingsBackend.h"
#include "ShellWindow.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverMatch.h"
#include "discover/DiscoverParse.h"
#include "discover/DiscoverQuery.h"
#include "discover/FrontPicks.h"
#include "net/Online.h"
#include "portalaccount/Service.h"
#include "translations/TranslationsModel.h"

namespace Portal {

using Discovery::Front::Shelf;

namespace {

constexpr qint64 kDayMs = 24 * 60 * 60 * 1000;
// How much of an answer a page is made from.
constexpr int kAsked = 60;
constexpr int kMostMods = 200;
// A page that lacks something is tried again after this long, not at every look.
constexpr qint64 kAgain = 30 * 60 * 1000;
// The picks are asked for again after this long, for as long as Discover is opened.
constexpr qint64 kPicksAgain = 2 * 60 * 60 * 1000;
// What the service worked out is about this week for as long as this.
constexpr int kDocumentDays = 6;
const QString kPicture = QStringLiteral("image://discover/");
const QString kFitsSort = QStringLiteral("follows");

QString cacheFile(const QString& name)
{
    return FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache"), QStringLiteral("discover"), name);
}

QString today()
{
    return QDate::currentDate().toString(Qt::ISODate);
}

// Its words are in one language, and its numbers are written the way of another setting.
QString wordsOf()
{
    const TranslationsModel* words = APPLICATION->translations();
    return (words ? words->selectedLanguage() : QString()) + QLatin1Char('/') + QLocale().name();
}

QString facets(const QList<QStringList>& all)
{
    QJsonArray out;
    for (const QStringList& any : all)
        out.append(QJsonArray::fromStringList(any));
    return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
}

QUrl modrinthSearch(const QList<QStringList>& all, const QString& index, int limit, const QString& version = QStringLiteral("v2"))
{
    QString base = Discovery::modrinthBase();
    if (version != QLatin1String("v2") && base.endsWith(QLatin1String("/v2")))
        base = base.chopped(2) + version;
    QUrl url(base + QStringLiteral("/search"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("facets"), QString::fromLatin1(QUrl::toPercentEncoding(facets(all))));
    query.addQueryItem(QStringLiteral("index"), index);
    query.addQueryItem(QStringLiteral("limit"), QString::number(limit));
    url.setQuery(query);
    return url;
}

QStringList anyProject(const QStringList& keys)
{
    QStringList out;
    for (const QString& key : keys)
        out.append(QStringLiteral("project_id:") + key);
    return out;
}

QList<QVariantMap> modrinthRows(const QByteArray& body, const QString& type)
{
    QList<QVariantMap> out;
    for (const QJsonValue& value : QJsonDocument::fromJson(body).object().value(QStringLiteral("hits")).toArray()) {
        const QVariantMap hit = Discovery::Front::modrinthEntry(value.toObject(), type);
        if (!hit.value(QStringLiteral("id")).toString().isEmpty() && !hit.value(QStringLiteral("title")).toString().isEmpty())
            out.append(hit);
    }
    return out;
}

QList<QVariantMap> flameRows(const QByteArray& body, const QString& type)
{
    QList<QVariantMap> out;
    for (const QJsonValue& value : QJsonDocument::fromJson(body).object().value(QStringLiteral("data")).toArray()) {
        const QVariantMap hit = Discovery::Front::curseforgeEntry(value.toObject(), type);
        if (!hit.value(QStringLiteral("title")).toString().isEmpty())
            out.append(hit);
    }
    return out;
}

QVariantMap entry(const QVariantMap& hit, const QString& why)
{
    return { { QStringLiteral("hit"), hit }, { QStringLiteral("why"), why } };
}

// A collection with what is known of the projects in it.
QVariantMap collectionEntry(const Discovery::Front::Collection& one, const QHash<QString, QVariantMap>& known)
{
    QVariantList items;
    QSet<QString> of;
    for (const Discovery::Front::Pick& pick : one.items) {
        if (!known.contains(pick.key))
            continue;
        QVariantMap hit = known.value(pick.key);
        if (const QString better = Discovery::Front::pictureOf(pick.key); !better.isEmpty())
            hit.insert(QStringLiteral("cover"), better);
        items.append(entry(hit, pick.line));
        of.insert(hit.value(QStringLiteral("type")).toString());
    }
    QVariantMap made{ { "id", one.id }, { "kind", one.kind }, { "title", one.title }, { "text", one.text }, { "by", one.by }, { "byId", one.byId }, { "byStaff", one.byStaff }, { "cover", one.cover }, { "count", items.size() }, { "items", items } };
    QList<QVariantMap> hits;
    for (const QVariant& item : std::as_const(items))
        hits.append(item.toMap().value(QStringLiteral("hit")).toMap());
    const Discovery::Front::Facts facts = Discovery::Front::factsOf(one, hits);
    made.insert(QStringLiteral("game"), facts.game);
    made.insert(QStringLiteral("loader"), facts.loader);
    made.insert(QStringLiteral("single"), facts.single);
    made.insert(QStringLiteral("oneOf"), facts.oneOf);
    made.insert(QStringLiteral("newWorld"), facts.newWorld);
    made.insert(QStringLiteral("focus"), facts.focus);
    // What all of it is, or nothing when it is more than one kind of thing.
    made.insert(QStringLiteral("type"), of.size() == 1 ? *of.cbegin() : QString());
    // It goes when its maker is somebody the player has blocked.
    if (!one.byId.isEmpty())
        made.insert(QStringLiteral("people"), QVariantList{ QVariantMap{ { "id", one.byId }, { "name", one.by } } });
    return made;
}

// Whose picture stands for a collection without a cover: the first in it that has one, as StoreCovers.js chooses.
QString standInOf(const QVariantMap& collection)
{
    if (!collection.value(QStringLiteral("cover")).toString().isEmpty())
        return {};
    for (const QVariant& item : collection.value(QStringLiteral("items")).toList()) {
        const QVariantMap hit = item.toMap().value(QStringLiteral("hit")).toMap();
        if (!hit.value(QStringLiteral("cover")).toString().isEmpty())
            return hit.value(QStringLiteral("id")).toString();
    }
    return {};
}

// The project whose gallery a cover is out of, by the address it has there. Empty for one that somebody uploaded.
QString galleryOf(const QString& cover)
{
    static const QRegularExpression at(QStringLiteral("^https://cdn\\.modrinth\\.com/data/([A-Za-z0-9]+)/images/"));
    return cover.startsWith(kPicture) ? at.match(Discovery::remoteImageUrl(cover.mid(kPicture.size()))).captured(1) : QString();
}

// The cover of a collection as the small picture the site has of it, which is there long before the large one. What it
// is a picture of shows another one where it stands under that cover.
void putCover(QVariantMap* collection, QVariantList* inside, const QHash<QString, QStringList>& shots, const QHash<QString, QString>& smalls)
{
    const QString cover = collection->value(QStringLiteral("cover")).toString();
    const QString small = smalls.value(cover);
    if (small.isEmpty())
        return;
    collection->insert(QStringLiteral("coverSmall"), small);
    const QString of = galleryOf(cover);
    for (QVariant& item : *inside) {
        QVariantMap map = item.toMap();
        QVariantMap hit = map.value(QStringLiteral("hit")).toMap();
        if (hit.value(QStringLiteral("id")).toString() != of || hit.value(QStringLiteral("cover")).toString() != small)
            continue;
        for (const QString& shot : shots.value(of)) {
            if (shot == small)
                continue;
            hit.insert(QStringLiteral("cover"), shot);
            map.insert(QStringLiteral("hit"), hit);
            item = map;
            break;
        }
    }
}

// The full-size pictures put into the entries they are of, also inside of collections.
void putPictures(QVariantList* items, const QHash<QString, QString>& pictures, const QHash<QString, QStringList>& shots, const QHash<QString, QString>& smalls)
{
    for (QVariant& item : *items) {
        QVariantMap map = item.toMap();
        if (map.contains(QStringLiteral("items"))) {
            QVariantList inside = map.value(QStringLiteral("items")).toList();
            putPictures(&inside, pictures, shots, smalls);
            putCover(&map, &inside, shots, smalls);
            map.insert(QStringLiteral("items"), inside);
            item = map;
            continue;
        }
        QVariantMap hit = map.value(QStringLiteral("hit")).toMap();
        const QString picture = pictures.value(hit.value(QStringLiteral("id")).toString());
        if (picture.isEmpty())
            continue;
        hit.insert(QStringLiteral("picture"), picture);
        map.insert(QStringLiteral("hit"), hit);
        item = map;
    }
}

// The site was not there to ask, or asked to be left alone: the same question may have an answer later.
bool passing(const Discovery::Reply& reply)
{
    return !reply.ok && (reply.problem == QLatin1String("offline") || reply.problem == QLatin1String("rateLimited") || reply.problem == QLatin1String("server"));
}

QString number(double n)
{
    return QLocale().toString(static_cast<qlonglong>(n));
}

int problemRank(const QString& problem)
{
    return problem == QLatin1String("offline") ? 3 : problem == QLatin1String("rateLimited") ? 2 : problem.isEmpty() ? 0 : 1;
}

QString loaderOf(const InstanceItem* item)
{
    return item->loader().toLower().remove(QLatin1Char(' '));
}

}  // namespace

// One page being put together. Every question it waits for counts one; when none is left the
// page is settled from whatever came.
struct StorefrontBackend::Run {
    QString type;
    int waiting = 1;
    int answered = 0;
    QString problem;
    // The owner chose what stands at the top.
    bool picked = false;
    QHash<QString, QList<QVariantMap>> lists;
    // What could not be asked today: the names of `lists`, "because", "document", "picks" and "pictures".
    QSet<QString> missed;
    // "Because you play"
    QString instanceId;
    QString about;
    QList<QVariantMap> marks;
    QVariantList because;
    QString becauseReason;
    // What fits the instances most played, when their mods say nothing.
    QString fitsTitle;
    QString fitsReason;
    QString fitsOne;  // the instance, when it is one
    QString fitsLoader;
    QString fitsVersion;
    // Set when this is not a page but what goes with one project: that project, and its Modrinth ID when it has one.
    QVariantMap subject;
    QString own;
    bool kindsAsked = false;
    // The language it was begun in, as m_wording counts them.
    int wording = 0;
};

StorefrontBackend::StorefrontBackend(Library* library, Discover* discover, QObject* parent) : QObject(parent), m_library(library), m_discover(discover)
{
    m_looksLater.setSingleShot(true);
    m_looksLater.setInterval(40);
    connect(&m_looksLater, &QTimer::timeout, this, [this] {
        m_looks++;
        emit looksChanged();
    });
    m_looksAgain.setSingleShot(true);
    connect(&m_looksAgain, &QTimer::timeout, this, [this] { lookAgain(true); });
    connect(Net::Online::get(), &Net::Online::cameBack, this, [this] {
        lookAgain(true);
        if (m_type.isEmpty())
            return;
        if (m_stale.value(m_type) || !m_problem.isEmpty())
            retry();
        else if (m_pages.contains(m_type) && m_pages.value(m_type).day.isEmpty())
            build(m_type);
    });
    QFile kept(cacheFile(QStringLiteral("store-day.json")));
    if (kept.open(QIODevice::ReadOnly)) {
        const QJsonObject root = QJsonDocument::fromJson(kept.readAll()).object();
        m_document = root.value(QStringLiteral("document")).toObject();
        m_documentDay = root.value(QStringLiteral("day")).toString();
        m_picksMoved = static_cast<qint64>(root.value(QStringLiteral("moved")).toDouble());
    }
    QFile packs(cacheFile(QStringLiteral("store-mods.json")));
    if (packs.open(QIODevice::ReadOnly))
        m_packsWith = QJsonDocument::fromJson(packs.readAll()).object();
}

StorefrontBackend* StorefrontBackend::of(Window* window)
{
    if (!window || !window->library() || !window->app())
        return nullptr;
    if (auto* there = window->findChild<StorefrontBackend*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    Discover* discover = Discover::ensure(window->library(), window->app(), window);
    if (!discover)
        return nullptr;
    auto* made = new StorefrontBackend(window->library(), discover, window);
    if (window->settings())
        connect(window->settings(), &Settings::retranslated, made, &StorefrontBackend::reword);
    return made;
}

QString StorefrontBackend::state() const
{
    if (m_type.isEmpty())
        return QStringLiteral("idle");
    if (m_pages.contains(m_type))
        return QStringLiteral("ready");
    return m_runs.contains(m_type) ? QStringLiteral("loading") : m_problem.isEmpty() ? QStringLiteral("loading") : QStringLiteral("error");
}

bool StorefrontBackend::saved() const
{
    return m_stale.value(m_type) && m_pages.contains(m_type);
}

double StorefrontBackend::savedAt() const
{
    return static_cast<double>(m_pages.value(m_type).made);
}

// Whether the person already has it, in any instance.
bool StorefrontBackend::have(const QVariantMap& hit) const
{
    const QString key = hit.value(QStringLiteral("id")).toString();
    if (hit.value(QStringLiteral("type")).toString() != QLatin1String("modpack"))
        return !m_discover->installedIn(key).isEmpty();
    const bool flame = Discovery::sourceOfKey(key) == QLatin1String("curseforge");
    const QString raw = Discovery::rawIdOfKey(key);
    const QString name = Discovery::normalisedName(hit.value(QStringLiteral("title")).toString());
    for (const InstanceItem* item : m_library->instances()) {
        if (item->packProject().isEmpty())
            continue;
        if (item->packProject() == raw && (item->packType() == QLatin1String("flame")) == flame)
            return true;
        // The same pack from the other site.
        if (Discovery::normalisedName(item->pack().value(QStringLiteral("title")).toString()) == name)
            return true;
    }
    return false;
}

// ---- the page kept on disk ----

QString StorefrontBackend::fileFor(const QString& type) const
{
    return cacheFile(QStringLiteral("store-%1.json").arg(type));
}

bool StorefrontBackend::read(const QString& type, Page* out) const
{
    QFile file(fileFor(type));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    // Its words are in the language it was made in.
    const int format = root.value(QStringLiteral("format")).toInt();
    if ((format != 1 && format != 2) || root.value(QStringLiteral("language")).toString() != wordsOf())
        return false;
    out->made = static_cast<qint64>(root.value(QStringLiteral("made")).toDouble());
    // One made before the sections had another order is still worth showing, while today's is made.
    out->day = format == 2 ? root.value(QStringLiteral("day")).toString() : QString();
    out->about = root.value(QStringLiteral("about")).toString();
    out->sections = root.value(QStringLiteral("sections")).toArray().toVariantList();
    out->wholes = root.value(QStringLiteral("wholes")).toObject().toVariantMap();
    return !out->sections.isEmpty();
}

void StorefrontBackend::write(const QString& type, const Page& page) const
{
    QDir().mkpath(QFileInfo(fileFor(type)).absolutePath());
    QSaveFile file(fileFor(type));
    if (!file.open(QIODevice::WriteOnly))
        return;
    const QJsonObject root{ { "format", 2 }, { "language", wordsOf() }, { "made", static_cast<double>(page.made) }, { "day", page.day }, { "about", page.about },
                            { "sections", QJsonArray::fromVariantList(page.sections) }, { "wholes", QJsonObject::fromVariantMap(page.wholes) } };
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    file.commit();
}

void StorefrontBackend::rememberAll(const QVariantList& sections) const
{
    for (const QVariant& section : sections) {
        for (const QVariant& item : section.toMap().value(QStringLiteral("items")).toList()) {
            const QVariantMap map = item.toMap();
            if (map.contains(QStringLiteral("hit")))
                m_discover->know(map.value(QStringLiteral("hit")).toMap());
            for (const QVariant& inner : map.value(QStringLiteral("items")).toList())
                m_discover->know(inner.toMap().value(QStringLiteral("hit")).toMap());
        }
    }
}

// Puts a page up: the settled part of the day, with the sections about right now in their place.
void StorefrontBackend::show(const QString& type, const Page& page)
{
    QVariantList sections;
    for (const QVariant& value : page.sections) {
        const QVariantMap section = value.toMap();
        // An instance can be deleted after the page was made.
        const QString about = section.value(QStringLiteral("instanceId")).toString();
        if (!about.isEmpty() && !m_library->itemFor(about))
            continue;
        sections.append(section);
    }
    QList<Shelf> live;
    for (const Live& more : std::as_const(m_live))
        live.append(more(type));
    const QVariantList now = Discovery::Front::settle(live, [](const QVariantMap&) { return false; });
    // After what was picked and what goes with your own instance, before what is there for everybody.
    qsizetype at = 0;
    for (qsizetype i = 0; i < sections.size(); i++) {
        const QVariantMap section = sections.at(i).toMap();
        const QString key = section.value(QStringLiteral("key")).toString();
        if (key == QLatin1String("lead") || key == QLatin1String("kinds") || key == QLatin1String("collections") || section.value(QStringLiteral("form")).toString() == QLatin1String("because"))
            at = i + 1;
    }
    for (const QVariant& section : now)
        sections.insert(at++, section);
    sections = Discovery::Front::without(sections, m_hidden);
    rememberAll(sections);
    m_pages.insert(type, page);
    // Gone back to and still the same: what stands there is not built a second time.
    if (const auto up = m_shown.constFind(type); up != m_shown.constEnd() && up.value() == sections)
        return;
    m_shown.insert(type, sections);
    m_stamps.insert(type, ++m_lastStamp);
}

void StorefrontBackend::hide(const QSet<QString>& people)
{
    if (people != m_hidden) {
        m_hidden = people;
        // Read again: without them, or with somebody who is no longer blocked.
        m_madeBy.clear();
        m_opened.clear();
        m_collected++;
        emit collectedChanged();
    }
    bool moved = false;
    for (auto it = m_shown.begin(); it != m_shown.end(); ++it) {
        const QVariantList left = Discovery::Front::without(it.value(), people);
        if (Discovery::Front::samePage(left, it.value()))
            continue;
        it.value() = left;
        m_stamps.insert(it.key(), ++m_lastStamp);
        moved = true;
    }
    if (!moved)
        return;
    m_revision++;
    emit changed();
}

QVariantMap StorefrontBackend::page(const QString& type) const
{
    return { { QStringLiteral("type"), type }, { QStringLiteral("sections"), m_shown.value(type) } };
}

QVariantMap StorefrontBackend::whole(const QString& type, const QString& key) const
{
    const QVariantMap all = m_pages.value(type).wholes.value(key).toMap();
    for (const QVariant& item : all.value(QStringLiteral("items")).toList())
        m_discover->know(item.toMap().value(QStringLiteral("hit")).toMap());
    return all;
}

void StorefrontBackend::load(const QString& type)
{
    if (!Discovery::knownType(type))
        return;
    const bool up = m_type == type && m_shown.contains(type);
    // Opened again with nothing new to show: the page stays exactly where it was left.
    if (up && !m_next.contains(type) && !m_liveMoved) {
        if (due(type))
            build(type);
        askPicks();
        lookAgain(false);
        return;
    }
    m_type = type;
    m_liveMoved = false;
    lookAgain(false);
    if (m_next.contains(type))
        show(type, m_next.take(type));
    else if (m_pages.contains(type))
        show(type, m_pages.value(type));
    else if (Page kept; read(type, &kept))
        show(type, kept);
    if (due(type))
        build(type);
    askPicks();
    m_revision++;
    emit changed();
}

void StorefrontBackend::reword()
{
    m_wording++;
    m_runs.clear();
    m_pages.clear();
    m_next.clear();
    m_shown.clear();
    m_problem.clear();
    const QStringList beside = std::exchange(m_relatedOrder, {});
    m_related.clear();
    m_relatedMissed.clear();
    for (const QString& id : beside)
        emit relatedChanged(id);
    if (!m_type.isEmpty())
        load(m_type);
}

// Another day, other picks, or a page that something was missing from a while ago.
bool StorefrontBackend::due(const QString& type) const
{
    const Page page = m_next.contains(type) ? m_next.value(type) : m_pages.value(type);
    if (page.made > 0 && page.made < m_picksMoved)
        return true;
    if (page.day == today())
        return false;
    return !page.day.isEmpty() || QDateTime::currentMSecsSinceEpoch() - page.made >= kAgain;
}

void StorefrontBackend::showNew()
{
    if (m_next.contains(m_type))
        load(m_type);
}

void StorefrontBackend::retry()
{
    m_problem.clear();
    lookAgain(true);
    build(m_type);
    m_revision++;
    emit changed();
}

// ---- putting a page together ----

void StorefrontBackend::build(const QString& type)
{
    if (m_runs.contains(type))
        return;
    auto run = std::make_shared<Run>();
    run->type = type;
    run->wording = m_wording;
    m_runs.insert(type, run);

    const QString kind = QStringLiteral("project_type:") + type;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const Discovery::Front::Floors floors = Discovery::Front::floorsFor(type);
    ask(run, QStringLiteral("fresh"), modrinthSearch({ { kind }, { QStringLiteral("created_timestamp>%1").arg(now - Discovery::Front::kNewDays * 86400) } }, QStringLiteral("follows"), kAsked), false);
    ask(run, QStringLiteral("quiet"), modrinthSearch({ { kind }, { QStringLiteral("downloads<%1").arg(floors.quietMost) }, { QStringLiteral("downloads>1500") } }, QStringLiteral("follows"), 100), false);
    ask(run, QStringLiteral("followed"), modrinthSearch({ { kind } }, QStringLiteral("follows"), kAsked), false);
    if (const int classId = Discovery::curseforgeClassId(type); classId > 0) {
        QUrl url(Discovery::curseforgeBase() + QStringLiteral("/mods/search"));
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("gameId"), QStringLiteral("432"));
        query.addQueryItem(QStringLiteral("classId"), QString::number(classId));
        // What is popular there lately.
        query.addQueryItem(QStringLiteral("sortField"), QStringLiteral("2"));
        query.addQueryItem(QStringLiteral("sortOrder"), QStringLiteral("desc"));
        query.addQueryItem(QStringLiteral("pageSize"), QStringLiteral("50"));
        url.setQuery(query);
        ask(run, QStringLiteral("flame"), url, true);
    }
    Discovery::Filters filters;
    filters.type = type;
    filters.sort = QStringLiteral("downloads");
    ask(run, QStringLiteral("downloads"), Discovery::modrinthSearchUrl(Discovery::modrinthBase(), QString(), filters, 0, 20), false);
    askDocument(run);
    askBecause(run);
    step(run);
}

void StorefrontBackend::step(const RunPtr& run)
{
    if (--run->waiting > 0 || run->wording != m_wording)
        return;
    if (run->subject.isEmpty())
        finish(run);
    else
        finishRelated(run);
}

void StorefrontBackend::ask(const RunPtr& run, const QString& list, const QUrl& url, bool flame)
{
    run->waiting++;
    Discovery::fetch(this, url, [this, run, list, flame](const Discovery::Reply& reply) {
        if (!reply.ok) {
            if (problemRank(reply.problem) > problemRank(run->problem))
                run->problem = reply.problem;
            if (passing(reply))
                run->missed.insert(list);
            step(run);
            return;
        }
        run->answered++;
        const QString type = run->type;
        Discovery::offThread<QList<QVariantMap>>(
            this, [body = reply.body, type, flame] { return flame ? flameRows(body, type) : modrinthRows(body, type); },
            [this, run, list](const QList<QVariantMap>& rows) {
                run->lists.insert(list, rows);
                step(run);
            });
    });
}

// Once a day: what the service worked out overnight and what was picked by hand.
void StorefrontBackend::askDocument(const RunPtr& run)
{
    const QString base = PortalAccount::Service::address();
    if (base.isEmpty() || m_documentDay == today())
        return;
    run->waiting++;
    Discovery::fetch(this, QUrl(base + QStringLiteral("/discover")), [this, run](const Discovery::Reply& reply) {
        const QJsonObject document = reply.ok ? QJsonDocument::fromJson(reply.body).object() : QJsonObject();
        if (document.value(QStringLiteral("v")).toInt() == 1) {
            keepDocument(document);
        } else if (passing(reply)) {
            run->missed.insert(QStringLiteral("document"));
        }
        step(run);
    });
}

void StorefrontBackend::keepDocument(const QJsonObject& document)
{
    m_document = document;
    m_documentDay = today();
    m_documentAsked = QDateTime::currentMSecsSinceEpoch();
    QDir().mkpath(QFileInfo(cacheFile(QStringLiteral("store-day.json"))).absolutePath());
    QSaveFile file(cacheFile(QStringLiteral("store-day.json")));
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(QJsonObject{ { "day", m_documentDay }, { "document", m_document }, { "moved", static_cast<double>(m_picksMoved) } }).toJson(QJsonDocument::Compact));
        file.commit();
    }
    emit documentChanged();
}

// Picks can change in the middle of a day, such as the ones for a holiday. A page made before that is made again.
void StorefrontBackend::askPicks()
{
    const QString base = PortalAccount::Service::address();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    // Not yet asked today: the page asks for all of it when it is made.
    if (base.isEmpty() || m_documentDay != today() || now - m_documentAsked < kPicksAgain)
        return;
    m_documentAsked = now;
    Discovery::fetch(this, QUrl(base + QStringLiteral("/discover")), [this](const Discovery::Reply& reply) {
        const QJsonObject document = reply.ok ? QJsonDocument::fromJson(reply.body).object() : QJsonObject();
        if (document.value(QStringLiteral("v")).toInt() != 1)
            return;
        const auto same = [&](const QString& part) { return document.value(part) == m_document.value(part); };
        if (same(QStringLiteral("week")) && same(QStringLiteral("next")))
            return;
        m_picksMoved = QDateTime::currentMSecsSinceEpoch();
        keepDocument(document);
        if (!m_type.isEmpty() && due(m_type))
            build(m_type);
    });
}

// The instances worth talking about: played lately, the most played first.
QList<InstanceItem*> StorefrontBackend::aboutInstances() const
{
    QList<InstanceItem*> out;
    const double since = static_cast<double>(QDateTime::currentMSecsSinceEpoch() - 60 * kDayMs);
    for (InstanceItem* item : m_library->instances()) {
        if (item->versionKnown() && !loaderOf(item).isEmpty() && item->playtime() >= 60 * 60 && item->lastPlayed() > since)
            out.append(item);
    }
    std::sort(out.begin(), out.end(), [](const InstanceItem* a, const InstanceItem* b) { return a->playtime() > b->playtime(); });
    return out;
}

void StorefrontBackend::askBecause(const RunPtr& run)
{
    askFits(run);
    if (run->type != QLatin1String("modpack") && run->type != QLatin1String("mod"))
        return;
    const QList<InstanceItem*> all = aboutInstances();
    if (all.isEmpty())
        return;
    // Another of the three each day, so the page is not about the same one for a month.
    const InstanceItem* item = all.at(static_cast<int>(QDate::currentDate().toJulianDay() % std::min<qsizetype>(3, all.size())));
    run->instanceId = item->instanceId();
    run->waiting++;

    const auto ready = [this, run] {
        QStringList keys = m_discover->modsOf(run->instanceId);
        keys.sort();
        run->about = run->instanceId + QLatin1Char('|') + QString::number(qHash(keys.join(QLatin1Char(','))));
        becauseOf(run, keys);
    };
    if (m_discover->contentReady(run->instanceId)) {
        ready();
        return;
    }
    // Its files are being read. A few seconds is enough for a large pack; the page does not wait longer.
    auto* wait = new QTimer(this);
    wait->setInterval(150);
    auto tries = std::make_shared<int>(0);
    connect(wait, &QTimer::timeout, this, [this, run, wait, tries, ready] {
        const bool there = m_discover->contentReady(run->instanceId);
        if (!there && ++(*tries) < 30)
            return;
        wait->deleteLater();
        wait->stop();
        if (there) {
            ready();
        } else {
            run->missed.insert(QStringLiteral("because"));
            step(run);
        }
    });
    wait->start();
}

// The mods themselves, from their IDs: what each is decides whether it says anything.
void StorefrontBackend::becauseOf(const RunPtr& run, QStringList keys)
{
    if (keys.size() < 8) {
        step(run);
        return;
    }
    if (keys.size() > kMostMods)
        keys = keys.mid(0, kMostMods);
    auto mods = std::make_shared<QList<QVariantMap>>();
    auto left = std::make_shared<int>(0);
    for (qsizetype at = 0; at < keys.size(); at += 100) {
        (*left)++;
        Discovery::fetch(this, modrinthSearch({ anyProject(keys.mid(at, 100)) }, QStringLiteral("downloads"), 100), [this, run, mods, left](const Discovery::Reply& reply) {
            if (reply.ok)
                mods->append(modrinthRows(reply.body, QStringLiteral("mod")));
            else if (passing(reply))
                run->missed.insert(QStringLiteral("because"));
            if (--(*left) == 0)
                becauseCounts(run, *mods);
        });
    }
}

// In how many packs each of the best known of them is: the ones in the fewest say the most.
void StorefrontBackend::becauseCounts(const RunPtr& run, const QList<QVariantMap>& mods)
{
    QList<QVariantMap> known;
    for (const QVariantMap& mod : mods) {
        if (Discovery::Front::telling(mod))
            known.append(mod);
    }
    std::sort(known.begin(), known.end(), [](const QVariantMap& a, const QVariantMap& b) { return a.value(QStringLiteral("downloads")).toDouble() > b.value(QStringLiteral("downloads")).toDouble(); });
    known = known.mid(0, 14);
    run->marks = known;

    auto left = std::make_shared<int>(1);
    const auto settle = [this, run, known, left] {
        if (--(*left) > 0)
            return;
        QHash<QString, qint64> packs;
        for (const QVariantMap& mod : known) {
            const QString key = mod.value(QStringLiteral("id")).toString();
            const QJsonArray said = m_packsWith.value(key).toArray();
            if (said.size() == 2)
                packs.insert(key, static_cast<qint64>(said.at(1).toDouble()));
        }
        QSaveFile file(cacheFile(QStringLiteral("store-mods.json")));
        if (file.open(QIODevice::WriteOnly)) {
            file.write(QJsonDocument(m_packsWith).toJson(QJsonDocument::Compact));
            file.commit();
        }
        const QStringList marks = Discovery::Front::distinctive(known, packs, 4);
        if (marks.size() < 2)
            step(run);
        else if (run->type == QLatin1String("modpack"))
            becausePacks(run, marks);
        else
            becauseMods(run, marks);
    };
    const double now = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
    for (const QVariantMap& mod : known) {
        const QString key = mod.value(QStringLiteral("id")).toString();
        const QJsonArray said = m_packsWith.value(key).toArray();
        if (said.size() == 2 && now - said.at(0).toDouble() < 30.0 * kDayMs)
            continue;
        (*left)++;
        Discovery::fetch(this, modrinthSearch({ { QStringLiteral("project_type:modpack") }, { QStringLiteral("dependency_project_ids:") + key } }, QStringLiteral("downloads"), 1),
                         [this, run, key, now, settle](const Discovery::Reply& reply) {
                             if (passing(reply))
                                 run->missed.insert(QStringLiteral("because"));
                             if (reply.ok)
                                 m_packsWith.insert(key, QJsonArray{ now, QJsonDocument::fromJson(reply.body).object().value(QStringLiteral("total_hits")).toDouble() });
                             settle();
                         });
    }
    settle();
}

// Packs that carry two or more of the same telling mods.
void StorefrontBackend::becausePacks(const RunPtr& run, const QStringList& marks)
{
    struct Found {
        QVariantMap hit;
        QSet<QString> shares;
    };
    auto found = std::make_shared<QHash<QString, Found>>();
    auto left = std::make_shared<int>(0);
    QHash<QString, QString> names;
    for (const QVariantMap& mod : std::as_const(run->marks))
        names.insert(mod.value(QStringLiteral("id")).toString(), mod.value(QStringLiteral("title")).toString());
    QList<QStringList> pairs;
    for (qsizetype a = 0; a < marks.size(); a++) {
        for (qsizetype b = a + 1; b < marks.size() && pairs.size() < 4; b++)
            pairs.append({ marks.at(a), marks.at(b) });
    }
    *left = static_cast<int>(pairs.size());
    for (const QStringList& pair : std::as_const(pairs)) {
        const QUrl url = modrinthSearch({ { QStringLiteral("project_type:modpack") }, { QStringLiteral("dependency_project_ids:") + pair.at(0) }, { QStringLiteral("dependency_project_ids:") + pair.at(1) } },
                                        QStringLiteral("follows"), 30);
        Discovery::fetch(this, url, [this, run, found, left, pair, names](const Discovery::Reply& reply) {
            if (reply.ok) {
                for (const QVariantMap& hit : modrinthRows(reply.body, QStringLiteral("modpack"))) {
                    Found& one = (*found)[hit.value(QStringLiteral("id")).toString()];
                    one.hit = hit;
                    one.shares.unite({ pair.at(0), pair.at(1) });
                }
            } else if (passing(reply)) {
                run->missed.insert(QStringLiteral("because"));
            }
            if (--(*left) > 0)
                return;
            QList<Found> rows = found->values();
            std::sort(rows.begin(), rows.end(), [](const Found& a, const Found& b) {
                if (a.shares.size() != b.shares.size())
                    return a.shares.size() > b.shares.size();
                return a.hit.value(QStringLiteral("follows")).toDouble() > b.hit.value(QStringLiteral("follows")).toDouble();
            });
            for (const Found& one : std::as_const(rows)) {
                QStringList shared;
                for (const QString& key : one.shares)
                    shared.append(names.value(key));
                shared.sort();
                const QString what = shared.size() == 2 ? tr("%1 and %2").arg(shared.at(0), shared.at(1))
                                                        : tr("%1, %2 and %3").arg(shared.at(0), shared.at(1), shared.size() == 3 ? shared.at(2) : tr("%1 more").arg(shared.size() - 2));
                QVariantMap row = entry(one.hit, tr("Shares %1").arg(what));
                row.insert(QStringLiteral("together"), tr("They share %1 with it").arg(what));
                run->because.append(row);
            }
            run->becauseReason = tr("They have the same main mods");
            step(run);
        });
    }
}

// Mods that packs like it also carry.
void StorefrontBackend::becauseMods(const RunPtr& run, const QStringList& marks)
{
    QList<QStringList> all{ { QStringLiteral("project_types:modpack") } };
    for (const QString& mark : marks.mid(0, 2))
        all.append({ QStringLiteral("dependency_project_ids:") + mark });
    const QUrl url = modrinthSearch(all, QStringLiteral("downloads"), 20, QStringLiteral("v3"));
    Discovery::fetch(this, url, [this, run](const Discovery::Reply& reply) {
        if (!reply.ok) {
            if (passing(reply))
                run->missed.insert(QStringLiteral("because"));
            step(run);
            return;
        }
        // Each pack lists all it carries, which makes this the one long answer of the page.
        Discovery::offThread<QList<QStringList>>(
            this,
            [body = reply.body] {
                QList<QStringList> packs;
                for (const QJsonValue& value : QJsonDocument::fromJson(body).object().value(QStringLiteral("hits")).toArray()) {
                    QStringList carried;
                    for (const QJsonValue& id : value.toObject().value(QStringLiteral("dependency_project_ids")).toArray())
                        carried.append(id.toString());
                    if (carried.size() >= 10)
                        packs.append(carried);
                }
                return packs;
            },
            [this, run](const QList<QStringList>& packs) {
                const bool single = !run->subject.isEmpty();
                const QStringList mine = single ? QStringList{ run->own } : m_discover->modsOf(run->instanceId);
                const QList<Discovery::Front::Company> others =
                    packs.size() < 5 ? QList<Discovery::Front::Company>() : Discovery::Front::company(packs, QSet<QString>(mine.begin(), mine.end()), std::max<int>(3, static_cast<int>(packs.size() * 0.3)));
                if (others.isEmpty()) {
                    step(run);
                    return;
                }
                QStringList keys;
                QHash<QString, int> times;
                for (const Discovery::Front::Company& one : others.mid(0, 100)) {
                    keys.append(one.key);
                    times.insert(one.key, one.packs);
                }
                const int of = static_cast<int>(packs.size());
                Discovery::fetch(this, modrinthSearch({ anyProject(keys) }, QStringLiteral("downloads"), 100), [this, run, times, of, single](const Discovery::Reply& answer) {
                    if (answer.ok) {
                        const InstanceItem* item = m_library->itemFor(run->instanceId);
                        const Discovery::Target target{ item ? item->mcVersion() : QString(), item ? loaderOf(item) : QString() };
                        QList<QVariantMap> rows;
                        for (const QVariantMap& hit : modrinthRows(answer.body, QStringLiteral("mod"))) {
                            if (Discovery::Front::telling(hit)
                                && (single || Discovery::projectFits(QStringLiteral("mod"), hit.value(QStringLiteral("gameVersions")).toStringList(), hit.value(QStringLiteral("loaders")).toStringList(), target).ok))
                                rows.append(hit);
                        }
                        std::stable_sort(rows.begin(), rows.end(), [&](const QVariantMap& a, const QVariantMap& b) {
                            return times.value(a.value(QStringLiteral("id")).toString()) > times.value(b.value(QStringLiteral("id")).toString());
                        });
                        for (const QVariantMap& hit : std::as_const(rows))
                            run->because.append(entry(hit, (single ? tr("In %1 of %2 packs that have it") : tr("In %1 of %2 packs like it")).arg(times.value(hit.value(QStringLiteral("id")).toString())).arg(of)));
                        run->becauseReason = single ? tr("Also in popular packs that have it") : tr("Also in packs with the same mods, and works with your instance");
                    } else if (passing(answer)) {
                        run->missed.insert(QStringLiteral("because"));
                    }
                    step(run);
                });
            });
    });
}

// ---- what goes with one project ----

QVariantMap StorefrontBackend::related(const QVariantMap& hit)
{
    static const QVariantMap loading{ { QStringLiteral("state"), QStringLiteral("loading") }, { QStringLiteral("items"), QVariantList() } };
    const QString id = hit.value(QStringLiteral("id")).toString();
    if (id.isEmpty())
        return loading;
    const auto there = m_related.constFind(id);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (there != m_related.constEnd() && (!m_relatedMissed.contains(id) || now - m_relatedMissed.value(id) < 60 * 1000))
        return there.value();
    m_relatedMissed.remove(id);
    m_related.insert(id, loading);
    m_relatedOrder.removeOne(id);
    m_relatedOrder.append(id);
    while (m_relatedOrder.size() > 30)
        m_related.remove(m_relatedOrder.takeFirst());

    auto run = std::make_shared<Run>();
    run->wording = m_wording;
    run->type = hit.value(QStringLiteral("type")).toString();
    run->subject = hit;
    const QString other = hit.value(QStringLiteral("alsoId")).toString();
    run->own = Discovery::sourceOfKey(id) == QLatin1String("modrinth") ? m_discover->idOf(id) : !other.isEmpty() && Discovery::sourceOfKey(other) == QLatin1String("modrinth") ? other : QString();
    // Only Modrinth says what a pack is made of; something that is on CurseForge alone goes by its kind.
    if (run->own.isEmpty() || (run->type != QLatin1String("modpack") && run->type != QLatin1String("mod"))) {
        relatedKinds(run);
        step(run);
        return loading;
    }
    if (run->type == QLatin1String("mod")) {
        becauseMods(run, { run->own });
        return loading;
    }
    Discovery::fetch(this, modrinthSearch({ { QStringLiteral("project_id:") + run->own } }, QStringLiteral("downloads"), 1, QStringLiteral("v3")), [this, run](const Discovery::Reply& reply) {
        QStringList carried;
        if (passing(reply))
            run->missed.insert(QStringLiteral("because"));
        const QJsonArray hits = reply.ok ? QJsonDocument::fromJson(reply.body).object().value(QStringLiteral("hits")).toArray() : QJsonArray();
        for (const QJsonValue& key : hits.first().toObject().value(QStringLiteral("dependency_project_ids")).toArray())
            carried.append(key.toString());
        becauseOf(run, carried);
    });
    return loading;
}

// The best known with the same two kinds; one kind alone would be a chart.
void StorefrontBackend::relatedKinds(const RunPtr& run)
{
    run->kindsAsked = true;
    QStringList known;
    for (const QVariant& one : m_discover->categoriesFor(run->type))
        known.append(one.toMap().value(QStringLiteral("key")).toString());
    QStringList kinds;
    for (const QString& key : run->subject.value(QStringLiteral("categories")).toStringList()) {
        if (known.contains(key) && kinds.size() < 2)
            kinds.append(key);
    }
    if (kinds.size() < 2)
        return;
    run->waiting++;
    const QString reason = tr("Also %1 and %2").arg(m_discover->categoryLabel(kinds.at(0)).toLower(), m_discover->categoryLabel(kinds.at(1)).toLower());
    Discovery::fetch(this, modrinthSearch({ { QStringLiteral("project_type:") + run->type }, { QStringLiteral("categories:") + kinds.at(0) }, { QStringLiteral("categories:") + kinds.at(1) } }, QStringLiteral("follows"), 20),
                     [this, run, reason](const Discovery::Reply& reply) {
                         if (reply.ok) {
                             run->because.clear();
                             for (const QVariantMap& hit : modrinthRows(reply.body, run->type))
                                 run->because.append(entry(hit, QString()));
                             run->becauseReason = reason;
                         } else if (passing(reply)) {
                             run->missed.insert(QStringLiteral("because"));
                         }
                         step(run);
                     });
}

void StorefrontBackend::finishRelated(const RunPtr& run)
{
    constexpr int kLeast = 4;
    const QString id = run->subject.value(QStringLiteral("id")).toString();
    const QString name = Discovery::Front::sameName(run->subject);
    QVariantList items;
    QSet<QString> named{ name };
    QHash<QString, int> by;
    for (const QVariant& value : std::as_const(run->because)) {
        const QVariantMap hit = value.toMap().value(QStringLiteral("hit")).toMap();
        const QString key = hit.value(QStringLiteral("id")).toString();
        const QString same = Discovery::Front::sameName(hit);
        if (Discovery::Front::putAway(hit) || key == id || key == run->own || named.contains(same) || have(hit) || by.value(hit.value(QStringLiteral("author")).toString()) >= 2)
            continue;
        named.insert(same);
        by[hit.value(QStringLiteral("author")).toString()]++;
        m_discover->know(hit);
        items.append(value);
        if (items.size() == 12)
            break;
    }
    if (items.size() < kLeast && !run->kindsAsked) {
        run->waiting = 1;
        relatedKinds(run);
        step(run);
        return;
    }
    const bool kinds = run->kindsAsked;
    const QVariantMap said{ { QStringLiteral("state"), items.size() < kLeast ? QStringLiteral("none") : QStringLiteral("ready") },
                      { QStringLiteral("title"), run->type == QLatin1String("mod") && !kinds ? tr("Often played with it") : tr("More like this") },
                      { QStringLiteral("reason"), run->type == QLatin1String("modpack") && !kinds ? tr("They have the same main mods") : run->becauseReason },
                      { QStringLiteral("items"), items.size() < kLeast ? QVariantList() : items } };
    // Somebody may have looked at thirty others since.
    if (m_related.contains(id)) {
        m_related.insert(id, said);
        if (items.size() < kLeast && !run->missed.isEmpty())
            m_relatedMissed.insert(id, QDateTime::currentMSecsSinceEpoch());
        emit relatedChanged(id);
    }
}

// What fits the version and loader played the most: always there, for when the mods say nothing.
void StorefrontBackend::askFits(const RunPtr& run)
{
    struct Combo {
        QString loader;
        QString version;
        double time = 0;
        int count = 0;
        QString id;
    };
    QHash<QString, Combo> played;
    for (const InstanceItem* item : m_library->instances()) {
        if (!item->versionKnown() || loaderOf(item).isEmpty())
            continue;
        Combo& combo = played[loaderOf(item) + QLatin1Char('|') + item->mcVersion()];
        combo.loader = loaderOf(item);
        combo.version = item->mcVersion();
        combo.time += item->playtime() + 1;
        combo.count++;
        combo.id = item->instanceId();
    }
    Combo top;
    for (const Combo& combo : std::as_const(played)) {
        if (combo.time > top.time || (combo.time == top.time && combo.version > top.version))
            top = combo;
    }
    if (top.count == 0)
        return;
    const bool loads = Discovery::usesLoader(run->type);
    run->fitsTitle = loads ? tr("Because you play %1 %2").arg(m_discover->loaderLabel(top.loader), top.version) : tr("Because you play %1").arg(top.version);
    // A pack brings its own instance, so it doesn't fit into the ones there are. %1 of a single one is its name, which the
    // page puts in, as it knows when it is renamed.
    run->fitsReason = run->type == QLatin1String("modpack") ? tr("For the version you play most") : top.count == 1 ? tr("Fits %1") : tr("Fits %1 of your instances").arg(top.count);
    run->fitsOne = run->type != QLatin1String("modpack") && top.count == 1 ? top.id : QString();
    run->fitsVersion = top.version;
    run->fitsLoader = loads ? top.loader : QString();
    Discovery::Filters filters;
    filters.type = run->type;
    filters.sort = kFitsSort;
    filters.fitVersion = top.version;
    filters.fitLoader = top.loader;
    ask(run, QStringLiteral("fits"), Discovery::modrinthSearchUrl(Discovery::modrinthBase(), QString(), filters, 0, 40), false);
}

void StorefrontBackend::finish(const RunPtr& run)
{
    const QString type = run->type;
    if (run->answered == 0) {
        // Nothing came back. What was kept from an earlier day stays up, and says so.
        m_runs.remove(type);
        m_stale.insert(type, true);
        m_problem = run->problem == QLatin1String("offline") || run->problem == QLatin1String("rateLimited") ? run->problem : QStringLiteral("server");
        m_revision++;
        emit changed();
        return;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const auto owned = [this](const QVariantMap& hit) { return have(hit); };
    const QJsonObject kind = m_document.value(QStringLiteral("kinds")).toObject().value(type).toObject();
    // What this page takes over from: a section that could not be asked about today stays as it was there.
    const Page before = m_next.contains(type) ? m_next.value(type) : m_pages.value(type);
    QSet<QString> held;
    const auto hold = [&before, &held](Shelf& shelf) {
        for (const QVariant& value : before.sections) {
            const QVariantMap section = value.toMap();
            if (section.value(QStringLiteral("key")).toString() != shelf.key)
                continue;
            shelf = Discovery::Front::again(section, shelf);
            held.insert(shelf.key);
        }
    };
    const Discovery::Front::Floors floors = Discovery::Front::floorsFor(type);
    const QDate worked = QDate::fromString(m_documentDay, Qt::ISODate);
    const bool lately = worked.isValid() && worked.daysTo(QDate::currentDate()) <= kDocumentDays;
    // A hit the service sends is the site's own answer, so it is read the same way.
    const auto sent = [&](const QJsonObject& one) { return Discovery::Front::modrinthEntry(one.value(QStringLiteral("h")).toObject(), type); };

    Shelf rising;
    rising.key = QStringLiteral("rising");
    rising.form = QStringLiteral("tiles");
    rising.title = tr("Rising this week");
    rising.reason = tr("Growing far faster than others their size");
    rising.least = 5;
    rising.most = 5;
    rising.each = 1;
    rising.more = true;
    rising.owned = true;
    for (const QJsonValue& value : lately ? kind.value(QStringLiteral("rising")).toArray() : QJsonArray()) {
        const QJsonObject one = value.toObject();
        const int times = qRound(one.value(QStringLiteral("x")).toDouble());
        if (times < 2)
            continue;
        QVariantMap row = entry(sent(one), type == QLatin1String("modpack") ? tr("Growing %1 times as fast as packs its size").arg(times)
                                         : type == QLatin1String("mod")     ? tr("Growing %1 times as fast as mods its size").arg(times)
                                                                            : tr("Growing %1 times as fast as others its size").arg(times));
        row.insert(QStringLiteral("line"), one.value(QStringLiteral("d")).toArray().toVariantList());
        row.insert(QStringLiteral("short"), tr("%1 times as fast").arg(times));
        rising.entries.append(row);
    }

    // What next to nobody follows is not held out as something for you, however well it fits.
    const auto unknown = [&floors](const QVariantMap& hit) {
        const double follows = hit.value(QStringLiteral("follows")).toDouble();
        return follows >= 0 && follows < floors.newFollows;
    };
    run->because.removeIf([&unknown](const QVariant& one) { return unknown(one.toMap().value(QStringLiteral("hit")).toMap()); });

    Shelf because;
    because.key = QStringLiteral("because");
    // Whether it is about the mods of one instance, not only about a version.
    const bool matched = run->because.size() >= 4;
    if (matched) {
        because.form = QStringLiteral("because");
        // %1 is the instance's name, put in by the page, which knows when it is renamed.
        because.title = type == QLatin1String("mod") ? tr("Goes with %1") : tr("Because you play %1");
        because.reason = run->becauseReason;
        because.entries = run->because;
        because.extra.insert(QStringLiteral("instanceId"), run->instanceId);
    } else if (!run->fitsTitle.isEmpty()) {
        because.form = QStringLiteral("row");
        because.title = run->fitsTitle;
        because.reason = run->fitsReason;
        because.more = true;
        because.extra = { { "sort", kFitsSort }, { "version", run->fitsVersion }, { "loader", run->fitsLoader }, { "instanceId", run->fitsOne } };
        // Those with a picture of their own first.
        QList<QVariantMap> rows = run->lists.value(QStringLiteral("fits"));
        rows.removeIf(unknown);
        std::stable_partition(rows.begin(), rows.end(), [](const QVariantMap& hit) { return !hit.value(QStringLiteral("cover")).toString().isEmpty(); });
        for (const QVariantMap& hit : std::as_const(rows))
            because.entries.append(entry(hit, QString()));
    }
    because.least = 4;
    because.most = 10;
    if (run->because.size() < 4 && (run->missed.contains(QStringLiteral("because")) || run->missed.contains(QStringLiteral("fits"))))
        hold(because);

    Shelf fresh;
    fresh.key = QStringLiteral("fresh");
    fresh.form = QStringLiteral("row");
    fresh.title = tr("New and popular");
    fresh.reason = tr("Out for less than three months");
    fresh.least = 4;
    fresh.most = 10;
    fresh.more = true;
    {
        QList<QVariantMap> rows = run->lists.value(QStringLiteral("fresh")) + run->lists.value(QStringLiteral("flame"));
        rows.removeIf([now](const QVariantMap& hit) { return !Discovery::Front::isLovedNew(hit, now); });
        std::stable_sort(rows.begin(), rows.end(), [now](const QVariantMap& a, const QVariantMap& b) { return Discovery::Front::lovedNewScore(a, now) > Discovery::Front::lovedNewScore(b, now); });
        for (const QVariantMap& hit : std::as_const(rows)) {
            const int days = static_cast<int>(Discovery::Front::ageDays(hit, now));
            const double follows = hit.value(QStringLiteral("follows")).toDouble();
            fresh.entries.append(entry(hit, follows < 0 ? tr("%1 downloads in %2 days").arg(number(hit.value(QStringLiteral("downloads")).toDouble())).arg(days)
                                                        : tr("%1 followers in %2 days").arg(number(follows)).arg(days)));
        }
    }

    if (run->missed.contains(QStringLiteral("fresh")))
        hold(fresh);

    Shelf quiet;
    quiet.key = QStringLiteral("quiet");
    quiet.form = QStringLiteral("list");
    quiet.title = tr("Hidden gems");
    quiet.reason = tr("Small, with more followers than most their size");
    quiet.least = 4;
    quiet.most = 10;
    quiet.more = true;
    {
        QList<QVariantMap> rows;
        for (const QJsonValue& value : kind.value(QStringLiteral("quiet")).toArray())
            rows.append(sent(value.toObject()));
        if (rows.isEmpty()) {
            rows = run->lists.value(QStringLiteral("quiet"));
            rows.removeIf([now](const QVariantMap& hit) { return !Discovery::Front::isQuiet(hit, now); });
            std::stable_sort(rows.begin(), rows.end(), [](const QVariantMap& a, const QVariantMap& b) { return Discovery::Front::quietScore(a) > Discovery::Front::quietScore(b); });
        }
        // A different part of them comes forward each day; the best of them always lead the whole list.
        const qsizetype turn = rows.size() > 20 ? (QDate::currentDate().toJulianDay() * 5) % (rows.size() - 10) : 0;
        std::rotate(rows.begin(), rows.begin() + turn, rows.end());
        for (const QVariantMap& hit : std::as_const(rows))
            quiet.entries.append(entry(hit, tr("%1 people follow it, %2 downloads").arg(number(hit.value(QStringLiteral("follows")).toDouble()), number(hit.value(QStringLiteral("downloads")).toDouble()))));
    }

    if (quiet.entries.isEmpty() && run->missed.contains(QStringLiteral("quiet")))
        hold(quiet);

    // What many people follow, for the lead on a day when nothing else has a picture.
    Shelf followed;
    for (const QVariantMap& hit : run->lists.value(QStringLiteral("followed")))
        followed.entries.append(entry(hit, tr("%1 people follow it").arg(number(hit.value(QStringLiteral("follows")).toDouble()))));
    if (!followed.entries.isEmpty()) {
        const qsizetype turn = QDate::currentDate().toJulianDay() * 3 % followed.entries.size();
        std::rotate(followed.entries.begin(), followed.entries.begin() + turn, followed.entries.end());
    }

    Shelf downloads;
    downloads.key = QStringLiteral("downloads");
    downloads.form = QStringLiteral("row");
    downloads.title = tr("Most downloaded");
    downloads.more = true;
    downloads.least = 4;
    downloads.most = 10;
    downloads.owned = true;
    downloads.extra = { { "sort", "downloads" }, { "version", "" }, { "loader", "" } };
    for (const QVariantMap& hit : run->lists.value(QStringLiteral("downloads")))
        downloads.entries.append(entry(hit, QString()));

    if (run->missed.contains(QStringLiteral("downloads")))
        hold(downloads);
    // Nothing its own maker has put away is held out to anybody. The chart stays what it is.
    for (Shelf* shelf : { &rising, &because, &fresh, &quiet, &followed })
        Discovery::Front::leaveOutPutAway(&shelf->entries);

    Shelf kinds;
    kinds.key = QStringLiteral("kinds");
    kinds.form = QStringLiteral("kinds");
    kinds.title = tr("Browse by category");
    kinds.entries.append(QVariantMap{ { "all", true } });
    // All of them once more where the page ends.
    Shelf everyKind = kinds;
    everyKind.key = QStringLiteral("everyKind");
    everyKind.form = QStringLiteral("everyKind");

    Shelf collections;
    collections.key = QStringLiteral("collections");
    collections.form = QStringLiteral("collections");
    collections.title = tr("Collections");
    collections.reason = tr("Hand-picked");
    collections.owned = true;
    collections.most = 30;

    Shelf maker;
    maker.key = QStringLiteral("creator");
    maker.form = QStringLiteral("creator");
    maker.title = tr("Featured creator");
    maker.owned = true;
    maker.each = 3;
    maker.least = 3;
    maker.most = 3;

    // What is only known by its ID: the owner's picks and what is in the collections.
    const Discovery::Front::Picks picks = Discovery::Front::picksFor(type, m_document, QDate::currentDate(), PortalAccount::Service::address());
    if (picks.weekly || !picks.weekTitle.isEmpty()) {
        // A special week has a name of its own, and says what it is about.
        collections.title = picks.weekTitle.isEmpty() ? collections.title : tr("Collections: %1").arg(picks.weekTitle);
        collections.reason = !picks.weekText.isEmpty() ? picks.weekText : picks.weekTitle.isEmpty() ? tr("New ones every Monday") : QString();
        collections.extra.insert(QStringLiteral("weekly"), picks.weekly);
        // A week with a name has the page behind "See all" to itself.
        collections.extra.insert(QStringLiteral("special"), !picks.weekTitle.isEmpty());
    }
    const auto missed = std::make_shared<bool>(false);
    resolve(this, picks.keys(type), [this, run, now, owned, type, picks, before, held, missed, matched, rising, because, fresh, quiet, followed, downloads, kinds, everyKind, collections, maker](const QHash<QString, QVariantMap>& known) mutable {
        QVariantList chosen;
        for (const Discovery::Front::Pick& pick : picks.lead) {
            if (known.contains(pick.key))
                chosen.append(entry(known.value(pick.key), pick.line.isEmpty() ? tr("Picked for this week") : pick.line));
        }
        for (const Discovery::Front::Collection& one : picks.collections) {
            const QVariantMap made = collectionEntry(one, known);
            // Fewer than three left is not a collection any more.
            if (made.value(QStringLiteral("count")).toInt() < 3)
                continue;
            collections.entries.append(made);
        }
        for (const QString& key : picks.makerKeys) {
            if (known.contains(key))
                maker.entries.append(entry(known.value(key), QString()));
        }
        if (!maker.entries.isEmpty())
            maker.extra.insert(QStringLiteral("creator"), picks.maker);

        // What this week's collections begin with, another one of each every day, in the words of whoever picked it.
        Shelf week;
        for (int nth = 0; nth < 3; nth++) {
            for (const QVariant& value : std::as_const(collections.entries)) {
                QVariantList of = value.toMap().value(QStringLiteral("items")).toList();
                of.removeIf([&type](const QVariant& one) { return one.toMap().value(QStringLiteral("hit")).toMap().value(QStringLiteral("type")).toString() != type; });
                if (nth < of.size())
                    week.entries.append(of.at((QDate::currentDate().toJulianDay() + nth) % of.size()));
            }
        }
        // More than there is room for: which of them stand at the top is up to their pictures.
        QList<Shelf> from{ week, rising };
        if (matched)
            from.append(because);
        from << fresh << quiet << followed;
        const QVariantList candidates = Discovery::Front::lead(chosen, from, owned, 12);
        run->picked = !chosen.isEmpty() && !candidates.isEmpty() && candidates.first().toMap().value(QStringLiteral("hit")) == chosen.first().toMap().value(QStringLiteral("hit"));

        chooseLead(run, candidates, rising.entries.mid(0, rising.most), [this, run, now, owned, before, held, missed, matched, rising, because, fresh, quiet, downloads, kinds, everyKind, collections, maker](const QVariantList& top) mutable {
            Shelf first;
            first.key = QStringLiteral("lead");
            first.form = QStringLiteral("lead");
            first.entries = top;
            first.most = 5;
            if (*missed) {
                run->missed.insert(QStringLiteral("picks"));
                for (Shelf* shelf : { &collections, &maker, &first }) {
                    for (const QVariant& value : before.sections) {
                        if (value.toMap().value(QStringLiteral("key")).toString() == shelf->key)
                            *shelf = Discovery::Front::again(value.toMap(), *shelf);
                    }
                }
            }
            // The largest of the tiles is the first whose picture fills it.
            for (qsizetype i = 1; i < std::min<qsizetype>(rising.entries.size(), rising.most) && !fillsFrame(rising.entries.at(0)); i++) {
                if (fillsFrame(rising.entries.at(i)))
                    rising.entries.move(i, 0);
            }

            Page page;
            page.made = now;
            page.about = run->about;
            // What somebody picked comes before what was counted. A week with a name comes before anything else, and what
            // goes with an instance of yours before what is only for its version.
            QList<Shelf> order{ first, kinds };
            const bool special = collections.extra.value(QStringLiteral("special")).toBool();
            if (matched && !special)
                order << because << collections;
            else if (matched)
                order << collections << because;
            else
                order << collections;
            order << rising << fresh << quiet;
            if (!matched)
                order << because;
            page.sections = Discovery::Front::settle(QList<Shelf>(order) << maker << everyKind, owned);
            // On a thin day what everybody knows is better than an empty half.
            if (page.sections.size() < 6)
                page.sections = Discovery::Front::settle(QList<Shelf>(order) << maker << downloads << everyKind, owned);
            for (const Shelf& shelf : { rising, fresh, quiet }) {
                // What was held is only what the page showed of it.
                if (held.contains(shelf.key))
                    page.wholes.insert(shelf.key, before.wholes.value(shelf.key));
                else if (!shelf.entries.isEmpty())
                    page.wholes.insert(shelf.key, QVariantMap{ { "title", shelf.title }, { "text", shelf.reason }, { "items", shelf.entries.mid(0, 48) } });
            }
            finishPictures(run, page, first.entries);
        });
    }, missed);
}

// The full-size picture for what is shown large. A search only gives a small one.
void StorefrontBackend::finishPictures(const RunPtr& run, Page page, QVariantList wanted)
{
    QStringList keys;
    for (const QVariant& value : std::as_const(page.sections)) {
        const QVariantMap section = value.toMap();
        const QString form = section.value(QStringLiteral("form")).toString();
        const QVariantList items = section.value(QStringLiteral("items")).toList();
        if (form == QLatin1String("tiles"))
            wanted.append(items.value(0));
        else if (form == QLatin1String("collections"))
            for (const QVariant& one : items) {
                keys.append(standInOf(one.toMap()));
                keys.append(galleryOf(one.toMap().value(QStringLiteral("cover")).toString()));
            }
    }
    for (const QVariant& one : std::as_const(wanted))
        keys.append(one.toMap().value(QStringLiteral("hit")).toMap().value(QStringLiteral("id")).toString());
    askPictures(keys, [this, run, page](QHash<QString, QString> pictures, bool missed) mutable {
        if (missed) {
            run->missed.insert(QStringLiteral("pictures"));
            // The ones that were large yesterday can still be.
            const Page before = m_next.contains(run->type) ? m_next.value(run->type) : m_pages.value(run->type);
            std::function<void(const QVariantList&)> keep;
            keep = [&pictures, &keep](const QVariantList& items) {
                for (const QVariant& item : items) {
                    const QVariantMap map = item.toMap(), hit = map.value(QStringLiteral("hit")).toMap();
                    keep(map.value(QStringLiteral("items")).toList());
                    if (const QString picture = hit.value(QStringLiteral("picture")).toString(); !picture.isEmpty())
                        pictures.insert(hit.value(QStringLiteral("id")).toString(), picture);
                }
            };
            for (const QVariant& section : before.sections)
                keep(section.toMap().value(QStringLiteral("items")).toList());
        }
        for (QVariant& value : page.sections) {
            QVariantMap section = value.toMap();
            QVariantList items = section.value(QStringLiteral("items")).toList();
            putPictures(&items, pictures, m_shots, m_smalls);
            section.insert(QStringLiteral("items"), items);
            value = section;
        }
        publish(run, page);
    });
}

void StorefrontBackend::askPictures(QStringList keys, const std::function<void(const QHash<QString, QString>&, bool)>& done)
{
    keys.removeDuplicates();
    keys.removeIf([](const QString& key) { return key.isEmpty() || Discovery::sourceOfKey(key) != QLatin1String("modrinth"); });
    const auto known = [this, keys] {
        QHash<QString, QString> pictures;
        for (const QString& key : keys) {
            if (const QString picture = m_large.value(key); !picture.isEmpty())
                pictures.insert(key, picture);
        }
        return pictures;
    };
    QStringList open = keys;
    open.removeIf([this](const QString& key) { return m_large.contains(key); });
    if (open.isEmpty())
        return done(known(), false);
    QUrl url(Discovery::modrinthBase() + QStringLiteral("/projects"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("ids"), QString::fromLatin1(QUrl::toPercentEncoding(QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(open)).toJson(QJsonDocument::Compact)))));
    url.setQuery(query);
    Discovery::fetch(this, url, [this, known, done](const Discovery::Reply& reply) {
        for (const QJsonValue& value : reply.ok ? QJsonDocument::fromJson(reply.body).array() : QJsonArray()) {
            const QJsonObject project = value.toObject();
            const QString id = project.value(QStringLiteral("id")).toString();
            // The one the maker put forward, else the first that is of the game and not of its menus.
            static const QRegularExpression menus(QStringLiteral("\\b(menus?|settings?|options?|config(uration)?|gui|hud|title screen|loading screen|mod ?list|changelog|roadmap|recipes?)\\b"), QRegularExpression::CaseInsensitiveOption);
            const auto rank = [](const QJsonObject& one) { return one.value(QStringLiteral("featured")).toBool() ? 2 : one.value(QStringLiteral("title")).toString().contains(menus) ? 0 : 1; };
            QJsonObject best;
            QStringList shots;
            for (const QJsonValue& shot : project.value(QStringLiteral("gallery")).toArray()) {
                const QJsonObject one = shot.toObject();
                if (rank(one) > (best.isEmpty() ? -1 : rank(best)))
                    best = one;
                const QString small = one.value(QStringLiteral("url")).toString(), raw = one.value(QStringLiteral("raw_url")).toString();
                if (small.isEmpty())
                    continue;
                if (rank(one) > 0)
                    shots.append(Discovery::imageUrl(small));
                if (!raw.isEmpty())
                    m_smalls.insert(Discovery::imageUrl(raw), Discovery::imageUrl(small));
            }
            const QString raw = best.value(QStringLiteral("raw_url")).toString();
            m_large.insert(id, raw.isEmpty() ? QString() : Discovery::imageUrl(raw));
            m_shots.insert(id, shots);
        }
        done(known(), passing(reply));
    });
}

// The shapes and sizes that fill a large frame in StoreArt.qml.
bool StorefrontBackend::fillsFrame(const QVariant& entry)
{
    const QVariantMap fact = look(entry.toMap().value(QStringLiteral("hit")).toMap().value(QStringLiteral("cover")).toString());
    const double w = fact.value(QStringLiteral("w")).toDouble(), h = fact.value(QStringLiteral("h")).toDouble();
    return w >= 340 && h > 0 && w / h >= 1.25 && w / h <= 2.9;
}

// Goes on once all of these pictures are here or could not be had, or after this many tenths of a second.
void StorefrontBackend::whenSeen(const QStringList& pictures, int tenths, const std::function<void()>& done)
{
    const auto seen = [this, pictures] { return std::all_of(pictures.cbegin(), pictures.cend(), [this](const QString& one) { return one.isEmpty() || look(one).value(QStringLiteral("w")).toInt() != 0; }); };
    if (seen()) {
        done();
        return;
    }
    auto* wait = new QTimer(this);
    wait->setInterval(100);
    connect(wait, &QTimer::timeout, this, [wait, seen, done, left = tenths]() mutable {
        if (!seen() && --left > 0)
            return;
        wait->stop();
        wait->deleteLater();
        done();
    });
    wait->start();
}

// Five of the candidates, by what their pictures are like: those that fill the frame, in the order they came. The first is
// shown as large as a poster, so its picture has to be large and light enough for that.
void StorefrontBackend::chooseLead(const RunPtr& run, const QVariantList& candidates, const QVariantList& tiles, const std::function<void(const QVariantList&)>& done)
{
    QStringList small;
    for (const QVariant& one : candidates + tiles)
        small.append(one.toMap().value(QStringLiteral("hit")).toMap().value(QStringLiteral("cover")).toString());
    // They are small and on their way for this page in any case. A slow one is not waited for long.
    whenSeen(small, 25, [this, run, candidates, done] {
        QVariantList good, others;
        for (qsizetype i = 0; i < candidates.size(); i++)
            ((i == 0 && run->picked) || fillsFrame(candidates.at(i)) ? good : others).append(candidates.at(i));
        // What the owner put there stays there.
        if (run->picked || good.size() < 2)
            return done((good + others).mid(0, 5));
        QStringList keys;
        for (const QVariant& one : good.mid(0, 5))
            keys.append(one.toMap().value(QStringLiteral("hit")).toMap().value(QStringLiteral("id")).toString());
        askPictures(keys, [this, run, good, others, done](const QHash<QString, QString>& pictures, bool) {
            tryLarge(run, good, pictures, 0, [good, others, done](qsizetype first) {
                QVariantList five = good;
                if (first > 0)
                    five.move(first, 0);
                done((five + others).mid(0, 5));
            });
        });
    });
}

void StorefrontBackend::tryLarge(const RunPtr& run, const QVariantList& good, const QHash<QString, QString>& pictures, qsizetype at, const std::function<void(qsizetype)>& done)
{
    constexpr int kWide = 1200;
    constexpr double kDark = 0.13;
    if (at >= std::min<qsizetype>(5, good.size()))
        return done(0);
    const QVariantMap hit = good.at(at).toMap().value(QStringLiteral("hit")).toMap();
    const QString cover = hit.value(QStringLiteral("cover")).toString();
    const QString large = pictures.value(hit.value(QStringLiteral("id")).toString(), cover);
    const double light = look(cover).value(QStringLiteral("l"), 1).toDouble();
    if (light < kDark)
        return tryLarge(run, good, pictures, at + 1, done);
    // With no page up yet somebody is looking at grey blocks: a picture that takes long is taken as it is.
    whenSeen({ large }, m_pages.contains(run->type) ? 60 : 15, [this, run, good, pictures, at, done, large] {
        const int wide = look(large).value(QStringLiteral("w")).toInt();
        if (wide == 0 || wide >= kWide)
            done(at);
        else
            tryLarge(run, good, pictures, at + 1, done);
    });
}

void StorefrontBackend::publish(const RunPtr& run, const Page& settled)
{
    if (run->wording != m_wording)
        return;
    Page page = settled;
    page.day = run->missed.isEmpty() ? today() : QString();
    m_runs.remove(run->type);
    m_stale.insert(run->type, false);
    if (m_type == run->type)
        m_problem.clear();
    write(run->type, page);
    const bool ahead = m_next.contains(run->type);
    if (m_pages.contains(run->type) && Discovery::Front::samePage((ahead ? m_next : m_pages).value(run->type).sections, page.sections)) {
        // Asked again because something was missing, and nothing new came of it: that is no other page to offer.
        (ahead ? m_next : m_pages).insert(run->type, page);
    } else if (m_pages.contains(run->type)) {
        // One is being looked at, or was: this one takes over when Discover is opened next.
        m_next.insert(run->type, page);
    } else {
        show(run->type, page);
    }
    m_revision++;
    emit changed();
}

void StorefrontBackend::resolve(QObject* context, const QHash<QString, QStringList>& keys, const std::function<void(const QHash<QString, QVariantMap>&)>& done, const std::shared_ptr<bool>& missed)
{
    auto found = std::make_shared<QHash<QString, QVariantMap>>();
    auto left = std::make_shared<qsizetype>(keys.size());
    if (keys.isEmpty())
        return done(*found);
    for (auto it = keys.cbegin(); it != keys.cend(); ++it) {
        resolve(context, it.value(), it.key(), [found, left, done](const QHash<QString, QVariantMap>& some) {
            found->insert(some);
            if (--(*left) == 0)
                done(*found);
        }, missed);
    }
}

QVariantMap StorefrontBackend::collectionsOf(const QString& person, const QString& name)
{
    if (person.isEmpty() || m_hidden.contains(person))
        return { { QStringLiteral("state"), QStringLiteral("ready") }, { QStringLiteral("items"), QVariantList() } };
    askCollections(&StorefrontBackend::m_madeBy, person, QStringLiteral("/people/%1/collections").arg(QString::fromLatin1(QUrl::toPercentEncoding(person))), { { "id", person }, { "name", name } });
    const Asked asked = m_madeBy.value(person);
    return { { QStringLiteral("state"), asked.state }, { QStringLiteral("items"), asked.items }, { QStringLiteral("curator"), asked.curator } };
}

QVariantMap StorefrontBackend::earlierCollections(const QString& type)
{
    askCollections(&StorefrontBackend::m_earlier, type, QStringLiteral("/collections/earlier/%1").arg(type), {});
    const Asked asked = m_earlier.value(type);
    QVariantList items;
    for (const QVariant& one : asked.items) {
        if (!m_hidden.contains(one.toMap().value(QStringLiteral("byId")).toString()))
            items.append(one);
    }
    return { { QStringLiteral("state"), asked.state }, { QStringLiteral("items"), items } };
}

// Every collection of this kind, whether or not it has this week: the launcher knows Portal's own, and only what the
// projects in them are has to be asked for.
QVariantMap StorefrontBackend::everyCollection(const QString& type)
{
    constexpr qint64 fresh = 10 * 60 * 1000;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!m_every.contains(type) || now - m_every.value(type).at >= fresh) {
        m_every[type].at = now;
        QList<Discovery::Front::Collection> all = Discovery::Front::standingCollections(type, m_document, QDate::currentDate());
        for (Discovery::Front::Collection& one : all)
            one.kind = type;
        QTimer::singleShot(0, this, [this, type, all] { putTogether(&StorefrontBackend::m_every, type, all); });
    }
    const Asked asked = m_every.value(type);
    return { { QStringLiteral("state"), asked.state }, { QStringLiteral("items"), asked.items } };
}

// These collections with their projects and pictures, as the answer to `key`.
void StorefrontBackend::putTogether(QHash<QString, Asked> StorefrontBackend::*where, const QString& key, const QList<Discovery::Front::Collection>& found)
{
    QHash<QString, QStringList> keys;
    for (const Discovery::Front::Collection& one : found) {
        for (const Discovery::Front::Pick& pick : one.items)
            keys[pick.kind.isEmpty() ? one.kind : pick.kind].append(pick.key);
    }
    for (QStringList& some : keys)
        some.removeDuplicates();
    const auto missed = std::make_shared<bool>(false);
    resolve(this, keys, [this, where, key, found, missed](const QHash<QString, QVariantMap>& known) {
        QVariantList items;
        QStringList pictured;
        for (const Discovery::Front::Collection& one : found) {
            const QVariantMap made = collectionEntry(one, known);
            if (made.value(QStringLiteral("count")).toInt() < 3)
                continue;
            pictured.append(standInOf(made));
            pictured.append(galleryOf(one.cover));
            items.append(made);
        }
        for (const QVariantMap& hit : known)
            m_discover->know(hit);
        askPictures(pictured, [this, where, key, items, found, missed](const QHash<QString, QString>& pictures, bool) mutable {
            putPictures(&items, pictures, m_shots, m_smalls);
            Asked& asked = (this->*where)[key];
            if (!items.isEmpty() || asked.items.isEmpty()) {
                asked.state = !items.isEmpty() || found.isEmpty() ? QStringLiteral("ready") : *missed ? QStringLiteral("offline") : QStringLiteral("gone");
                asked.items = items;
            }
            // Some of them could not be had: tried again soon.
            if (*missed)
                asked.at = QDateTime::currentMSecsSinceEpoch() - 9 * 60 * 1000 - 30 * 1000;
            m_collected++;
            emit collectedChanged();
        });
    }, missed);
}

// The one somebody who types this may be looking for: this week's first, then the others of the kind. Only words and a
// cover, so nothing has to be asked for.
QVariantMap StorefrontBackend::collectionFor(const QString& type, const QString& typed) const
{
    const QJsonObject& document = m_document;
    const QDate day = QDate::currentDate();
    const QString service = PortalAccount::Service::address();
    for (const Discovery::Front::Collection& one : Discovery::Front::picksFor(type, document, day, service).collections + Discovery::Front::standingCollections(type, document, day)) {
        if (one.items.size() < 3 || m_hidden.contains(one.byId) || !Discovery::Front::answers(one, typed))
            continue;
        return { { "id", one.id }, { "kind", one.kind.isEmpty() ? type : one.kind }, { "title", one.title }, { "text", one.text }, { "cover", one.cover }, { "coverSmall", m_smalls.value(one.cover) },
                 { "by", one.by }, { "byId", one.byId }, { "count", one.items.size() } };
    }
    return {};
}

QVariantMap StorefrontBackend::collection(const QString& id)
{
    if (id.isEmpty())
        return { { QStringLiteral("state"), QStringLiteral("gone") }, { QStringLiteral("items"), QVariantList() } };
    askCollections(&StorefrontBackend::m_opened, id, QStringLiteral("/collections/%1").arg(QString::fromLatin1(QUrl::toPercentEncoding(id))), {});
    const Asked asked = m_opened.value(id);
    if (m_hidden.contains(asked.items.value(0).toMap().value(QStringLiteral("byId")).toString()))
        return { { QStringLiteral("state"), QStringLiteral("gone") }, { QStringLiteral("items"), QVariantList() } };
    return { { QStringLiteral("state"), asked.state }, { QStringLiteral("items"), asked.items } };
}

void StorefrontBackend::retryCollection(const QString& id)
{
    if (m_opened.remove(id)) {
        m_collected++;
        emit collectedChanged();
    }
}

void StorefrontBackend::retryEvery(const QString& type)
{
    if (m_every.remove(type)) {
        m_collected++;
        emit collectedChanged();
    }
}

void StorefrontBackend::retryEarlier(const QString& type)
{
    if (m_earlier.remove(type)) {
        m_collected++;
        emit collectedChanged();
    }
}

// Read from a binding, so nothing is said before the answer is here.
void StorefrontBackend::askCollections(QHash<QString, Asked> StorefrontBackend::*where, const QString& key, const QString& path, const QJsonObject& by)
{
    constexpr qint64 fresh = 10 * 60 * 1000;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if ((this->*where).contains(key) && now - (this->*where).value(key).at < fresh)
        return;
    (this->*where)[key].at = now;
    const auto settle = [this, where, key](const QString& state, const QVariantList& items) {
        Asked& asked = (this->*where)[key];
        asked.state = state;
        asked.items = items;
        m_collected++;
        emit collectedChanged();
    };
    PortalAccount::Service::get()->call(this, "GET", path, {}, [this, where, key, by, settle](const PortalAccount::Reply& reply) {
        if (!reply.ok) {
            Asked& asked = (this->*where)[key];
            // Taken back by its maker is as good as gone.
            const bool gone = reply.status == 404 || reply.status == 403;
            // One of Portal's own is part of the launcher, and is there without an account and without the service.
            // A service from before this launcher does not know the newest: that is not one that was taken down, which the
            // document names.
            if (where == &StorefrontBackend::m_opened && asked.items.isEmpty() && !(gone && Discovery::Front::names(m_document, key))) {
                if (const Discovery::Front::Collection own = Discovery::Front::ownCollection(key); !own.id.isEmpty()) {
                    putTogether(where, key, { own });
                    return;
                }
            }
            // Those of earlier weeks are for whoever is signed in, as long as the service says so.
            if (where == &StorefrontBackend::m_earlier && reply.status == 401) {
                // A sign-in that ran out is renewed within seconds.
                if (PortalAccount::Service::get()->expected())
                    asked.at -= fresh - 30 * 1000;
                return settle(QStringLiteral("ready"), {});
            }
            // Tried again soon. What was here is still worth reading.
            if (!gone)
                asked.at -= fresh - 30 * 1000;
            if (gone || asked.items.isEmpty())
                settle(gone ? QStringLiteral("gone") : reply.status == 0 ? QStringLiteral("offline") : QStringLiteral("failed"), {});
            return;
        }
        (this->*where)[key].curator = reply.body.value(QStringLiteral("curator")).toBool();
        QList<Discovery::Front::Collection> found;
        QHash<QString, int> counts;
        QSet<QString> mixed;
        QHash<QString, QStringList> rest;
        QHash<QString, QStringList> keys;
        const QJsonArray all = reply.body.contains(QStringLiteral("collection")) ? QJsonArray{ reply.body.value(QStringLiteral("collection")) } : reply.body.value(QStringLiteral("collections")).toArray();
        for (const QJsonValue& value : all) {
            QJsonObject object = value.toObject();
            if (!by.isEmpty())
                object.insert(QStringLiteral("by"), by);
            // A list has only the first of what is in each.
            if (object.contains(QStringLiteral("first")))
                object.insert(QStringLiteral("items"), object.value(QStringLiteral("first")));
            const Discovery::Front::Collection one = Discovery::Front::collectionFrom(object, PortalAccount::Service::address());
            if (one.id.isEmpty() || one.title.isEmpty())
                continue;
            if (object.contains(QStringLiteral("count")))
                counts.insert(one.id, object.value(QStringLiteral("count")).toInt());
            if (object.value(QStringLiteral("mixed")).toBool())
                mixed.insert(one.id);
            // The others by key alone: enough to say how many of them are in an instance.
            QJsonObject others = object;
            others.insert(QStringLiteral("items"), object.value(QStringLiteral("rest")));
            for (const Discovery::Front::Pick& pick : Discovery::Front::collectionFrom(others, {}).items)
                rest[one.id].append(pick.key);
            for (const Discovery::Front::Pick& pick : one.items)
                keys[pick.kind.isEmpty() ? one.kind : pick.kind].append(pick.key);
            found.append(one);
        }
        for (QStringList& some : keys)
            some.removeDuplicates();
        const auto missed = std::make_shared<bool>(false);
        resolve(this, keys, [this, found, counts, mixed, rest, missed, settle](const QHash<QString, QVariantMap>& known) {
            QVariantList items;
            QStringList standIns;
            for (const Discovery::Front::Collection& one : found) {
                QVariantMap made = collectionEntry(one, known);
                if (made.value(QStringLiteral("items")).toList().isEmpty())
                    continue;
                made.insert(QStringLiteral("count"), counts.value(one.id, made.value(QStringLiteral("count")).toInt()));
                // Said by the service: of these only the first are known here.
                made.insert(QStringLiteral("mixed"), mixed.contains(one.id));
                made.insert(QStringLiteral("rest"), rest.value(one.id));
                standIns.append(standInOf(made));
                standIns.append(galleryOf(one.cover));
                items.append(made);
            }
            for (const QVariantMap& hit : known)
                m_discover->know(hit);
            askPictures(standIns, [this, items, found, missed, settle](const QHash<QString, QString>& pictures, bool) mutable {
                putPictures(&items, pictures, m_shots, m_smalls);
                settle(items.isEmpty() && !found.isEmpty() ? (*missed ? QStringLiteral("offline") : QStringLiteral("gone")) : QStringLiteral("ready"), items);
            });
        }, missed);
    });
}

void StorefrontBackend::reportCollection(const QString& id, const QString& why)
{
    PortalAccount::Service::get()->call(this, "POST", QStringLiteral("/collections/%1/report").arg(QString::fromLatin1(QUrl::toPercentEncoding(id))), { { "why", why } }, [this](const PortalAccount::Reply& reply) {
        emit collectionReported(reply.ok ? QString() : reply.message.isEmpty() ? tr("Try again in a while.") : reply.message);
    });
}

void StorefrontBackend::resolve(QObject* context, const QStringList& keys, const QString& type, const std::function<void(const QHash<QString, QVariantMap>&)>& done, const std::shared_ptr<bool>& missed)
{
    const auto note = [missed](const Discovery::Reply& reply) {
        if (missed && passing(reply))
            *missed = true;
    };
    auto found = std::make_shared<QHash<QString, QVariantMap>>();
    auto left = std::make_shared<int>(1);
    const auto settle = [found, left, done] {
        if (--(*left) == 0)
            done(*found);
    };
    QStringList modrinth;
    QJsonArray flame;
    for (const QString& key : keys) {
        if (const auto seen = m_seen.constFind(type + QLatin1Char('/') + key); seen != m_seen.constEnd())
            found->insert(key, seen.value());
        else if (Discovery::sourceOfKey(key) == QLatin1String("curseforge"))
            flame.append(Discovery::rawIdOfKey(key).toInt());
        else if (!modrinth.contains(key))
            modrinth.append(key);
    }
    for (qsizetype at = 0; at < modrinth.size(); at += 100) {
        (*left)++;
        Discovery::fetch(context, modrinthSearch({ anyProject(modrinth.mid(at, 100)) }, QStringLiteral("follows"), 100), [this, found, settle, note, type](const Discovery::Reply& reply) {
            note(reply);
            if (reply.ok) {
                for (const QVariantMap& hit : modrinthRows(reply.body, type)) {
                    const QString key = hit.value(QStringLiteral("id")).toString();
                    found->insert(key, hit);
                    m_seen.insert(type + QLatin1Char('/') + key, hit);
                }
            }
            settle();
        });
    }
    if (!flame.isEmpty()) {
        (*left)++;
        Discovery::fetchPost(context, QUrl(Discovery::curseforgeBase() + QStringLiteral("/mods")), QJsonDocument(QJsonObject{ { "modIds", flame } }).toJson(QJsonDocument::Compact),
                             [this, found, settle, note, type](const Discovery::Reply& reply) {
                                 note(reply);
                                 if (reply.ok) {
                                     for (const QVariantMap& hit : flameRows(reply.body, type)) {
                                         const QString key = hit.value(QStringLiteral("id")).toString();
                                         found->insert(key, hit);
                                         m_seen.insert(type + QLatin1Char('/') + key, hit);
                                     }
                                 }
                                 settle();
                             });
    }
    settle();
}

QStringList Discover::modsOf(const QString& instanceId) const
{
    QStringList out;
    const auto content = m_content.constFind(instanceId);
    if (content == m_content.constEnd())
        return out;
    for (const Discovery::Installed& one : content->set.all()) {
        if (one.type == QLatin1String("mod") && Discovery::sourceOfKey(one.key) == QLatin1String("modrinth"))
            out.append(one.key);
    }
    return out;
}

QString Discover::idOf(const QString& projectId) const
{
    const auto project = m_projects.constFind(projectId);
    if (project == m_projects.constEnd() || !project->packKnown || Discovery::sourceOfKey(projectId) == QLatin1String("curseforge"))
        return projectId;
    const QString id = project->pack.addonId.toString();
    return id.isEmpty() ? projectId : id;
}

// ---- pictures ----

QVariantMap StorefrontBackend::look(const QString& picture)
{
    static const QVariantMap nothing{ { QStringLiteral("w"), 0 }, { QStringLiteral("h"), 0 } };
    if (const auto known = m_facts.constFind(picture); known != m_facts.constEnd())
        return known.value();
    if (!m_looking.contains(picture) && picture.startsWith(kPicture))
        fetchLook(picture);
    return nothing;
}

// The ones that could not be had: a connection that was away for a minute must not cost a picture for the day.
void StorefrontBackend::lookAgain(bool now)
{
    if (m_unseen.isEmpty())
        return;
    if (!now) {
        // Somebody opened the page: it is worth trying from the start again, though not twice a second.
        m_looksTried = 0;
        if (!m_looksAgain.isActive() || m_looksAgain.remainingTime() > 2000)
            m_looksAgain.start(2000);
        return;
    }
    const QSet<QString> again = std::exchange(m_unseen, {});
    m_looksTried++;
    for (const QString& picture : again)
        fetchLook(picture);
}

void StorefrontBackend::fetchLook(const QString& picture)
{
    m_looking.insert(picture);
    const QString remote = Discovery::remoteImageUrl(picture.mid(kPicture.size()));
    const QString path = DiscoverImageProvider::fileFor(remote);
    struct Seen {
        QSize size;
        double light = 1;
    };
    const auto keep = [this, picture](const Seen& seen) {
        m_looking.remove(picture);
        const QSize size = seen.size;
        const QVariantMap fact{ { QStringLiteral("w"), size.width() > 1 ? size.width() : -1 }, { QStringLiteral("h"), size.height() > 1 ? size.height() : -1 }, { QStringLiteral("l"), seen.light } };
        if (m_facts.value(picture) == fact)
            return;
        m_facts.insert(picture, fact);
        m_looksLater.start();
    };
    const auto measure = [this, path, keep] {
        Discovery::offThread<Seen>(this, [path] {
            QImageReader reader(path);
            Seen seen{ reader.size() };
            // How light it is, from 0 to 1, told from a small one: a large one is only ever the same picture again.
            if (seen.size.width() > 1 && seen.size.width() <= 800) {
                reader.setScaledSize(QSize(24, 14));
                const QImage image = reader.read().convertToFormat(QImage::Format_Grayscale8);
                double sum = 0;
                for (int y = 0; y < image.height(); y++) {
                    for (int x = 0; x < image.width(); x++)
                        sum += image.constScanLine(y)[x];
                }
                if (!image.isNull())
                    seen.light = sum / (255.0 * image.width() * image.height());
            }
            return seen;
        }, keep);
    };
    Discovery::offThread<bool>(this, [path] { return QFile::exists(path); }, [this, picture, remote, path, measure, keep](const bool& there) {
        if (there) {
            measure();
            return;
        }
        // Fetched into the same place the picture provider reads from, so it is on disk when it is drawn.
        Discovery::fetch(this, QUrl(remote), [this, picture, path, measure, keep](const Discovery::Reply& answer) {
            if (!answer.ok || answer.body.isEmpty()) {
                if (passing(answer)) {
                    m_unseen.insert(picture);
                    // After 20 seconds, then twice as long each time, five times in all.
                    if (m_looksTried < 5 && !m_looksAgain.isActive())
                        m_looksAgain.start((20 * 1000) << m_looksTried);
                }
                keep(Seen());
                return;
            }
            Discovery::offThread<bool>(
                this,
                [path, body = answer.body] {
                    QDir().mkpath(QFileInfo(path).absolutePath());
                    QSaveFile file(path);
                    return file.open(QIODevice::WriteOnly) && file.write(body) == body.size() && file.commit();
                },
                [measure](const bool&) { measure(); });
        });
    });
}

}  // namespace Portal
