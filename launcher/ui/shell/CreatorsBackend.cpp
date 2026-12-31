// SPDX-License-Identifier: GPL-3.0-only
#include "CreatorsBackend.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QPointer>
#include <QSaveFile>
#include <QSet>
#include <QUrlQuery>

#include <algorithm>
#include <functional>

#include "Application.h"
#include "DateText.h"
#include "DiscoverBackend.h"
#include "FileSystem.h"
#include "NoticesBackend.h"
#include "ShellWindow.h"
#include "StorefrontBackend.h"
#include "TogetherBackend.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverMatch.h"
#include "discover/DiscoverParse.h"
#include "discover/DiscoverQuery.h"
#include "discover/FrontPlan.h"
#include "net/Online.h"

namespace Portal {

namespace {

constexpr double kDayMs = 24.0 * 60 * 60 * 1000;
constexpr double kCheckEvery = kDayMs / 4;
// Sooner when somebody's work could not be asked about.
constexpr double kCheckAgain = kDayMs / 48;
// What is older than this is no news.
constexpr double kNews = 30 * kDayMs;
const QString kUser = QStringLiteral("modrinth:u:");
const QString kGroup = QStringLiteral("modrinth:o:");
const QString kFlame = QStringLiteral("curseforge:");

double now()
{
    return static_cast<double>(QDateTime::currentMSecsSinceEpoch());
}

double when(const QJsonValue& value)
{
    const QDateTime at = QDateTime::fromString(value.toString(), Qt::ISODate);
    return at.isValid() ? static_cast<double>(at.toMSecsSinceEpoch()) : 0;
}

QUrl search(const QStringList& any, const QString& index, int limit)
{
    QUrl url(Discovery::modrinthBase() + QStringLiteral("/search"));
    // Appended, not braced: a list braced around one list is that list again.
    QJsonArray all;
    all.append(QJsonArray::fromStringList(any));
    const QByteArray facets = QJsonDocument(all).toJson(QJsonDocument::Compact);
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("facets"), QString::fromLatin1(QUrl::toPercentEncoding(QString::fromUtf8(facets))));
    query.addQueryItem(QStringLiteral("index"), index);
    query.addQueryItem(QStringLiteral("limit"), QString::number(limit));
    url.setQuery(query);
    return url;
}

QUrl modrinth3(const QString& path)
{
    QString base = Discovery::modrinthBase();
    if (base.endsWith(QLatin1String("/v2")))
        base = base.chopped(2) + QStringLiteral("v3");
    return QUrl(base + path);
}

// The last updated first, or the most downloaded.
QUrl flameWork(const QString& author, bool latest)
{
    QUrl url(Discovery::curseforgeBase() + QStringLiteral("/mods/search"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("gameId"), QStringLiteral("432"));
    query.addQueryItem(QStringLiteral("authorId"), author);
    query.addQueryItem(QStringLiteral("sortField"), latest ? QStringLiteral("3") : QStringLiteral("6"));
    query.addQueryItem(QStringLiteral("sortOrder"), QStringLiteral("desc"));
    query.addQueryItem(QStringLiteral("pageSize"), QStringLiteral("50"));
    url.setQuery(query);
    return url;
}

// How many there are, of which an answer holds the first.
int totalOf(const QByteArray& body, bool flame)
{
    const QJsonObject root = QJsonDocument::fromJson(body).object();
    return flame ? root.value(QStringLiteral("pagination")).toObject().value(QStringLiteral("totalCount")).toInt() : root.value(QStringLiteral("total_hits")).toInt();
}

// CurseForge has no address for a person, but each project carries its makers' names and faces.
QPair<QString, QString> flameMaker(const QByteArray& body, const QString& id)
{
    for (const QJsonValue& value : QJsonDocument::fromJson(body).object().value(QStringLiteral("data")).toArray()) {
        for (const QJsonValue& one : value.toObject().value(QStringLiteral("authors")).toArray()) {
            const QJsonObject author = one.toObject();
            if (QString::number(static_cast<qint64>(author.value(QStringLiteral("id")).toDouble())) == id)
                return { author.value(QStringLiteral("name")).toString(), Discovery::imageUrl(author.value(QStringLiteral("avatarUrl")).toString()) };
        }
    }
    return {};
}

QString flameType(const QJsonObject& mod)
{
    const int kind = mod.value(QStringLiteral("classId")).toInt();
    for (const char* type : { "mod", "modpack", "resourcepack", "shader", "datapack" }) {
        if (Discovery::curseforgeClassId(QLatin1String(type)) == kind)
            return QLatin1String(type);
    }
    return {};
}

struct Row {
    QVariantMap hit;
    QString latest;  // Modrinth: the newest version's ID. CurseForge: its name.
    double when = 0;
};

QList<Row> modrinthRows(const QByteArray& body)
{
    QList<Row> out;
    for (const QJsonValue& value : QJsonDocument::fromJson(body).object().value(QStringLiteral("hits")).toArray()) {
        const QJsonObject object = value.toObject();
        const QString type = object.value(QStringLiteral("project_type")).toString();
        if (!Discovery::knownType(type))
            continue;
        out.append({ Discovery::Front::modrinthEntry(object, type), object.value(QStringLiteral("latest_version")).toString(), when(object.value(QStringLiteral("date_modified"))) });
    }
    return out;
}

QList<Row> flameRows(const QByteArray& body)
{
    QList<Row> out;
    for (const QJsonValue& value : QJsonDocument::fromJson(body).object().value(QStringLiteral("data")).toArray()) {
        const QJsonObject object = value.toObject();
        const QString type = flameType(object);
        if (type.isEmpty())
            continue;
        Row row{ Discovery::Front::curseforgeEntry(object, type), {}, 0 };
        for (const QJsonValue& file : object.value(QStringLiteral("latestFiles")).toArray()) {
            const double at = when(file.toObject().value(QStringLiteral("fileDate")));
            if (at > row.when) {
                row.when = at;
                row.latest = file.toObject().value(QStringLiteral("displayName")).toString();
            }
        }
        out.append(row);
    }
    return out;
}

QString makerKey(const QVariantMap& hit)
{
    const QString id = hit.value(QStringLiteral("authorId")).toString();
    if (id.isEmpty())
        return {};
    if (hit.value(QStringLiteral("source")).toString() == QLatin1String("curseforge"))
        return kFlame + id;
    return (hit.value(QStringLiteral("group")).toBool() ? kGroup : kUser) + id;
}

QString agoText(double at)
{
    const int days = static_cast<int>(QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(at)).date().daysTo(QDate::currentDate()));
    return days <= 0 ? CreatorsBackend::tr("today") : days == 1 ? CreatorsBackend::tr("yesterday") : CreatorsBackend::tr("%1 days ago").arg(days);
}

QString onDay(double at)
{
    const QDate day = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(at)).date();
    return day.daysTo(QDate::currentDate()) < 14 ? agoText(at) : DateText::say(day, DateText::Style::DayYear);
}

}  // namespace

