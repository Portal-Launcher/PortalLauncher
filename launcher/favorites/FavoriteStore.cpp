// SPDX-License-Identifier: GPL-3.0-only
#include "FavoriteStore.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QUuid>

#include <algorithm>

#include "discover/DiscoverMatch.h"

namespace Favorites {

namespace {

const QSet<QString>& entryKeys()
{
    static const QSet<QString> keys = { "id",    "twin",    "title",       "author",   "summary",      "type",  "slug",    "icon",
                                        "iconFile", "gameVersions", "loaders", "formerTitles", "lists", "added", "checked", "gone", "land" };
    return keys;
}

QJsonObject leftovers(const QJsonObject& object, const QSet<QString>& known)
{
    QJsonObject out;
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (!known.contains(it.key()))
            out.insert(it.key(), it.value());
    }
    return out;
}

QStringList strings(const QJsonValue& value)
{
    QStringList out;
    for (const QJsonValue& v : value.toArray()) {
        const QString s = v.toString();
        if (!s.isEmpty() && !out.contains(s))
            out.append(s);
    }
    return out;
}

bool knownType(const QString& type)
{
    static const QSet<QString> types = { "mod", "modpack", "resourcepack", "shader", "datapack" };
    return types.contains(type);
}

QString siteOf(const QString& key)
{
    return Discovery::sourceOfKey(key);
}

// Ids end up in addresses; anything odd in a shared file is not passed on.
bool plainId(const QString& id)
{
    static const QRegularExpression ok(QStringLiteral("^[A-Za-z0-9_-]{1,64}$"));
    return ok.match(id).hasMatch();
}

bool numberId(const QString& id)
{
    static const QRegularExpression ok(QStringLiteral("^[0-9]{1,12}$"));
    return ok.match(id).hasMatch();
}

}  // namespace

// ---- Entry ----

bool Entry::isGone() const
{
    if (!gone.contains(siteOf(id)))
        return false;
    return twin.isEmpty() || gone.contains(siteOf(twin));
}

QString Entry::liveKey() const
{
    if (gone.contains(siteOf(id)) && !twin.isEmpty() && !gone.contains(siteOf(twin)))
        return twin;
    return id;
}

// ---- Store ----

Store::Store(const QString& path) : m_path(path) {}

void Store::clear()
{
    m_entries.clear();
    m_lists.clear();
    m_extra = {};
    reindex();
}

Loaded Store::load()
{
    clear();
    m_setAside.clear();
    m_restoredFrom = 0;
    m_fileFormat = 0;
    QFile file(m_path);
    if (!file.exists()) {
        m_loaded = Loaded::Nothing;
        return m_loaded;
    }
    QByteArray data;
    const bool readable = file.open(QIODevice::ReadOnly);
    if (readable)
        data = file.readAll();
    file.close();
    if (readable && parse(data)) {
        if (m_fileFormat > kFormat) {
            // What this build does not know is written back as it was, but a newer build's
            // file is worth one copy as it stood, in case it meant something by its layout.
            const QString copy = QFileInfo(m_path).dir().filePath(QStringLiteral("portal-favorites.v%1.json").arg(m_fileFormat));
            if (!QFile::exists(copy))
                QFile::copy(m_path, copy);
        }
        m_loaded = Loaded::Ok;
        return m_loaded;
    }

    // Never start over on top of it: the damaged file is moved aside first, under a name
    // nothing writes to, and an older copy is tried.
    const QDir dir = QFileInfo(m_path).dir();
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QString target = dir.filePath(QStringLiteral("portal-favorites.damaged-%1.json").arg(stamp));
    for (int n = 2; QFile::exists(target); n++)
        target = dir.filePath(QStringLiteral("portal-favorites.damaged-%1-%2.json").arg(stamp).arg(n));
    if (QFile::rename(m_path, target) || QFile::copy(m_path, target))
        m_setAside = target;

    const QString previous = m_path + QStringLiteral(".previous");
    QFile older(previous);
    if (older.open(QIODevice::ReadOnly) && parse(older.readAll())) {
        m_restoredFrom = QFileInfo(previous).lastModified().toMSecsSinceEpoch();
        m_loaded = Loaded::Restored;
        return m_loaded;
    }
    clear();
    m_loaded = Loaded::Unreadable;
    return m_loaded;
}

