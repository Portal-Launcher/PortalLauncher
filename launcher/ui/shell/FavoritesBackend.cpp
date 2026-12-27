// SPDX-License-Identifier: GPL-3.0-only
#include "FavoritesBackend.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QJSValue>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtConcurrent>

#include <algorithm>

#include "Application.h"
#include "DesktopServices.h"
#include "DiscoverBackend.h"
#include "DiscoverImageProvider.h"
#include "FileSystem.h"
#include "InstanceContent.h"
#include "InstanceItem.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "ShellWindow.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverMatch.h"
#include "discover/DiscoverParse.h"
#include "discover/DiscoverQuery.h"
#include "net/Online.h"

#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

namespace {

// What the sites said is good for a while; the list is opened far more often than projects change.
constexpr qint64 kFreshFor = 6LL * 60 * 60 * 1000;

// Iris on Modrinth, which is what shaders need to show.
const QString kIris = QStringLiteral("YL57xq9U");

bool scripted()
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested();
#else
    return false;
#endif
}

QString iconFolder()
{
    return FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("portal-favorites-icons"));
}

QUrl apiUrl(const QString& text)
{
    return QUrl::fromEncoded(text.toUtf8());
}

QString idList(const QStringList& ids)
{
    QJsonArray array;
    for (const QString& id : ids)
        array.append(id);
    return QString::fromLatin1(QUrl::toPercentEncoding(QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact))));
}

// Modrinth files data packs under "mod" with "datapack" as the only loader.
QString modrinthType(const QJsonObject& project)
{
    const QString type = project.value(QStringLiteral("project_type")).toString();
    if (type == QLatin1String("mod")) {
        const QJsonArray loaders = project.value(QStringLiteral("loaders")).toArray();
        if (loaders.size() == 1 && loaders.first().toString() == QLatin1String("datapack"))
            return QStringLiteral("datapack");
    }
    return Discovery::knownType(type) ? type : QStringLiteral("mod");
}

QString kindOfContent(const QString& kind)
{
    if (kind == QLatin1String("shaderpack"))
        return QStringLiteral("shader");
    return kind;
}

int stateRank(const QString& state)
{
    if (state == QLatin1String("available") || state == QLatin1String("unknown"))
        return 0;
    if (state == QLatin1String("update"))
        return 1;
    if (state == QLatin1String("installed"))
        return 2;
    if (state == QLatin1String("incompatible"))
        return 3;
    return 4;
}

QVariantMap savedOf(const Favorites::Entry& e, const QString& key)
{
    return { { "id", key }, { "type", e.type }, { "title", e.title }, { "slug", e.slug }, { "author", e.author } };
}

}  // namespace

// ---- the model ----

FavoritesModel::FavoritesModel(FavoritesBackend* owner) : QAbstractListModel(owner), m_owner(owner)
{
    m_later.setSingleShot(true);
    m_later.setInterval(0);
    connect(&m_later, &QTimer::timeout, this, &FavoritesModel::rebuild);
}

int FavoritesModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_keys.size());
}

QHash<int, QByteArray> FavoritesModel::roleNames() const
{
    return { { KeyRole, "key" },       { TitleRole, "title" }, { AuthorRole, "author" }, { SummaryRole, "summary" },
             { TypeRole, "type" },     { IconRole, "icon" },   { GoneRole, "gone" },     { ListsRole, "lists" },
             { AddedRole, "added" },   { KnownRole, "known" }, { FormerRole, "former" } };
}

QVariant FavoritesModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= m_keys.size())
        return {};
    const Favorites::Entry* e = m_owner->store().find(m_keys.at(index.row()));
    if (!e)
        return {};
    switch (role) {
        case KeyRole:
            return e->id;
        case TitleRole:
            return e->title;
        case AuthorRole:
            return e->author;
        case SummaryRole:
            return e->summary;
        case TypeRole:
            return e->type;
        case IconRole:
            return m_owner->iconFor(*e);
        case GoneRole:
            return e->isGone();
        case ListsRole:
            return e->lists;
        case AddedRole:
            return static_cast<double>(e->added);
        case KnownRole:
            return e->known();
        case FormerRole: {
            // The old name it was found by, when the search found it there and not in the new one.
            if (m_query.isEmpty() || e->title.contains(m_query, Qt::CaseInsensitive))
                return QString();
            for (const QString& former : e->formerTitles) {
                if (former.contains(m_query, Qt::CaseInsensitive))
                    return former;
            }
            return QString();
        }
        default:
            return {};
    }
}

QString FavoritesModel::keyAt(int row) const
{
    return row >= 0 && row < m_keys.size() ? m_keys.at(row) : QString();
}

int FavoritesModel::rowOf(const QString& key) const
{
    return static_cast<int>(m_keys.indexOf(key));
}

void FavoritesModel::reshape()
{
    emit shapeChanged();
    m_later.start();
}

void FavoritesModel::setQuery(const QString& query)
{
    if (m_query == query.trimmed())
        return;
    m_query = query.trimmed();
    reshape();
}

void FavoritesModel::setKind(const QString& kind)
{
    if (m_kind == kind)
        return;
    m_kind = kind;
    reshape();
}

void FavoritesModel::setListId(const QString& id)
{
    if (m_listId == id)
        return;
    m_listId = id;
    reshape();
}

void FavoritesModel::setSort(const QString& sort)
{
    if (m_sort == sort)
        return;
    m_sort = sort;
    reshape();
}

void FavoritesModel::setInstanceId(const QString& id)
{
    if (m_instanceId == id)
        return;
    m_instanceId = id;
    reshape();
}

void FavoritesModel::setHideInstalled(bool on)
{
    if (m_hideInstalled == on)
        return;
    m_hideInstalled = on;
    reshape();
}