// One look at everybody's work. Every question it waits for counts one.
struct CreatorsBackend::Round {
    int left = 1;
    bool reached = false;
    QSet<QString> failed;  // creators whose work is not known this time
    QHash<QString, QPair<QString, Row>> rows;  // Modrinth version ID → creator and project
    QList<Release> found;
};

CreatorsBackend::CreatorsBackend(Discover* discover, StorefrontBackend* store, QObject* parent) : QObject(parent), m_discover(discover), m_store(store)
{
    load();
    loadReleases();
    connect(Net::Online::get(), &Net::Online::cameBack, this, [this] {
        if (m_page.value(QStringLiteral("state")).toString() == QLatin1String("offline"))
            open(QVariantMap(m_page));
    });
    // What they put out lately, on the front page: one line for each of them.
    m_store->addLive([this](const QString& type) {
        Discovery::Front::Shelf shelf;
        shelf.key = QStringLiteral("releases");
        shelf.form = QStringLiteral("releases");
        shelf.title = tr("From creators you follow");
        shelf.owned = true;
        shelf.most = 6;
        shelf.each = 1;
        for (const Release& one : std::as_const(m_releases)) {
            if (one.hit.value(QStringLiteral("type")).toString() != type || !follows(one.creator) || now() - one.when > kNews)
                continue;
            const QString name = m_all.value(one.creator).toObject().value(QStringLiteral("name")).toString();
            const QString why = one.fresh             ? tr("New from %1, %2").arg(name, agoText(one.when))
                                : one.version.isEmpty() ? tr("%1 updated it %2").arg(name, agoText(one.when))
                                                        : tr("%1 released %2 %3").arg(name, one.version, agoText(one.when));
            shelf.entries.append(QVariantMap{ { "hit", one.hit }, { "why", why } });
        }
        return QList<Discovery::Front::Shelf>{ shelf };
    });

    PortalAccount::AccountSync::Source source;
    source.key = QStringLiteral("creators");
    source.ofThisPc = true;
    const QPointer<CreatorsBackend> self(this);
    source.ready = [self] { return !self.isNull(); };
    source.read = [self] { return self ? self->m_all : QJsonObject(); };
    source.apply = [self](const QJsonObject& changed) {
        if (!self)
            return;
        for (auto it = changed.begin(); it != changed.end(); ++it) {
            // Another PC may have a newer Portal that knows other sites.
            if (it.key().startsWith(kUser) || it.key().startsWith(kGroup) || it.key().startsWith(kFlame))
                self->m_all.insert(it.key(), it.value());
        }
        self->save();
        self->m_revision++;
        emit self->changed();
        self->check(true);
    };
    Together::keep(source);

    m_clock.setInterval(30 * 60 * 1000);
    connect(&m_clock, &QTimer::timeout, this, [this] { check(); });
    m_clock.start();
    // Not while the launcher is still opening.
    QTimer::singleShot(20 * 1000, this, [this] { check(); });
}