bool Store::parse(const QByteArray& data)
{
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return false;
    const QJsonObject root = doc.object();
    if (root.contains(QStringLiteral("favorites")) && !root.value(QStringLiteral("favorites")).isArray())
        return false;

    QList<Entry> entries;
    QList<List> lists;
    QSet<QString> seen;
    for (const QJsonValue& value : root.value(QStringLiteral("lists")).toArray()) {
        const QJsonObject o = value.toObject();
        List list;
        list.id = o.value(QStringLiteral("id")).toString();
        list.name = o.value(QStringLiteral("name")).toString().trimmed();
        list.created = static_cast<qint64>(o.value(QStringLiteral("created")).toDouble());
        list.extra = leftovers(o, { "id", "name", "created" });
        if (list.id.isEmpty() || list.name.isEmpty() || std::any_of(lists.cbegin(), lists.cend(), [&list](const List& l) { return l.id == list.id; }))
            continue;
        lists.append(list);
    }
    for (const QJsonValue& value : root.value(QStringLiteral("favorites")).toArray()) {
        const QJsonObject o = value.toObject();
        Entry e;
        e.id = o.value(QStringLiteral("id")).toString();
        e.twin = o.value(QStringLiteral("twin")).toString();
        // A favorite is its id; one without is not anything, and a second of the same is the first.
        if (e.id.isEmpty() || seen.contains(e.id) || (!e.twin.isEmpty() && seen.contains(e.twin)))
            continue;
        if (e.twin == e.id || (!e.twin.isEmpty() && siteOf(e.twin) == siteOf(e.id)))
            e.twin.clear();
        e.title = o.value(QStringLiteral("title")).toString();
        e.author = o.value(QStringLiteral("author")).toString();
        e.summary = o.value(QStringLiteral("summary")).toString();
        e.type = o.value(QStringLiteral("type")).toString();
        if (!knownType(e.type))
            e.type = QStringLiteral("mod");
        e.slug = o.value(QStringLiteral("slug")).toString();
        e.icon = o.value(QStringLiteral("icon")).toString();
        e.iconFile = o.value(QStringLiteral("iconFile")).toString();
        e.gameVersions = strings(o.value(QStringLiteral("gameVersions")));
        e.loaders = strings(o.value(QStringLiteral("loaders")));
        e.formerTitles = strings(o.value(QStringLiteral("formerTitles")));
        for (const QString& id : strings(o.value(QStringLiteral("lists")))) {
            if (std::any_of(lists.cbegin(), lists.cend(), [&id](const List& l) { return l.id == id; }))
                e.lists.append(id);
        }
        e.land = o.value(QStringLiteral("land")).toBool();
        e.added = static_cast<qint64>(o.value(QStringLiteral("added")).toDouble());
        e.checked = static_cast<qint64>(o.value(QStringLiteral("checked")).toDouble());
        const QJsonObject gone = o.value(QStringLiteral("gone")).toObject();
        for (auto it = gone.begin(); it != gone.end(); ++it) {
            if (it.key() == QLatin1String("modrinth") || it.key() == QLatin1String("curseforge"))
                e.gone.insert(it.key(), static_cast<qint64>(it.value().toDouble()));
        }
        e.extra = leftovers(o, entryKeys());
        seen.insert(e.id);
        if (!e.twin.isEmpty())
            seen.insert(e.twin);
        entries.append(e);
    }
    m_entries = entries;
    m_lists = lists;
    m_fileFormat = root.value(QStringLiteral("version")).toInt(0);
    m_extra = leftovers(root, { "version", "favorites", "lists" });
    reindex();
    return true;
}