void FavoritesModel::rebuild()
{
    m_later.stop();
    struct Row {
        const Favorites::Entry* entry;
        QString state;
    };
    QList<Row> rows;
    int hidden = 0;
    const bool aimed = !m_instanceId.isEmpty();
    for (const Favorites::Entry& e : m_owner->store().entries()) {
        if (m_kind == QLatin1String("gone") ? !e.isGone() : m_kind != QLatin1String("all") && !m_kind.isEmpty() && e.type != m_kind)
            continue;
        if (!m_listId.isEmpty() && !e.lists.contains(m_listId))
            continue;
        if (!Favorites::matches(e, m_query))
            continue;
        QString state;
        if (aimed && (m_hideInstalled || m_sort == QLatin1String("fit")))
            state = m_owner->stateFor(e.id, m_instanceId);
        if (m_hideInstalled && aimed && (state == QLatin1String("installed") || state == QLatin1String("update"))) {
            hidden++;
            continue;
        }
        rows.append({ &e, state });
    }
    if (m_sort == QLatin1String("name")) {
        std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.entry->title.localeAwareCompare(b.entry->title) < 0; });
    } else if (m_sort == QLatin1String("fit") && aimed) {
        std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
            const int ra = stateRank(a.state);
            const int rb = stateRank(b.state);
            return ra != rb ? ra < rb : a.entry->added > b.entry->added;
        });
    } else {
        std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.entry->added > b.entry->added; });
    }
    QStringList next;
    next.reserve(rows.size());
    for (const Row& r : std::as_const(rows))
        next.append(r.entry->id);

    const int oldCount = static_cast<int>(m_keys.size());
    const bool countMoved = next.size() != m_keys.size() || hidden != m_hidden;
    m_hidden = hidden;
    if (next != m_keys) {
        // Only the middle that differs is replaced, so starring or removing one keeps the rest of the
        // list (and the scroll and the keyboard's place in it) where they were.
        const int shorter = static_cast<int>(std::min(next.size(), m_keys.size()));
        int head = 0;
        while (head < shorter && next.at(head) == m_keys.at(head))
            head++;
        int tail = 0;
        while (tail < shorter - head && next.at(next.size() - 1 - tail) == m_keys.at(m_keys.size() - 1 - tail))
            tail++;
        const int gone = oldCount - head - tail;
        const int come = static_cast<int>(next.size()) - head - tail;
        if (gone > 0) {
            beginRemoveRows(QModelIndex(), head, head + gone - 1);
            m_keys.remove(head, gone);
            endRemoveRows();
        }
        if (come > 0) {
            beginInsertRows(QModelIndex(), head, head + come - 1);
            for (int i = 0; i < come; i++)
                m_keys.insert(head + i, next.at(head + i));
            endInsertRows();
        }
    }
    if (!m_keys.isEmpty())
        emit dataChanged(index(0), index(static_cast<int>(m_keys.size()) - 1));
    if (countMoved)
        emit countChanged();
}

// ---- the backend ----

FavoritesBackend::FavoritesBackend(Library* library, App* app, QObject* parent)
    : QObject(parent), m_library(library), m_app(app), m_store(storePath())
{
    m_store.load();
    // A copy of an icon that was cleaned away is asked for again rather than drawn blank.
    for (const Favorites::Entry& e : m_store.entries()) {
        if (!e.iconFile.isEmpty() && !QFileInfo::exists(e.iconFile))
            m_store.findMutable(e.id)->iconFile.clear();
    }
    m_model = new FavoritesModel(this);
    m_model->rebuild();

    connect(Net::Online::get(), &Net::Online::cameBack, this, [this] {
        if (m_refreshState == QLatin1String("offline"))
            refresh(true);
    });

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(300);
    connect(&m_saveTimer, &QTimer::timeout, this, &FavoritesBackend::writeNow);

    connect(m_app, &App::toastActionTriggered, this, [this](const QString& key) {
        if (key.startsWith(QLatin1String("favorites.undo:")))
            undoRemove(key);
        else if (key == QLatin1String("favorites.removeGone"))
            removeGone();
        else if (key == QLatin1String("favorites.open"))
            emit m_app->navigateRequested(QStringLiteral("discover"), { { "type", QStringLiteral("favorites") } });
    });
}

FavoritesBackend::~FavoritesBackend()
{
    if (m_writing)
        m_writing->waitForFinished();
    if (m_dirty)
        Favorites::Store::write(m_store.path(), m_store.serialize());
}

FavoritesBackend* FavoritesBackend::of(Window* window)
{
    if (!window || !window->library() || !window->app())
        return nullptr;
    if (auto* there = window->findChild<FavoritesBackend*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new FavoritesBackend(window->library(), window->app(), window);
}

QString FavoritesBackend::storePath()
{
    return FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("portal-favorites.json"));
}

QObject* FavoritesBackend::model() const
{
    return m_model;
}

qint64 FavoritesBackend::now() const
{
    return m_clock > 0 ? m_clock : QDateTime::currentMSecsSinceEpoch();
}

Discover* FavoritesBackend::discover()
{
    Discover* d = Discover::active() ? Discover::active() : Discover::ensure(m_library, m_app, parent());
    if (d && d != m_hooked) {
        m_hooked = d;
        // What fits and what is installed moves with Discover's own picture of the instances.
        connect(d, &Discover::revisionChanged, m_model, [this] {
            if (!m_model->instanceId().isEmpty() && (m_model->hideInstalled() || m_model->sort() == QLatin1String("fit")))
                m_model->rebuild();
        });
    }
    return d;
}

QVariantList FavoritesBackend::lists() const
{
    QVariantList out;
    for (const Favorites::List& l : m_store.lists())
        out.append(QVariantMap{ { "id", l.id }, { "name", l.name }, { "count", m_store.countIn(l.id) } });
    return out;
}

QVariantMap FavoritesBackend::kindCounts() const
{
    QVariantMap out{ { "all", m_store.count() }, { "mod", 0 }, { "resourcepack", 0 }, { "shader", 0 }, { "datapack", 0 }, { "modpack", 0 }, { "gone", 0 } };
    for (const Favorites::Entry& e : m_store.entries()) {
        out[e.type] = out.value(e.type).toInt() + 1;
        if (e.isGone())
            out[QStringLiteral("gone")] = out.value(QStringLiteral("gone")).toInt() + 1;
    }
    return out;
}

QString FavoritesBackend::fileState() const
{
    switch (m_store.loaded()) {
        case Favorites::Loaded::Restored:
            return QStringLiteral("restored");
        case Favorites::Loaded::Unreadable:
            return QStringLiteral("unreadable");
        default:
            return QStringLiteral("ok");
    }
}

QString FavoritesBackend::iconFor(const Favorites::Entry& e) const
{
    if (!e.iconFile.isEmpty())
        return QUrl::fromLocalFile(e.iconFile).toString();
    return e.icon;
}

// ---- telling what is starred ----

QVariantMap FavoritesBackend::hitOf(const QVariant& what) const
{
    if (what.metaType() == QMetaType::fromType<QJSValue>()) {
        const QVariant plain = what.value<QJSValue>().toVariant();
        if (plain.typeId() == QMetaType::QVariantMap)
            return plain.toMap();
    }
    if (what.typeId() == QMetaType::QVariantMap)
        return what.toMap();
    const QString key = what.toString();
    if (key.isEmpty())
        return {};
    if (Discover* d = Discover::active()) {
        const QVariant known = d->hit(key);
        if (known.typeId() == QMetaType::QVariantMap)
            return known.toMap();
    }
    return { { "id", key } };
}