CreatorsBackend* CreatorsBackend::of(Window* window)
{
    if (!window)
        return nullptr;
    if (auto* there = window->findChild<CreatorsBackend*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    StorefrontBackend* store = StorefrontBackend::of(window);
    Discover* discover = Discover::active();
    return store && discover ? new CreatorsBackend(discover, store, window) : nullptr;
}

void CreatorsBackend::startFor(Window* window)
{
    if (window && QFile::exists(storePath()))
        QTimer::singleShot(15 * 1000, window, [window] { of(window); });
}

QString CreatorsBackend::storePath()
{
    return FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("portal-creators.json"));
}

// ---- who is followed ----

void CreatorsBackend::load()
{
    for (const QString& path : { storePath(), storePath() + QStringLiteral(".bak") }) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
        if (!root.value(QStringLiteral("creators")).isObject())
            continue;
        m_all = root.value(QStringLiteral("creators")).toObject();
        return;
    }
}

void CreatorsBackend::save() const
{
    // The last good one stays beside it, for a disk that fails while this is written.
    if (QFile::exists(storePath())) {
        QFile::remove(storePath() + QStringLiteral(".bak"));
        QFile::copy(storePath(), storePath() + QStringLiteral(".bak"));
    }
    QSaveFile file(storePath());
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(QJsonObject{ { "format", 1 }, { "creators", m_all } }).toJson(QJsonDocument::Compact));
    file.commit();
}

int CreatorsBackend::count() const
{
    int out = 0;
    for (const QJsonValue& value : m_all)
        out += value.isObject() ? 1 : 0;
    return out;
}