QByteArray Store::serialize() const
{
    QJsonArray lists;
    for (const List& list : m_lists) {
        QJsonObject o = list.extra;
        o.insert(QStringLiteral("id"), list.id);
        o.insert(QStringLiteral("name"), list.name);
        o.insert(QStringLiteral("created"), static_cast<double>(list.created));
        lists.append(o);
    }
    QJsonArray favorites;
    for (const Entry& e : m_entries) {
        QJsonObject o = e.extra;
        o.insert(QStringLiteral("id"), e.id);
        if (!e.twin.isEmpty())
            o.insert(QStringLiteral("twin"), e.twin);
        o.insert(QStringLiteral("title"), e.title);
        o.insert(QStringLiteral("author"), e.author);
        o.insert(QStringLiteral("summary"), e.summary);
        o.insert(QStringLiteral("type"), e.type);
        if (!e.slug.isEmpty())
            o.insert(QStringLiteral("slug"), e.slug);
        if (!e.icon.isEmpty())
            o.insert(QStringLiteral("icon"), e.icon);
        if (!e.iconFile.isEmpty())
            o.insert(QStringLiteral("iconFile"), e.iconFile);
        o.insert(QStringLiteral("gameVersions"), QJsonArray::fromStringList(e.gameVersions));
        o.insert(QStringLiteral("loaders"), QJsonArray::fromStringList(e.loaders));
        if (!e.formerTitles.isEmpty())
            o.insert(QStringLiteral("formerTitles"), QJsonArray::fromStringList(e.formerTitles));
        if (!e.lists.isEmpty())
            o.insert(QStringLiteral("lists"), QJsonArray::fromStringList(e.lists));
        if (e.land)
            o.insert(QStringLiteral("land"), true);
        o.insert(QStringLiteral("added"), static_cast<double>(e.added));
        if (e.checked > 0)
            o.insert(QStringLiteral("checked"), static_cast<double>(e.checked));
        if (!e.gone.isEmpty()) {
            QJsonObject gone;
            for (auto it = e.gone.constBegin(); it != e.gone.constEnd(); ++it)
                gone.insert(it.key(), static_cast<double>(it.value()));
            o.insert(QStringLiteral("gone"), gone);
        }
        favorites.append(o);
    }
    QJsonObject root = m_extra;
    root.insert(QStringLiteral("version"), kFormat);
    root.insert(QStringLiteral("lists"), lists);
    root.insert(QStringLiteral("favorites"), favorites);
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

bool Store::write(const QString& path, const QByteArray& data, QString* error)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        if (error)
            *error = QStringLiteral("The folder could not be made");
        return false;
    }
    // The file being replaced is the last one known to be whole; it is what a damaged file falls back to.
    if (QFile::exists(path)) {
        const QString previous = path + QStringLiteral(".previous");
        QFile::remove(previous);
        QFile::copy(path, previous);
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        if (error)
            *error = file.errorString();
        return false;
    }
    return true;
}

void Store::reindex()
{
    m_byKey.clear();
    for (int i = 0; i < m_entries.size(); i++) {
        m_byKey.insert(m_entries.at(i).id, i);
        if (!m_entries.at(i).twin.isEmpty())
            m_byKey.insert(m_entries.at(i).twin, i);
    }
}

int Store::indexOf(const QString& key) const
{
    return key.isEmpty() ? -1 : m_byKey.value(key, -1);
}

const Entry* Store::find(const QString& key) const
{
    const int at = indexOf(key);
    return at < 0 ? nullptr : &m_entries.at(at);
}

Entry* Store::findMutable(const QString& key)
{
    const int at = indexOf(key);
    return at < 0 ? nullptr : &m_entries[at];
}

bool Store::add(const Entry& entry, int at)
{
    if (entry.id.isEmpty() || indexOf(entry.id) >= 0 || indexOf(entry.twin) >= 0)
        return false;
    Entry e = entry;
    e.lists.erase(std::remove_if(e.lists.begin(), e.lists.end(), [this](const QString& id) { return listIndex(id) < 0; }), e.lists.end());
    m_entries.insert(std::clamp(at, 0, static_cast<int>(m_entries.size())), e);
    reindex();
    return true;
}

bool Store::remove(const QString& key, Entry* removed, int* at)
{
    const int index = indexOf(key);
    if (index < 0)
        return false;
    if (removed)
        *removed = m_entries.at(index);
    if (at)
        *at = index;
    m_entries.removeAt(index);
    reindex();
    return true;
}

bool Store::setTwin(const QString& key, const QString& twin)
{
    Entry* e = findMutable(key);
    if (!e || twin.isEmpty() || !e->twin.isEmpty() || indexOf(twin) >= 0 || siteOf(twin) == siteOf(e->id))
        return false;
    e->twin = twin;
    reindex();
    return true;
}

const List* Store::list(const QString& id) const
{
    const int at = listIndex(id);
    return at < 0 ? nullptr : &m_lists.at(at);
}

int Store::listIndex(const QString& id) const
{
    for (int i = 0; i < m_lists.size(); i++) {
        if (m_lists.at(i).id == id)
            return i;
    }
    return -1;
}