int FavoritesBackend::matchIndex(const QVariantMap& hit) const
{
    const QString id = hit.value(QStringLiteral("id")).toString();
    if (id.isEmpty())
        return -1;
    const int direct = m_store.indexOf(id);
    if (direct >= 0)
        return direct;
    // The other half of a row Discover folded together: the same favorite only when the two
    // listings are certainly one project, never because their names look alike.
    const QString title = hit.value(QStringLiteral("title")).toString();
    if (title.isEmpty())
        return -1;
    const QString also = hit.value(QStringLiteral("alsoId")).toString();
    const QList<Favorites::Entry>& entries = m_store.entries();
    if (!also.isEmpty()) {
        const int at = m_store.indexOf(also);
        if (at >= 0 && Favorites::sameProject(hit, savedOf(entries.at(at), also)))
            return at;
    }
    // Every star on a page asks this, so the names are boiled down once per change, not per star.
    if (m_namesAt != m_revision || m_byName.isEmpty() != entries.isEmpty()) {
        m_byName.clear();
        for (int i = 0; i < entries.size(); i++) {
            if (entries.at(i).twin.isEmpty())
                m_byName[Discovery::normalisedName(entries.at(i).title)].append(i);
        }
        m_namesAt = m_revision;
    }
    for (const int i : m_byName.value(Discovery::normalisedName(title))) {
        const Favorites::Entry& e = entries.at(i);
        if (Favorites::sameProject(hit, savedOf(e, e.id)))
            return i;
    }
    return -1;
}

bool FavoritesBackend::has(const QVariant& what) const
{
    return matchIndex(hitOf(what)) >= 0;
}

QString FavoritesBackend::keyOf(const QVariant& what) const
{
    const int at = matchIndex(hitOf(what));
    return at < 0 ? QString() : m_store.entries().at(at).id;
}

void FavoritesBackend::toggle(const QVariant& what)
{
    const QString key = keyOf(what);
    if (key.isEmpty())
        add(what);
    else
        remove(key);
}

void FavoritesBackend::add(const QVariant& what)
{
    const QVariantMap hit = hitOf(what);
    const QString id = hit.value(QStringLiteral("id")).toString();
    if (id.isEmpty())
        return;
    const int at = matchIndex(hit);
    if (at >= 0) {
        // Already starred under its other listing: now both are known as one.
        Favorites::Entry* e = m_store.findMutable(m_store.entries().at(at).id);
        if (e && e->id != id && e->twin.isEmpty() && Discovery::sourceOfKey(id) != Discovery::sourceOfKey(e->id) && m_store.setTwin(e->id, id)) {
            tellDiscover(*m_store.find(id));
            touch();
        }
        return;
    }
    Favorites::Entry e = Favorites::fromHit(hit, now());
    const QString also = hit.value(QStringLiteral("alsoId")).toString();
    if (!also.isEmpty() && m_store.indexOf(also) < 0) {
        const QVariant other = discover()->hit(also);
        if (other.typeId() == QMetaType::QVariantMap && Favorites::sameProject(hit, other.toMap()))
            e.twin = also;
    }
    if (!m_store.add(e))
        return;
    tellDiscover(e);
    touch();
    if (!e.known())
        QTimer::singleShot(0, this, [this] { refresh(false); });
    QTimer::singleShot(1500, this, &FavoritesBackend::saveIcons);
}

void FavoritesBackend::remove(const QString& key)
{
    Removed gone;
    if (!m_store.remove(key, &gone.entry, &gone.at))
        return;
    const QString token = QStringLiteral("favorites.undo:%1").arg(++m_undoSerial);
    m_removed.insert(token, gone);
    touch();
    m_app->toastAction(QStringLiteral("info"), tr("Removed %1 from Favorites").arg(gone.entry.title), QString(), tr("Undo"), token);
}

void FavoritesBackend::undoRemove(const QString& token)
{
    const auto it = m_removed.constFind(token);
    if (it == m_removed.constEnd())
        return;
    const Removed back = it.value();
    m_removed.remove(token);
    if (back.isList) {
        for (auto one = back.along.crbegin(); one != back.along.crend(); ++one) {
            if (m_store.add(one->first, one->second))
                tellDiscover(one->first);
        }
        m_store.restoreList(back.list, back.at, back.members);
    } else {
        Favorites::Entry entry = back.entry;
        // A list it was in may have gone since; the rest come back with it.
        if (!m_store.add(entry, back.at))
            return;
        tellDiscover(entry);
    }
    touch();
}

QVariantMap FavoritesBackend::entry(const QString& key) const
{
    const Favorites::Entry* e = m_store.find(key);
    if (!e)
        return {};
    QVariantMap out = Favorites::asHit(*e);
    out.insert(QStringLiteral("key"), e->id);
    out.insert(QStringLiteral("icon"), iconFor(*e));
    out.insert(QStringLiteral("lists"), e->lists);
    out.insert(QStringLiteral("added"), static_cast<double>(e->added));
    out.insert(QStringLiteral("gone"), e->isGone());
    out.insert(QStringLiteral("known"), e->known());
    out.insert(QStringLiteral("formerTitles"), e->formerTitles);
    return out;
}

// ---- files in an instance ----

QString FavoritesBackend::contentKey(QObject* object) const
{
    // Its record's project, or the one Modrinth found by the file's bytes.
    const auto* item = qobject_cast<ContentItem*>(object);
    return item ? item->favoriteKey() : QString();
}

bool FavoritesBackend::hasContent(QObject* object) const
{
    const QString key = contentKey(object);
    return !key.isEmpty() && m_store.indexOf(key) >= 0;
}

void FavoritesBackend::toggleContent(QObject* object)
{
    const auto* item = qobject_cast<ContentItem*>(object);
    const QString key = contentKey(object);
    if (!item || key.isEmpty())
        return;
    if (m_store.indexOf(key) >= 0) {
        remove(m_store.find(key)->id);
        return;
    }
    QVariantMap hit = hitOf(key);
    if (hit.value(QStringLiteral("title")).toString().isEmpty()) {
        // Discover has not seen it: what the file says stands in until the sites are asked.
        hit = { { "id", key },
                { "title", item->name() },
                { "author", item->author() },
                { "summary", item->description() },
                { "type", kindOfContent(item->kind()) } };
    }
    add(hit);
}