QVariantList CreatorsBackend::list() const
{
    QVariantList out;
    for (auto it = m_all.begin(); it != m_all.end(); ++it) {
        if (!it.value().isObject())
            continue;
        QVariantMap one = it.value().toObject().toVariantMap();
        one.insert(QStringLiteral("key"), it.key());
        one.insert(QStringLiteral("site"), it.key().startsWith(kFlame) ? QStringLiteral("curseforge") : QStringLiteral("modrinth"));
        for (const Release& release : m_releases) {
            if (release.creator == it.key()) {
                one.insert(QStringLiteral("last"), tr("%1, %2").arg(release.hit.value(QStringLiteral("title")).toString(), agoText(release.when)));
                break;
            }
        }
        out.append(one);
    }
    std::sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) {
        return a.toMap().value(QStringLiteral("name")).toString().localeAwareCompare(b.toMap().value(QStringLiteral("name")).toString()) < 0;
    });
    return out;
}

bool CreatorsBackend::follows(const QString& key) const
{
    return m_all.value(key).isObject();
}

void CreatorsBackend::set(const QString& key, const QJsonValue& value)
{
    m_all.insert(key, value);
    save();
    Together::kept(QStringLiteral("creators"));
    m_store->liveChanged();
    m_revision++;
    emit changed();
}

void CreatorsBackend::toggle(const QVariantMap& creator)
{
    const QString key = creator.value(QStringLiteral("key")).toString();
    if (key.isEmpty())
        return;
    if (follows(key)) {
        set(key, false);
        return;
    }
    if (count() >= kMost) {
        emit full();
        return;
    }
    set(key, QJsonObject{ { "name", creator.value(QStringLiteral("name")).toString() }, { "face", creator.value(QStringLiteral("face")).toString() }, { "at", now() } });
    if (creator.value(QStringLiteral("face")).toString().isEmpty())
        findFace(key);
    check(true);
}

// A search says who made something, not what they look like.
void CreatorsBackend::findFace(const QString& key)
{
    const bool group = key.startsWith(kGroup);
    if (!group && !key.startsWith(kUser))
        return;
    Discovery::fetch(this, modrinth3((group ? QStringLiteral("/organization/") : QStringLiteral("/user/")) + key.mid(kUser.size())), [this, key, group](const Discovery::Reply& reply) {
        const QString face = QJsonDocument::fromJson(reply.body).object().value(group ? QStringLiteral("icon_url") : QStringLiteral("avatar_url")).toString();
        QJsonObject kept = m_all.value(key).toObject();
        if (!reply.ok || face.isEmpty() || kept.isEmpty())
            return;
        kept.insert(QStringLiteral("face"), Discovery::imageUrl(face));
        set(key, kept);
    });
}

QVariantMap CreatorsBackend::makerOf(const QVariantMap& hit) const
{
    const QString key = makerKey(hit);
    if (key.isEmpty())
        return {};
    return { { "key", key }, { "name", hit.value(QStringLiteral("author")) }, { "face", hit.value(QStringLiteral("face")).toString() } };
}

// ---- what they put out ----

void CreatorsBackend::loadReleases()
{
    QFile file(FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache"), QStringLiteral("discover"), QStringLiteral("store-releases.json")));
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    m_checked = root.value(QStringLiteral("checked")).toDouble();
    m_told = root.value(QStringLiteral("told")).toObject();
    for (const QJsonValue& value : root.value(QStringLiteral("releases")).toArray()) {
        const QJsonObject one = value.toObject();
        m_releases.append({ one.value(QStringLiteral("creator")).toString(), one.value(QStringLiteral("hit")).toObject().toVariantMap(), one.value(QStringLiteral("version")).toString(),
                            one.value(QStringLiteral("when")).toDouble(), one.value(QStringLiteral("fresh")).toBool() });
    }
}

void CreatorsBackend::saveReleases() const
{
    const QString path = FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache"), QStringLiteral("discover"), QStringLiteral("store-releases.json"));
    QDir().mkpath(QFileInfo(path).absolutePath());
    QJsonArray releases;
    for (const Release& one : m_releases)
        releases.append(QJsonObject{ { "creator", one.creator }, { "hit", QJsonObject::fromVariantMap(one.hit) }, { "version", one.version }, { "when", one.when }, { "fresh", one.fresh } });
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(QJsonObject{ { "checked", m_checked }, { "told", m_told }, { "releases", releases } }).toJson(QJsonDocument::Compact));
    file.commit();
}