const List* Store::listNamed(const QString& name) const
{
    for (const List& l : m_lists) {
        if (l.name.compare(name.trimmed(), Qt::CaseInsensitive) == 0)
            return &l;
    }
    return nullptr;
}

QString Store::freeListName(const QString& wanted, const QString& except) const
{
    const QString base = wanted.trimmed().left(60);
    auto taken = [this, &except](const QString& name) {
        return std::any_of(m_lists.cbegin(), m_lists.cend(), [&](const List& l) { return l.id != except && l.name.compare(name, Qt::CaseInsensitive) == 0; });
    };
    if (!taken(base))
        return base;
    for (int n = 2;; n++) {
        const QString next = QStringLiteral("%1 (%2)").arg(base).arg(n);
        if (!taken(next))
            return next;
    }
}

QString Store::addList(const QString& name, qint64 now)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return {};
    List list;
    list.id = QStringLiteral("l-") + QUuid::createUuid().toString(QUuid::Id128).left(10);
    list.name = freeListName(trimmed);
    list.created = now;
    m_lists.append(list);
    return list.id;
}

bool Store::renameList(const QString& id, const QString& name)
{
    const int at = listIndex(id);
    const QString trimmed = name.trimmed();
    if (at < 0 || trimmed.isEmpty())
        return false;
    const QString next = freeListName(trimmed, id);
    if (m_lists.at(at).name == next)
        return false;
    m_lists[at].name = next;
    return true;
}

QStringList Store::removeList(const QString& id, List* removed, int* at)
{
    const int index = listIndex(id);
    if (index < 0)
        return {};
    if (removed)
        *removed = m_lists.at(index);
    if (at)
        *at = index;
    m_lists.removeAt(index);
    QStringList members;
    for (Entry& e : m_entries) {
        if (e.lists.removeAll(id) > 0)
            members.append(e.id);
    }
    return members;
}

void Store::restoreList(const List& list, int at, const QStringList& members)
{
    if (listIndex(list.id) >= 0)
        return;
    m_lists.insert(std::clamp(at, 0, static_cast<int>(m_lists.size())), list);
    for (const QString& key : members) {
        if (Entry* e = findMutable(key); e && !e->lists.contains(list.id))
            e->lists.append(list.id);
    }
}

bool Store::setInList(const QString& key, const QString& listId, bool on)
{
    Entry* e = findMutable(key);
    if (!e || listIndex(listId) < 0 || e->lists.contains(listId) == on)
        return false;
    if (on)
        e->lists.append(listId);
    else
        e->lists.removeAll(listId);
    return true;
}

int Store::countIn(const QString& listId) const
{
    return static_cast<int>(std::count_if(m_entries.cbegin(), m_entries.cend(), [&listId](const Entry& e) { return e.lists.contains(listId); }));
}

// ---- matching ----

bool sameProject(const QVariantMap& a, const QVariantMap& b)
{
    const QString idA = a.value(QStringLiteral("id")).toString();
    const QString idB = b.value(QStringLiteral("id")).toString();
    if (idA.isEmpty() || idB.isEmpty() || siteOf(idA) == siteOf(idB))
        return false;
    const QString typeA = a.value(QStringLiteral("type")).toString();
    if (typeA.isEmpty() || typeA != b.value(QStringLiteral("type")).toString())
        return false;
    const QString nameA = Discovery::normalisedName(a.value(QStringLiteral("title")).toString());
    if (nameA.isEmpty() || nameA != Discovery::normalisedName(b.value(QStringLiteral("title")).toString()))
        return false;
    const QString slugA = a.value(QStringLiteral("slug")).toString().toLower();
    if (!slugA.isEmpty() && slugA == b.value(QStringLiteral("slug")).toString().toLower())
        return true;
    const QString authorA = Discovery::normalisedName(a.value(QStringLiteral("author")).toString());
    return !authorA.isEmpty() && authorA == Discovery::normalisedName(b.value(QStringLiteral("author")).toString());
}