// ---- lists ----

QStringList FavoritesBackend::listsOf(const QString& key) const
{
    const Favorites::Entry* e = m_store.find(key);
    return e ? e->lists : QStringList();
}

QString FavoritesBackend::listName(const QString& id) const
{
    const Favorites::List* l = m_store.list(id);
    return l ? l->name : QString();
}

void FavoritesBackend::setInList(const QVariant& what, const QString& listId, bool on)
{
    QString key = keyOf(what);
    if (key.isEmpty() && on) {
        add(what);
        key = keyOf(what);
    }
    if (!key.isEmpty() && m_store.setInList(key, listId, on))
        touch();
}

QString FavoritesBackend::addList(const QString& name, const QVariant& what)
{
    const QString id = m_store.addList(name, now());
    if (id.isEmpty())
        return {};
    touch();
    if (what.isValid() && !what.isNull())
        setInList(what, id, true);
    return id;
}

void FavoritesBackend::renameList(const QString& id, const QString& name)
{
    if (m_store.renameList(id, name))
        touch();
}

void FavoritesBackend::removeList(const QString& id, const QStringList& starred)
{
    Removed gone;
    gone.isList = true;
    gone.members = m_store.removeList(id, &gone.list, &gone.at);
    if (gone.list.id.isEmpty())
        return;
    for (const QString& key : starred) {
        const Favorites::Entry* e = m_store.find(key);
        if (!e || !gone.members.contains(e->id) || !e->lists.isEmpty())
            continue;
        Favorites::Entry entry;
        int at = 0;
        if (m_store.remove(QString(e->id), &entry, &at))
            gone.along.append({ entry, at });
    }
    const QString token = QStringLiteral("favorites.undo:%1").arg(++m_undoSerial);
    m_removed.insert(token, gone);
    touch();
    const int n = static_cast<int>(gone.members.size() - gone.along.size());
    m_app->toastAction(QStringLiteral("info"), tr("Removed the list %1").arg(gone.list.name),
                       n == 0 ? QString() : tr("Its %Ln favorites stay in Favorites", "", n), tr("Undo"), token);
}

// ---- what a favorite is to an instance ----

void FavoritesBackend::tellDiscover(const Favorites::Entry& e) const
{
    if (Discover* d = Discover::active())
        d->know(Favorites::asHit(e));
}

QString FavoritesBackend::stateFor(const QString& key, const QString& instanceId)
{
    return statusFor(key, instanceId).value(QStringLiteral("state")).toString();
}

QVariantMap FavoritesBackend::statusFor(const QString& key, const QString& instanceId)
{
    const Favorites::Entry* e = m_store.find(key);
    if (!e)
        return { { "state", QString() } };
    if (e->isGone()) {
        const bool both = !e->twin.isEmpty();
        const QString site = Discovery::sourceOfKey(e->id) == QLatin1String("curseforge") ? QStringLiteral("CurseForge") : QStringLiteral("Modrinth");
        return { { "state", QStringLiteral("gone") }, { "reason", both ? tr("No longer on Modrinth or CurseForge") : tr("No longer on %1").arg(site) } };
    }
    Discover* d = discover();
    d->know(Favorites::asHit(*e));
    QVariantMap status = d->status(e->liveKey(), instanceId, e->type);
    const QString state = status.value(QStringLiteral("state")).toString();
    if (!e->known() && state != QLatin1String("installed") && state != QLatin1String("update"))
        status.insert(QStringLiteral("state"), QStringLiteral("unknown"));
    return status;
}

QVariantList FavoritesBackend::installedIn(const QString& key)
{
    const Favorites::Entry* e = m_store.find(key);
    if (!e)
        return {};
    Discover* d = discover();
    d->know(Favorites::asHit(*e));
    if (e->type == QLatin1String("modpack")) {
        const QVariantMap made = d->status(e->liveKey(), QString());
        if (made.value(QStringLiteral("state")).toString() == QLatin1String("available"))
            return {};
        return { QVariantMap{ { "instanceId", made.value(QStringLiteral("instanceId")) }, { "name", made.value(QStringLiteral("instanceName")) }, { "version", made.value(QStringLiteral("installed")) } } };
    }
    return d->installedIn(e->liveKey());
}

QVariant FavoritesBackend::hitFor(const QString& key)
{
    const Favorites::Entry* e = m_store.find(key);
    if (!e)
        return {};
    Discover* d = discover();
    d->know(Favorites::asHit(*e));
    return d->hit(e->liveKey());
}

QVariantList FavoritesBackend::instances() const
{
    QList<InstanceItem*> items = m_library->instances();
    std::stable_sort(items.begin(), items.end(), [](const InstanceItem* a, const InstanceItem* b) { return a->lastPlayed() > b->lastPlayed(); });
    QVariantList out;
    for (const InstanceItem* item : std::as_const(items)) {
        out.append(QVariantMap{ { "id", item->instanceId() },
                                { "name", item->name() },
                                { "mcVersion", item->mcVersion() },
                                { "loader", item->loader() },
                                { "icon", item->icon() },
                                { "running", item->running() } });
    }
    return out;
}

QVariantList FavoritesBackend::instancesFor(const QVariantList& hits, const QString& game, const QString& loader)
{
    Discover* d = discover();
    QStringList keys, kinds;
    for (const QVariant& value : hits) {
        const QVariantMap hit = hitOf(value);
        d->know(hit);
        keys.append(hit.value(QStringLiteral("id")).toString());
        kinds.append(hit.value(QStringLiteral("type")).toString());
    }
    // Every instance is asked about here, so only their own records are read: nothing is hashed or looked up.
    d->ensureAllContent();
    QVariantList out = instances();
    for (QVariant& value : out) {
        QVariantMap one = value.toMap();
        const QString id = one.value(QStringLiteral("id")).toString();
        const InstanceItem* item = m_library->itemFor(id);
        one.insert(QStringLiteral("exact"), !game.isEmpty() && item->mcVersion() == game && (loader.isEmpty() || item->loader().compare(loader, Qt::CaseInsensitive) == 0));
        int fits = 0;
        for (qsizetype i = 0; i < keys.size(); i++)
            fits += d->fits(keys.at(i), item, kinds.at(i)) ? 1 : 0;
        one.insert(QStringLiteral("fits"), fits);
        one.insert(QStringLiteral("has"), d->heldIn(id, keys));
        value = one;
    }
    // Those played last come first already.
    std::stable_sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) {
        const QVariantMap one = a.toMap(), other = b.toMap();
        if (one.value(QStringLiteral("exact")).toBool() != other.value(QStringLiteral("exact")).toBool())
            return one.value(QStringLiteral("exact")).toBool();
        return one.value(QStringLiteral("fits")).toInt() > other.value(QStringLiteral("fits")).toInt();
    });
    return out;
}