void CreatorsBackend::check(bool force)
{
    if (m_checking || count() == 0 || (!force && now() - m_checked < kCheckEvery))
        return;
    m_checking = true;
    auto round = std::make_shared<Round>();
    const auto settle = [this, round] {
        if (--round->left == 0)
            readVersions(round);
    };
    // Everybody on Modrinth in one question for each fifty; the site searches them by name.
    QStringList names;
    QStringList people;
    for (auto it = m_all.begin(); it != m_all.end(); ++it) {
        if (!it.value().isObject())
            continue;
        const QString key = it.key();
        if (key.startsWith(kUser)) {
            names.append(QStringLiteral("author:") + it.value().toObject().value(QStringLiteral("name")).toString());
            people.append(key);
        } else if (key.startsWith(kGroup)) {
            round->left++;
            Discovery::fetch(this, modrinth3(QStringLiteral("/organization/%1/projects").arg(key.mid(kGroup.size()))), [this, round, settle, key](const Discovery::Reply& reply) {
                QStringList ids;
                for (const QJsonValue& project : reply.ok ? QJsonDocument::fromJson(reply.body).array() : QJsonArray()) {
                    if (now() - when(project.toObject().value(QStringLiteral("updated"))) < kNews)
                        ids.append(QStringLiteral("project_id:") + project.toObject().value(QStringLiteral("id")).toString());
                }
                round->reached = round->reached || reply.ok;
                if (!reply.ok && reply.status != 404)
                    round->failed.insert(key);
                if (ids.isEmpty()) {
                    settle();
                    return;
                }
                Discovery::fetch(this, search(ids.mid(0, 100), QStringLiteral("updated"), 40), [round, settle, key](const Discovery::Reply& answer) {
                    if (!answer.ok)
                        round->failed.insert(key);
                    for (const Row& row : answer.ok ? modrinthRows(answer.body) : QList<Row>())
                        round->rows.insert(row.latest, { key, row });
                    settle();
                });
            });
        } else if (key.startsWith(kFlame)) {
            round->left++;
            Discovery::fetch(this, flameWork(key.mid(kFlame.size()), true), [round, settle, key](const Discovery::Reply& reply) {
                round->reached = round->reached || reply.ok;
                if (!reply.ok && reply.status != 404)
                    round->failed.insert(key);
                for (const Row& row : reply.ok ? flameRows(reply.body) : QList<Row>()) {
                    if (now() - row.when < kNews)
                        round->found.append({ key, row.hit, row.latest, row.when, now() - row.hit.value(QStringLiteral("created")).toDouble() < kNews && row.when - row.hit.value(QStringLiteral("created")).toDouble() < kDayMs });
                }
                settle();
            });
        }
    }
    for (qsizetype at = 0; at < names.size(); at += 50) {
        round->left++;
        Discovery::fetch(this, search(names.mid(at, 50), QStringLiteral("updated"), 100), [this, round, settle, asked = people.mid(at, 50)](const Discovery::Reply& reply) {
            round->reached = round->reached || reply.ok;
            if (!reply.ok)
                round->failed.unite(QSet<QString>(asked.begin(), asked.end()));
            for (const Row& row : reply.ok ? modrinthRows(reply.body) : QList<Row>()) {
                // The name is only how they are found; who it is, is the ID. A project of a group is the group's.
                const QString person = kUser + row.hit.value(QStringLiteral("authorId")).toString();
                if (now() - row.when < kNews && follows(person))
                    round->rows.insert(row.latest, { person, row });
            }
            settle();
        });
    }
    settle();
}