QVariantMap asHit(const Entry& e)
{
    const QString key = e.liveKey();
    const QString other = key == e.id ? e.twin : e.id;
    return {
        { "id", key },
        { "source", siteOf(key) },
        { "alsoOn", other.isEmpty() ? QString() : siteOf(other) },
        { "alsoId", other },
        { "title", e.title },
        { "author", e.author },
        { "summary", e.summary },
        { "type", e.type },
        { "slug", e.slug },
        { "icon", e.icon },
        { "cover", QString() },
        { "gameVersions", e.gameVersions },
        { "loaders", e.loaders },
        { "categories", QStringList() },
        { "land", e.land },
        { "downloads", 0 },
        { "weekly", -1 },
        { "follows", -1 },
        { "updated", 0 },
        { "created", 0 },
        { "latestVersion", QString() },
        { "modCount", 0 },
    };
}

Entry fromHit(const QVariantMap& hit, qint64 now)
{
    Entry e;
    e.id = hit.value(QStringLiteral("id")).toString();
    e.title = hit.value(QStringLiteral("title")).toString();
    e.author = hit.value(QStringLiteral("author")).toString();
    e.summary = hit.value(QStringLiteral("summary")).toString();
    e.type = hit.value(QStringLiteral("type")).toString();
    if (!knownType(e.type))
        e.type = QStringLiteral("mod");
    e.slug = hit.value(QStringLiteral("slug")).toString();
    e.icon = hit.value(QStringLiteral("icon")).toString();
    e.gameVersions = hit.value(QStringLiteral("gameVersions")).toStringList();
    e.loaders = hit.value(QStringLiteral("loaders")).toStringList();
    e.land = hit.value(QStringLiteral("land")).toBool();
    e.added = now;
    return e;
}

bool absorb(Entry& e, const QVariantMap& hit, qint64 now)
{
    const Entry before = e;
    const QString title = hit.value(QStringLiteral("title")).toString().trimmed();
    if (!title.isEmpty() && title != e.title) {
        // Renamed on the site: the old name keeps finding it.
        if (!e.title.isEmpty() && !e.formerTitles.contains(e.title))
            e.formerTitles.append(e.title);
        e.formerTitles.removeAll(title);
        e.title = title;
    }
    auto take = [&hit](const char* key, QString& into) {
        const QString value = hit.value(QLatin1String(key)).toString();
        if (!value.isEmpty())
            into = value;
    };
    take("author", e.author);
    take("summary", e.summary);
    take("slug", e.slug);
    take("icon", e.icon);
    const QString type = hit.value(QStringLiteral("type")).toString();
    if (knownType(type))
        e.type = type;
    const QStringList games = hit.value(QStringLiteral("gameVersions")).toStringList();
    if (!games.isEmpty())
        e.gameVersions = games;
    const QStringList loaders = hit.value(QStringLiteral("loaders")).toStringList();
    if (!loaders.isEmpty() || !games.isEmpty())
        e.loaders = loaders;
    if (hit.contains(QStringLiteral("land")))
        e.land = hit.value(QStringLiteral("land")).toBool();
    e.gone.remove(siteOf(hit.value(QStringLiteral("id")).toString()));
    const bool shown = e.title != before.title || e.author != before.author || e.summary != before.summary || e.icon != before.icon ||
                       e.gameVersions != before.gameVersions || e.loaders != before.loaders || e.gone != before.gone || e.type != before.type;
    e.checked = now;
    return shown;
}

bool matches(const Entry& e, const QString& query)
{
    const QStringList words = query.toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (words.isEmpty())
        return true;
    const QString hay = (e.title + QLatin1Char(' ') + e.formerTitles.join(QLatin1Char(' ')) + QLatin1Char(' ') + e.author + QLatin1Char(' ') + e.summary).toLower();
    return std::all_of(words.cbegin(), words.cend(), [&hay](const QString& w) { return hay.contains(w); });
}

int nameScore(const Entry& e, const QString& query)
{
    int best = Discovery::titleMatch(e.title, query);
    for (const QString& former : e.formerTitles)
        best = std::max(best, Discovery::titleMatch(former, query) - 10);
    if (best == 0) {
        // "sodium extra" still finds "Sodium Extra" through its words in another order.
        const QString hay = (e.title + QLatin1Char(' ') + e.formerTitles.join(QLatin1Char(' '))).toLower();
        const QStringList words = query.toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (!words.isEmpty() && std::all_of(words.cbegin(), words.cend(), [&hay](const QString& w) { return w.size() >= 2 && hay.contains(w); }))
            best = 20;
    }
    return std::max(0, best);
}

// ---- a list as a file ----