QVariantMap FavoritesBackend::plan(const QString& instanceId, const QString& listId, const QString& world, bool chosen)
{
    QList<Favorites::Entry> entries;
    for (const Favorites::Entry& e : m_store.entries()) {
        if (listId.isEmpty() || e.lists.contains(listId))
            entries.append(e);
    }
    QVariantMap out = planFor(instanceId, entries, world, chosen, false);
    out.insert(QStringLiteral("listName"), listName(listId));
    return out;
}

QVariantMap FavoritesBackend::planOf(const QString& instanceId, const QVariantList& hits, const QString& world, bool chosen, bool careful)
{
    QList<Favorites::Entry> entries;
    for (const QVariant& hit : hits)
        entries.append(Favorites::fromHit(hitOf(hit), now()));
    return planFor(instanceId, entries, world, chosen, careful);
}

QObject* FavoritesBackend::addHits(const QString& instanceId, const QVariantList& hits, const QStringList& keys, const QString& title, const QString& world, bool iris, bool careful)
{
    if (!m_library->itemFor(instanceId))
        return nullptr;
    Discover* d = discover();
    QStringList live;
    QUrl icon;
    for (const QVariant& value : hits) {
        const QVariantMap hit = hitOf(value);
        const QString key = hit.value(QStringLiteral("id")).toString();
        if (!keys.contains(key) || hit.value(QStringLiteral("type")).toString() == QLatin1String("modpack"))
            continue;
        d->takeAs(hit);
        live.append(key);
        if (icon.isEmpty())
            icon = QUrl(hit.value(QStringLiteral("icon")).toString());
    }
    if (live.isEmpty())
        return nullptr;
    if (iris) {
        // What is needed to look it up; everything else about it comes with the build that fits.
        d->know({ { "id", kIris }, { "source", QStringLiteral("modrinth") }, { "slug", QStringLiteral("iris") }, { "title", QStringLiteral("Iris Shaders") }, { "type", QStringLiteral("mod") } });
        live.prepend(kIris);
    }
    return d->installMany(live, instanceId, title, icon, QStringLiteral("collection"), world, careful);
}

void FavoritesBackend::fillNew(const QString& instanceId, const QVariantList& hits, const QString& title, int oneOf)
{
    InstanceItem* item = m_library->itemFor(instanceId);
    if (!item || hits.isEmpty())
        return;
    if (!item->isRead()) {
        // Without its version and loader nothing seems to fit.
        auto* wait = new QObject(item);
        connect(item, &InstanceItem::detailsChanged, wait, [this, wait, instanceId, hits, title, oneOf] {
            wait->deleteLater();
            fillNew(instanceId, hits, title, oneOf);
        });
        return;
    }
    const QVariantMap plan = planOf(instanceId, hits);
    QStringList fitting;
    for (const QVariant& step : plan.value(QStringLiteral("add")).toList())
        fitting.append(step.toMap().value(QStringLiteral("key")).toString());
    const auto isMod = [this](const QVariant& hit) { return hitOf(hit).value(QStringLiteral("type")).toString() == QLatin1String("mod"); };
    const bool mixed = !std::all_of(hits.cbegin(), hits.cend(), isMod);
    QStringList keys;
    bool had = false;
    for (qsizetype i = 0; i < hits.size(); i++) {
        const QVariant& hit = hits.at(i);
        const QString key = hitOf(hit).value(QStringLiteral("id")).toString();
        if (i < oneOf && !(mixed && isMod(hit))) {
            if (had || (!fitting.isEmpty() && !fitting.contains(key)))
                continue;
            had = true;
        }
        keys.append(key);
    }
    addHits(instanceId, hits, keys, title, {}, plan.value(QStringLiteral("iris")).toBool());
}

QVariantMap FavoritesBackend::planFor(const QString& instanceId, const QList<Favorites::Entry>& entries, const QString& wanted, bool chosen, bool careful)
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    if (!item)
        return { { "ready", false } };
    Discover* d = discover();
    const bool shaders = d->loadsShaders(instanceId);
    const auto isPack = [](const Favorites::Entry& e) { return e.type == QLatin1String("datapack") && !e.isGone(); };
    for (const Favorites::Entry& e : entries) {
        if (isPack(e))
            d->know(Favorites::asHit(e));
    }
    const bool lasting = std::any_of(entries.cbegin(), entries.cend(), [&](const Favorites::Entry& e) { return isPack(e) && (careful || d->changesLand(e.liveKey())); });
    // The world that was chosen, as long as it is there, else the first: that is the one played last. What changes the
    // land of a world for good goes into none that was not chosen.
    const QVariantList worlds = d->worldsOf(instanceId);
    const bool found = std::any_of(worlds.cbegin(), worlds.cend(), [&wanted](const QVariant& one) { return one.toMap().value(QStringLiteral("folder")).toString() == wanted; });
    const bool choose = lasting && !worlds.isEmpty() && !(chosen && found);
    const QString world = worlds.isEmpty() || choose ? QString() : found && (chosen || !wanted.isEmpty()) ? wanted : worlds.constFirst().toMap().value(QStringLiteral("folder")).toString();
    bool packs = false;
    QList<Favorites::Fact> facts;
    for (const Favorites::Entry& e : entries) {
        Favorites::Fact f;
        f.key = e.liveKey();
        f.title = e.title;
        f.type = e.type;
        f.gone = e.isGone();
        if (f.gone && e.twin.isEmpty())
            f.goneFrom = Discovery::sourceOfKey(e.id);
        f.known = e.known();
        if (!f.gone && e.type != QLatin1String("modpack")) {
            d->know(Favorites::asHit(e));
            const QVariantMap status = d->status(f.key, instanceId, e.type);
            f.state = status.value(QStringLiteral("state")).toString();
            f.reason = status.value(QStringLiteral("reason")).toString();
            f.detail = status.value(QStringLiteral("detail")).toString();
            if (e.type == QLatin1String("datapack") && !worlds.isEmpty()) {
                packs = true;
                if (choose && f.state != QLatin1String("incompatible"))
                    f.state = QStringLiteral("available");
                for (const QVariant& one : d->worldsOf(instanceId, f.key)) {
                    const QVariantMap place = one.toMap();
                    if (!choose && place.value(QStringLiteral("folder")).toString() == world && f.state != QLatin1String("incompatible"))
                        f.state = place.value(QStringLiteral("has")).toBool() ? QStringLiteral("installed") : QStringLiteral("available");
                }
            }
        }
        f.shaderLoader = shaders;
        facts.append(f);
    }
    const Favorites::Plan plan = Favorites::plan(facts);
    QVariantMap out = Favorites::toVariant(plan);
    out.insert(QStringLiteral("ready"), d->contentReady(instanceId));
    if (packs) {
        out.insert(QStringLiteral("world"), world);
        out.insert(QStringLiteral("worlds"), worlds);
        out.insert(QStringLiteral("lasting"), lasting);
        out.insert(QStringLiteral("choose"), choose);
    }
    // Iris runs on these loaders. Forge has its own, Oculus, and without a loader neither can go in.
    static const QStringList runs{ QStringLiteral("fabric"), QStringLiteral("quilt"), QStringLiteral("neoforge") };
    out.insert(QStringLiteral("iris"), !shaders && runs.contains(item->loader().toLower()) && d->heldIn(instanceId, { kIris }) == 0 &&
                                           std::any_of(plan.add.cbegin(), plan.add.cend(), [](const Favorites::Step& step) { return step.type == QLatin1String("shader"); }));
    out.insert(QStringLiteral("instanceId"), instanceId);
    out.insert(QStringLiteral("instanceName"), item->name());
    out.insert(QStringLiteral("running"), item->running() || item->launching());
    out.insert(QStringLiteral("mcVersion"), item->mcVersion());
    out.insert(QStringLiteral("loader"), item->loader());
    return out;
}