// When each newest version really came out, and what it is called: a project also counts as
// "updated" when only its page was edited.
void CreatorsBackend::readVersions(const std::shared_ptr<Round>& round)
{
    if (!round->reached) {
        m_checking = false;
        return;
    }
    const QStringList all = round->rows.keys();
    if (all.isEmpty()) {
        take(round);
        return;
    }
    round->left = static_cast<int>((all.size() + 99) / 100);
    for (qsizetype from = 0; from < all.size(); from += 100) {
        const QStringList ids = all.mid(from, 100);
        QUrl url(Discovery::modrinthBase() + QStringLiteral("/versions"));
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("ids"), QString::fromLatin1(QUrl::toPercentEncoding(QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(ids)).toJson(QJsonDocument::Compact)))));
        url.setQuery(query);
        Discovery::fetch(this, url, [this, round, ids](const Discovery::Reply& reply) {
            if (!reply.ok) {
                for (const QString& id : ids)
                    round->failed.insert(round->rows.value(id).first);
            }
            for (const QJsonValue& value : reply.ok ? QJsonDocument::fromJson(reply.body).array() : QJsonArray()) {
                const QJsonObject version = value.toObject();
                const auto row = round->rows.constFind(version.value(QStringLiteral("id")).toString());
                const double at = when(version.value(QStringLiteral("date_published")));
                if (row == round->rows.constEnd() || now() - at > kNews)
                    continue;
                const double created = row->second.hit.value(QStringLiteral("created")).toDouble();
                round->found.append({ row->first, row->second.hit, version.value(QStringLiteral("version_number")).toString(), at, now() - created < kNews && at - created < 2 * kDayMs });
            }
            if (--round->left == 0)
                take(round);
        });
    }
}

void CreatorsBackend::take(const std::shared_ptr<Round>& round)
{
    m_checking = false;
    // Whoever could not be asked about keeps what was known of them.
    round->found.removeIf([&round](const Release& one) { return round->failed.contains(one.creator); });
    for (const Release& one : std::as_const(m_releases)) {
        if (round->failed.contains(one.creator) && now() - one.when < kNews)
            round->found.append(one);
    }
    m_releases = round->found;
    std::sort(m_releases.begin(), m_releases.end(), [](const Release& a, const Release& b) { return a.when > b.when; });
    m_checked = round->failed.isEmpty() ? now() : now() - kCheckEvery + kCheckAgain;
    QJsonObject told;
    for (auto it = m_all.begin(); it != m_all.end(); ++it) {
        const QString key = it.key();
        if (!it.value().isObject())
            continue;
        if (round->failed.contains(key)) {
            if (m_told.contains(key))
                told.insert(key, m_told.value(key));
            continue;
        }
        // Nothing is said on the first look at somebody's work: all of it was there before they were followed.
        const double before = m_told.value(key).toDouble();
        double newest = before > 0 ? before : now();
        for (const Release& one : std::as_const(m_releases)) {
            if (one.creator != key || before <= 0 || one.when <= before)
                continue;
            newest = std::max(newest, one.when);
            announce(one, it.value().toObject().value(QStringLiteral("name")).toString());
        }
        told.insert(key, newest);
    }
    m_told = told;
    saveReleases();
    m_store->liveChanged();
    m_revision++;
    emit changed();
}