QByteArray exportFile(const QString& name, const QList<Entry>& entries, qint64 now)
{
    QJsonArray items;
    for (const Entry& e : entries) {
        QJsonObject o;
        o.insert(QStringLiteral("title"), e.title);
        if (!e.author.isEmpty())
            o.insert(QStringLiteral("author"), e.author);
        o.insert(QStringLiteral("type"), e.type);
        if (!e.summary.isEmpty())
            o.insert(QStringLiteral("summary"), e.summary);
        if (!e.slug.isEmpty())
            o.insert(QStringLiteral("slug"), e.slug);
        for (const QString& key : { e.id, e.twin }) {
            if (key.isEmpty())
                continue;
            if (siteOf(key) == QLatin1String("curseforge"))
                o.insert(QStringLiteral("curseforge"), Discovery::rawIdOfKey(key));
            else
                o.insert(QStringLiteral("modrinth"), key);
        }
        items.append(o);
    }
    QJsonObject root;
    root.insert(QStringLiteral("kind"), QStringLiteral("portal-favorites"));
    root.insert(QStringLiteral("version"), kFormat);
    root.insert(QStringLiteral("name"), name);
    root.insert(QStringLiteral("exported"), QDateTime::fromMSecsSinceEpoch(now).toUTC().toString(Qt::ISODate));
    root.insert(QStringLiteral("items"), items);
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

Import readImport(const QByteArray& data)
{
    Import out;
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &error);
    const QJsonObject root = doc.object();
    if (error.error != QJsonParseError::NoError || !doc.isObject() || root.value(QStringLiteral("kind")).toString() != QLatin1String("portal-favorites")) {
        out.error = QStringLiteral("notList");
        return out;
    }
    out.name = root.value(QStringLiteral("name")).toString().trimmed().left(60);
    QSet<QString> seen;
    for (const QJsonValue& value : root.value(QStringLiteral("items")).toArray()) {
        if (out.items.size() >= 2000)
            break;
        const QJsonObject o = value.toObject();
        Shared item;
        item.title = o.value(QStringLiteral("title")).toString().trimmed().left(200);
        item.author = o.value(QStringLiteral("author")).toString().left(120);
        item.type = o.value(QStringLiteral("type")).toString();
        if (!knownType(item.type))
            item.type = QStringLiteral("mod");
        item.summary = o.value(QStringLiteral("summary")).toString().left(400);
        item.slug = o.value(QStringLiteral("slug")).toString().left(120);
        const QJsonValue cf = o.value(QStringLiteral("curseforge"));
        item.curseforge = cf.isDouble() ? QString::number(static_cast<qint64>(cf.toDouble())) : cf.toString();
        item.modrinth = o.value(QStringLiteral("modrinth")).toString();
        if (!plainId(item.modrinth))
            item.modrinth.clear();
        if (!numberId(item.curseforge))
            item.curseforge.clear();
        const QString key = !item.modrinth.isEmpty() ? item.modrinth : item.curseforge.isEmpty() ? QString() : QStringLiteral("cf:") + item.curseforge;
        if (key.isEmpty() || seen.contains(key)) {
            out.skipped++;
            continue;
        }
        seen.insert(key);
        if (item.title.isEmpty())
            item.title = item.slug.isEmpty() ? key : item.slug;
        out.items.append(item);
    }
    out.ok = true;
    return out;
}

Entry fromShared(const Shared& item, qint64 now)
{
    Entry e;
    e.id = !item.modrinth.isEmpty() ? item.modrinth : Discovery::projectKey(QStringLiteral("curseforge"), item.curseforge);
    if (!item.modrinth.isEmpty() && !item.curseforge.isEmpty())
        e.twin = Discovery::projectKey(QStringLiteral("curseforge"), item.curseforge);
    e.title = item.title;
    e.author = item.author;
    e.summary = item.summary;
    e.type = item.type;
    e.slug = item.slug;
    e.added = now;
    return e;
}

QString exportName(const QString& listName)
{
    QString name;
    for (const QChar c : listName.trimmed()) {
        if (c.unicode() < 32 || QStringLiteral("<>:\"/\\|?*").contains(c))
            continue;
        name.append(c);
    }
    name = name.trimmed().left(80);
    while (name.endsWith(QLatin1Char('.')))
        name.chop(1);
    if (name.isEmpty())
        name = QStringLiteral("Favorites");
    return name + QStringLiteral(".portal-favorites.json");
}

}  // namespace Favorites