QObject* FavoritesBackend::addToInstance(const QString& instanceId, const QStringList& keys, const QString& listId, const QString& world)
{
    if (keys.isEmpty() || !m_library->itemFor(instanceId))
        return nullptr;
    Discover* d = discover();
    QStringList live;
    QUrl icon;
    for (const QString& key : keys) {
        const Favorites::Entry* e = m_store.find(key);
        if (!e || e->isGone() || e->type == QLatin1String("modpack"))
            continue;
        d->takeAs(Favorites::asHit(*e));
        live.append(e->liveKey());
        if (icon.isEmpty() && !e->icon.isEmpty())
            icon = QUrl(e->icon);
    }
    if (live.isEmpty())
        return nullptr;
    const QString name = listName(listId);
    const QString title = name.isEmpty() ? (tr("%Ln favorites", "", live.size())) : name;
    return d->installMany(live, instanceId, title, icon, QStringLiteral("favorites"), world);
}

// ---- asking the sites ----

void FavoritesBackend::refresh(bool force)
{
    if (m_pending > 0) {
        m_refreshAgain = m_refreshAgain || force;
        return;
    }
    const qint64 at = now();
    QStringList keys;
    for (const Favorites::Entry& e : m_store.entries()) {
        if (!force && e.known() && at - e.checked < kFreshFor)
            continue;
        keys.append(e.id);
        if (!e.twin.isEmpty())
            keys.append(e.twin);
    }
    if (keys.isEmpty()) {
        if (m_refreshState.isEmpty()) {
            m_refreshState = QStringLiteral("done");
            emit refreshChanged();
        }
        return;
    }
    askSites(keys);
}

void FavoritesBackend::askSites(const QStringList& keys)
{
    QStringList modrinth;
    QStringList curseforge;
    for (const QString& key : keys) {
        if (Discovery::sourceOfKey(key) == QLatin1String("curseforge"))
            curseforge.append(Discovery::rawIdOfKey(key));
        else
            modrinth.append(key);
    }
    m_problem = false;
    m_refreshState = QStringLiteral("checking");
    emit refreshChanged();

    // What a site returned is laid over what was saved; an id the site was asked for and left out
    // of a good answer is one it no longer has.
    auto settle = [this](const QString& site, const QStringList& asked, const QList<QVariantMap>& found, bool ok) {
        if (!ok) {
            m_problem = true;
        } else {
            QSet<QString> seen;
            bool moved = false;
            for (const QVariantMap& hit : found) {
                const QString key = hit.value(QStringLiteral("id")).toString();
                seen.insert(key);
                Favorites::Entry* e = m_store.findMutable(key);
                if (!e)
                    continue;
                // The twin's listing says the same things; only the starred one's words are kept.
                if (key == e->id) {
                    moved = Favorites::absorb(*e, hit, now()) || moved;
                } else if (e->gone.remove(site)) {
                    moved = true;
                }
                if (Discover* d = Discover::active())
                    d->know(hit);
            }
            for (const QString& raw : asked) {
                const QString key = Discovery::projectKey(site, raw);
                if (seen.contains(key))
                    continue;
                Favorites::Entry* e = m_store.findMutable(key);
                if (e && !e->gone.contains(site)) {
                    e->gone.insert(site, now());
                    moved = true;
                }
            }
            if (moved) {
                touch();
            } else {
                // Nothing shown changed, but when it was asked is worth keeping.
                m_dirty = true;
                m_saveTimer.start();
            }
        }
        if (--m_pending == 0)
            finishRefresh();
    };

    for (qsizetype from = 0; from < modrinth.size(); from += 100) {
        const QStringList chunk = modrinth.mid(from, 100);
        m_pending++;
        Discovery::fetch(this, apiUrl(Discovery::modrinthBase() + QStringLiteral("/projects?ids=") + idList(chunk)), [settle, chunk](const Discovery::Reply& reply) {
            const QJsonDocument doc = QJsonDocument::fromJson(reply.body);
            QList<QVariantMap> found;
            for (const QJsonValue& value : doc.array()) {
                const QJsonObject project = value.toObject();
                QVariantMap hit = Discovery::modrinthProject(project, modrinthType(project));
                // Asked for by id; a slug that came back as an id is the same thing.
                if (!hit.value(QStringLiteral("id")).toString().isEmpty())
                    found.append(hit);
            }
            settle(QStringLiteral("modrinth"), chunk, found, reply.ok && doc.isArray());
        });
    }
    for (qsizetype from = 0; from < curseforge.size(); from += 200) {
        const QStringList chunk = curseforge.mid(from, 200);
        QJsonArray ids;
        for (const QString& raw : chunk)
            ids.append(raw.toLongLong());
        m_pending++;
        const QByteArray body = QJsonDocument(QJsonObject{ { QStringLiteral("modIds"), ids } }).toJson(QJsonDocument::Compact);
        Discovery::fetchPost(this, apiUrl(Discovery::curseforgeBase() + QStringLiteral("/mods")), body, [settle, chunk](const Discovery::Reply& reply) {
            const QJsonValue data = QJsonDocument::fromJson(reply.body).object().value(QStringLiteral("data"));
            QList<QVariantMap> found;
            for (const QJsonValue& value : data.toArray())
                found.append(Discovery::curseforgeProject(value.toObject(), QStringLiteral("mod")));
            settle(QStringLiteral("curseforge"), chunk, found, reply.ok && data.isArray());
        });
    }
    if (m_pending == 0)
        finishRefresh();
}