// A project that did not exist before is worth a dot on the bell. A new version of one is only listed:
// some of them bring one out every other day, and what is installed has its own row for updates.
void CreatorsBackend::announce(const Release& release, const QString& name) const
{
    const QString id = release.hit.value(QStringLiteral("id")).toString();
    const QString title = release.hit.value(QStringLiteral("title")).toString();
    Notices::Notice n;
    n.key = QStringLiteral("creator.") + id;
    n.stamp = QString::number(static_cast<qint64>(release.when));
    n.act = Notices::Act::See;
    n.weight = release.fresh ? Notices::Weight::Soon : Notices::Weight::Quiet;
    n.title = release.fresh ? tr("%1 made something new: %2").arg(name, title) : tr("%1 has a new version").arg(title);
    n.detail = release.fresh ? release.hit.value(QStringLiteral("summary")).toString() : release.version.isEmpty() ? name : tr("%1, from %2").arg(release.version, name);
    n.image = release.hit.value(QStringLiteral("icon")).toString();
    n.button = tr("Show");
    n.page = QStringLiteral("discover");
    n.args = { { "projectId", id }, { "type", release.hit.value(QStringLiteral("type")) } };
    n.fold = QStringLiteral("creators");
    n.folded = tr("%1 releases from creators you follow");
    // Opens in the list itself: each line then leads to its own release.
    n.at = static_cast<qint64>(release.when);
    n.until = static_cast<qint64>(release.when + kNews);
    NoticeCentre::tell(n);
}

// ---- one creator's page ----

void CreatorsBackend::showPage(const QString& state)
{
    m_page.insert(QStringLiteral("state"), state);
    emit pageChanged();
}

void CreatorsBackend::retry()
{
    // open() starts the page afresh, so it is given its own copy.
    const QVariantMap again{ { "key", m_page.value(QStringLiteral("key")) }, { "name", m_page.value(QStringLiteral("name")) }, { "face", m_page.value(QStringLiteral("face")) } };
    open(again);
}