void FavoritesBackend::finishRefresh()
{
    m_checkedAt = now();
    m_refreshState = m_problem ? QStringLiteral("offline") : QStringLiteral("done");
    emit refreshChanged();
    QTimer::singleShot(1200, this, &FavoritesBackend::saveIcons);
    if (m_refreshAgain) {
        m_refreshAgain = false;
        refresh(true);
    }
}

int FavoritesBackend::goneCount() const
{
    return static_cast<int>(std::count_if(m_store.entries().cbegin(), m_store.entries().cend(), [](const Favorites::Entry& e) { return e.isGone(); }));
}

void FavoritesBackend::removeGone()
{
    QStringList keys;
    for (const Favorites::Entry& e : m_store.entries()) {
        if (e.isGone())
            keys.append(e.id);
    }
    if (keys.isEmpty())
        return;
    for (const QString& key : std::as_const(keys))
        m_store.remove(key);
    touch();
    m_app->toast(QStringLiteral("info"), tr("Removed %Ln favorites that are no longer listed", "", keys.size()));
}

// Copies of the icons, so the list draws whole with no network. Taken from the pictures Discover
// already keeps once something has shown them, made small, written on a worker.
void FavoritesBackend::saveIcons()
{
    if (m_iconsBusy)
        return;
    QHash<QString, QString> wanted;
    for (const Favorites::Entry& e : m_store.entries()) {
        if (!e.iconFile.isEmpty() || !e.icon.startsWith(QLatin1String("image://discover/")))
            continue;
        const QString cached = DiscoverImageProvider::fileFor(Discovery::remoteImageUrl(e.icon.mid(QStringLiteral("image://discover/").size())));
        wanted.insert(e.id, cached);
    }
    if (wanted.isEmpty())
        return;
    m_iconsBusy = true;
    const QString folder = iconFolder();
    auto* watcher = new QFutureWatcher<QHash<QString, QString>>(this);
    connect(watcher, &QFutureWatcher<QHash<QString, QString>>::finished, this, [this, watcher] {
        watcher->deleteLater();
        m_iconsBusy = false;
        const QHash<QString, QString> made = watcher->result();
        bool moved = false;
        for (auto it = made.constBegin(); it != made.constEnd(); ++it) {
            if (Favorites::Entry* e = m_store.findMutable(it.key()); e && e->iconFile.isEmpty()) {
                e->iconFile = it.value();
                moved = true;
            }
        }
        if (moved) {
            m_dirty = true;
            m_saveTimer.start();
            m_model->rebuild();
        }
    });
    watcher->setFuture(QtConcurrent::run([wanted, folder] {
        QHash<QString, QString> made;
        QDir().mkpath(folder);
        for (auto it = wanted.constBegin(); it != wanted.constEnd(); ++it) {
            if (!QFileInfo::exists(it.value()))
                continue;
            QImage image(it.value());
            if (image.isNull() || image.width() < 2)
                continue;
            if (image.width() > 96 || image.height() > 96)
                image = image.scaled(96, 96, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            const QString name = QString::fromLatin1(QCryptographicHash::hash(it.key().toUtf8(), QCryptographicHash::Sha1).toHex().left(20)) + QStringLiteral(".png");
            const QString path = QDir(folder).filePath(name);
            if (image.save(path, "PNG"))
                made.insert(it.key(), path);
        }
        return made;
    }));
}

// ---- the palette ----

QVariantList FavoritesBackend::find(const QString& text, int limit) const
{
    struct Found {
        const Favorites::Entry* e;
        int score;
    };
    QList<Found> found;
    for (const Favorites::Entry& e : m_store.entries()) {
        const int score = Favorites::nameScore(e, text);
        if (score > 0)
            found.append({ &e, score });
    }
    std::stable_sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.score > b.score; });
    QVariantList out;
    for (const Found& f : std::as_const(found)) {
        if (out.size() >= limit)
            break;
        out.append(QVariantMap{ { "key", f.e->id }, { "title", f.e->title }, { "type", f.e->type }, { "icon", iconFor(*f.e) }, { "score", f.score }, { "gone", f.e->isGone() } });
    }
    return out;
}

// ---- the file ----

void FavoritesBackend::touch()
{
    m_revision++;
    m_dirty = true;
    m_saveTimer.start();
    m_model->rebuild();
    emit changed();
}

void FavoritesBackend::writeNow()
{
    if (!m_dirty)
        return;
    if (m_writing) {
        // One write at a time, the newest last.
        m_writeAgain = true;
        return;
    }
    m_dirty = false;
    const QString path = m_store.path();
    const QByteArray data = m_store.serialize();
    m_writing = new QFutureWatcher<bool>(this);
    connect(m_writing, &QFutureWatcher<bool>::finished, this, [this] {
        const bool ok = m_writing->result();
        m_writing->deleteLater();
        m_writing = nullptr;
        if (!ok) {
            qWarning() << "Favorites: could not write" << m_store.path();
            m_dirty = true;
            m_saveTimer.start(5000);
        } else if (m_writeAgain) {
            m_writeAgain = false;
            m_saveTimer.start(0);
        }
    });
    m_writing->setFuture(QtConcurrent::run([path, data] { return Favorites::Store::write(path, data); }));
}

void FavoritesBackend::retryFile()
{
    const QString kept = m_store.setAside();
    QFile file(kept);
    Favorites::Store older;
    if (kept.isEmpty() || !file.open(QIODevice::ReadOnly) || !older.parse(file.readAll())) {
        m_app->toast(QStringLiteral("error"), tr("Still can't read it"), QDir::toNativeSeparators(kept));
        return;
    }
    // Fixed by hand, most likely. What it holds joins what is here now, nothing here is lost.
    for (const Favorites::List& l : older.lists()) {
        if (!m_store.list(l.id))
            m_store.restoreList(l, static_cast<int>(m_store.lists().size()), {});
    }
    int added = 0;
    for (const Favorites::Entry& e : older.entries()) {
        if (m_store.add(e, static_cast<int>(m_store.entries().size())))
            added++;
    }
    m_store.setLoaded(Favorites::Loaded::Ok);
    touch();
    m_app->toast(QStringLiteral("success"), tr("Got %Ln favorites back", "", added));
    refresh(false);
}

void FavoritesBackend::revealFile()
{
    const QString path = m_store.setAside().isEmpty() ? m_store.path() : m_store.setAside();
    if (!scripted())
        DesktopServices::openPath(QFileInfo(path).absolutePath());
}

QString FavoritesBackend::chooseFile(bool save, const QString& suggested)
{
    if (scripted())
        return save ? (qEnvironmentVariable("PORTAL_UI_SAVE_DIR").isEmpty() ? QString() : QDir(qEnvironmentVariable("PORTAL_UI_SAVE_DIR")).filePath(suggested))
                    : qEnvironmentVariable("PORTAL_UI_OPEN_FILE");
    const QString filter = tr("Favorites lists") + QStringLiteral(" (*.json)");
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (save)
        return QFileDialog::getSaveFileName(nullptr, tr("Save as a file"), QDir(folder).filePath(suggested), filter);
    return QFileDialog::getOpenFileName(nullptr, tr("Open a favorites list"), QStandardPaths::writableLocation(QStandardPaths::DownloadLocation), filter);
}

void FavoritesBackend::exportList(const QString& listId)
{
    QList<Favorites::Entry> picked;
    for (const Favorites::Entry& e : m_store.entries()) {
        if (listId.isEmpty() || e.lists.contains(listId))
            picked.append(e);
    }
    const QString name = listId.isEmpty() ? tr("Favorites") : listName(listId);
    if (picked.isEmpty())
        return;
    const QString path = chooseFile(true, Favorites::exportName(name));
    if (path.isEmpty())
        return;
    QSaveFile file(path);
    const QByteArray data = Favorites::exportFile(name, picked, now());
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        m_app->toast(QStringLiteral("error"), tr("Couldn't save %1").arg(QFileInfo(path).fileName()), file.errorString());
        return;
    }
    m_app->toast(QStringLiteral("success"), tr("Saved %Ln favorites as a file", "", picked.size()),
                 QDir::toNativeSeparators(path));
}

QVariantMap FavoritesBackend::chooseImport()
{
    const QString path = chooseFile(false, QString());
    if (path.isEmpty())
        return { { "ok", false }, { "error", QStringLiteral("cancelled") } };
    return readImport(path);
}

QVariantMap FavoritesBackend::readImport(const QString& path)
{
    m_import = {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 8 * 1024 * 1024)
        return { { "ok", false }, { "error", QStringLiteral("unreadable") }, { "file", QFileInfo(path).fileName() } };
    m_import = Favorites::readImport(file.readAll());
    if (!m_import.ok)
        return { { "ok", false }, { "error", m_import.error }, { "file", QFileInfo(path).fileName() } };
    int already = 0;
    QStringList titles;
    for (const Favorites::Shared& item : std::as_const(m_import.items)) {
        const Favorites::Entry e = Favorites::fromShared(item, 0);
        if (m_store.indexOf(e.id) >= 0 || m_store.indexOf(e.twin) >= 0)
            already++;
        if (titles.size() < 6)
            titles.append(item.title);
    }
    const Favorites::List* same = m_store.listNamed(m_import.name);
    return { { "ok", true },
             { "file", QFileInfo(path).fileName() },
             { "name", m_import.name },
             { "count", m_import.items.size() },
             { "already", already },
             { "fresh", static_cast<int>(m_import.items.size()) - already },
             { "skipped", m_import.skipped },
             { "titles", titles },
             { "listExists", same != nullptr } };
}

void FavoritesBackend::confirmImport(bool asList)
{
    if (!m_import.ok || m_import.items.isEmpty())
        return;
    QString listId;
    if (asList && !m_import.name.isEmpty()) {
        const Favorites::List* same = m_store.listNamed(m_import.name);
        listId = same ? same->id : m_store.addList(m_import.name, now());
    }
    const qint64 at = now();
    int added = 0;
    int place = 0;
    for (const Favorites::Shared& item : std::as_const(m_import.items)) {
        Favorites::Entry e = Favorites::fromShared(item, at - place);
        if (m_store.indexOf(e.id) < 0 && m_store.indexOf(e.twin) < 0) {
            m_store.add(e, place++);
            added++;
        }
        const QString key = m_store.indexOf(e.id) >= 0 ? m_store.find(e.id)->id : m_store.find(e.twin) ? m_store.find(e.twin)->id : QString();
        if (!listId.isEmpty() && !key.isEmpty())
            m_store.setInList(key, listId, true);
    }
    const QString name = m_import.name;
    m_import = {};
    touch();
    m_app->toast(QStringLiteral("success"), tr("Added %Ln favorites", "", added),
                 name.isEmpty() ? tr("Checking them on Modrinth and CurseForge") : tr("From %1. Checking them on Modrinth and CurseForge.").arg(name));
    refresh(false);
}

// ---- for scripted runs ----

void FavoritesBackend::lab(const QVariantMap& command)
{
    const QString op = command.value(QStringLiteral("op")).toString();
    if (op == QLatin1String("clock")) {
        m_clock = static_cast<qint64>(command.value(QStringLiteral("ms")).toDouble());
    } else if (op == QLatin1String("add")) {
        for (const QVariant& key : command.value(QStringLiteral("keys")).toList())
            add(key);
    } else if (op == QLatin1String("addHit")) {
        add(command.value(QStringLiteral("hit")).toMap());
    } else if (op == QLatin1String("refresh")) {
        refresh(command.value(QStringLiteral("force")).toBool());
    } else if (op == QLatin1String("import")) {
        readImport(command.value(QStringLiteral("path")).toString());
        confirmImport(command.value(QStringLiteral("asList"), true).toBool());
    } else if (op == QLatin1String("export")) {
        exportList(command.value(QStringLiteral("list")).toString());
    } else if (op == QLatin1String("list")) {
        const QString id = addList(command.value(QStringLiteral("name")).toString());
        for (const QVariant& key : command.value(QStringLiteral("keys")).toList())
            setInList(key, id, true);
    } else if (op == QLatin1String("removeAll")) {
        m_store.clear();
        touch();
    } else if (op == QLatin1String("reload")) {
        m_store.load();
        touch();
    }
}

}  // namespace Portal