void CreatorsBackend::open(const QVariantMap& creator)
{
    const QString key = creator.value(QStringLiteral("key")).toString();
    if (key.isEmpty())
        return;
    // Back to the one that was just open: it is still here.
    if (m_page.value(QStringLiteral("key")).toString() == key && m_page.value(QStringLiteral("state")).toString() == QLatin1String("ready"))
        return;
    const int round = ++m_pageRound;
    m_page = { { "key", key }, { "name", creator.value(QStringLiteral("name")) }, { "face", creator.value(QStringLiteral("face")).toString() }, { "about", "" }, { "group", key.startsWith(kGroup) },
               { "site", key.startsWith(kFlame) ? "curseforge" : "modrinth" }, { "items", QVariantList() } };
    showPage(QStringLiteral("loading"));

    const auto problem = [this](const Discovery::Reply& reply) { showPage(reply.problem == QLatin1String("offline") ? QStringLiteral("offline") : reply.status == 404 ? QStringLiteral("gone") : QStringLiteral("failed")); };
    // They may have changed their name or picture since they were followed.
    const auto known = [this, key](const QString& name, const QString& face) {
        m_page.insert(QStringLiteral("name"), name);
        m_page.insert(QStringLiteral("face"), face);
        QJsonObject kept = m_all.value(key).toObject();
        if (kept.isEmpty() || (kept.value(QStringLiteral("name")).toString() == name && kept.value(QStringLiteral("face")).toString() == face))
            return;
        kept.insert(QStringLiteral("name"), name);
        kept.insert(QStringLiteral("face"), face);
        set(key, kept);
    };
    const auto fill = [this](QList<Row> rows, int total) {
        // The best known first: that is who they are to most people.
        std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.hit.value(QStringLiteral("downloads")).toDouble() > b.hit.value(QStringLiteral("downloads")).toDouble(); });
        QVariantList items;
        for (const Row& row : std::as_const(rows)) {
            m_discover->know(row.hit);
            items.append(QVariantMap{ { "hit", row.hit }, { "why", tr("Updated %1").arg(onDay(row.when)) } });
        }
        m_page.insert(QStringLiteral("total"), qMax(total, static_cast<int>(items.size())));
        m_page.insert(QStringLiteral("items"), items);
        showPage(QStringLiteral("ready"));
    };
    // The best known, and where that is not everything the latest too, so both orders tell the truth.
    const auto work = [this, round, problem, fill](bool flame, const std::function<QUrl(bool latest)>& address, int total, std::function<void(const QByteArray&)> first) {
        const auto rowsOf = [flame](const QByteArray& body) { return flame ? flameRows(body) : modrinthRows(body); };
        const QUrl latest = address(true);
        Discovery::fetchKept(this, address(false), [this, round, problem, fill, rowsOf, latest, flame, total, first = std::move(first)](const Discovery::Reply& answer) {
            if (round != m_pageRound)
                return;
            if (!answer.ok) {
                problem(answer);
                return;
            }
            if (first)
                first(answer.body);
            const QList<Row> best = rowsOf(answer.body);
            const int all = qMax(total, totalOf(answer.body, flame));
            fill(best, all);
            if (all <= best.size())
                return;
            Discovery::fetchKept(this, latest, [this, round, fill, rowsOf, best, all](const Discovery::Reply& more) {
                if (round != m_pageRound || !more.ok)
                    return;
                QList<Row> rows = best;
                QSet<QString> there;
                for (const Row& row : best)
                    there.insert(row.hit.value(QStringLiteral("id")).toString());
                for (const Row& row : rowsOf(more.body)) {
                    if (!there.contains(row.hit.value(QStringLiteral("id")).toString()))
                        rows.append(row);
                }
                if (rows.size() > best.size())
                    fill(rows, all);
            });
        });
    };
    if (key.startsWith(kFlame)) {
        const QString author = key.mid(kFlame.size());
        work(true, [author](bool latest) { return flameWork(author, latest); }, 0, [known, author](const QByteArray& body) {
            const auto [name, face] = flameMaker(body, author);
            if (!name.isEmpty())
                known(name, face);
        });
        return;
    }
    const bool group = key.startsWith(kGroup);
    const QString id = key.mid(group ? kGroup.size() : kUser.size());
    Discovery::fetchKept(this, modrinth3((group ? QStringLiteral("/organization/") : QStringLiteral("/user/")) + id), [this, round, group, id, known, work, problem, fill](const Discovery::Reply& reply) {
        if (round != m_pageRound)
            return;
        if (!reply.ok) {
            problem(reply);
            return;
        }
        const QJsonObject who = QJsonDocument::fromJson(reply.body).object();
        const QString name = who.value(group ? QStringLiteral("name") : QStringLiteral("username")).toString();
        const QString face = who.value(group ? QStringLiteral("icon_url") : QStringLiteral("avatar_url")).toString();
        known(name, Discovery::imageUrl(face));
        m_page.insert(QStringLiteral("about"), who.value(group ? QStringLiteral("description") : QStringLiteral("bio")).toString());
        emit pageChanged();
        const auto ask = [work](const QStringList& any, int total) {
            work(false, [any](bool latest) { return search(any, latest ? QStringLiteral("updated") : QStringLiteral("downloads"), 100); }, total, {});
        };
        if (!group) {
            ask({ QStringLiteral("author:") + name }, 0);
            return;
        }
        Discovery::fetchKept(this, modrinth3(QStringLiteral("/organization/%1/projects").arg(id)), [this, round, ask, problem, fill](const Discovery::Reply& answer) {
            if (round != m_pageRound)
                return;
            if (!answer.ok) {
                problem(answer);
                return;
            }
            QStringList ids;
            for (const QJsonValue& project : QJsonDocument::fromJson(answer.body).array())
                ids.append(QStringLiteral("project_id:") + project.toObject().value(QStringLiteral("id")).toString());
            if (ids.isEmpty())
                fill({}, 0);
            else
                ask(ids.mid(0, 100), static_cast<int>(ids.size()));
        });
    });
}

}  // namespace Portal
