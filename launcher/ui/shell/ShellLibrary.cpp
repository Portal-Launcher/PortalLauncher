// SPDX-License-Identifier: GPL-3.0-only
#include "ShellLibrary.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrlQuery>

#include <algorithm>
#include <memory>

#include "Application.h"
#include "BaseInstance.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "InstanceList.h"
#include "LaunchMode.h"
#include "ShellCatalog.h"
#include "icons/IconList.h"
#include "meta/Index.h"
#include "minecraft/VanillaInstanceCreationTask.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "minecraft/launch/MinecraftTarget.h"

namespace Portal {

namespace {

// FNV-1a with a final mix, so near-identical names still land on different covers.
quint32 spread(const QString& text)
{
    quint32 h = 2166136261u;
    for (const QChar c : text) {
        h ^= c.unicode();
        h *= 16777619u;
    }
    h ^= h >> 16;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    h *= 0xc2b2ae35u;
    h ^= h >> 16;
    return h;
}

QVariantList toVariants(const QList<InstanceItem*>& items)
{
    QVariantList out;
    out.reserve(items.size());
    for (InstanceItem* item : items)
        out.append(QVariant::fromValue(static_cast<QObject*>(item)));
    return out;
}

}  // namespace

Library::Library(Store* store, QObject* parent) : QObject(parent), m_store(store)
{
    m_artNames = QDir(QStringLiteral(":/portal/covers")).entryList({ QStringLiteral("*.png") }, QDir::Files, QDir::Name);
    for (QString& name : m_artNames)
        name.chop(4);

    // Average colour of each cover, from tools/dev/cover-colors.ps1.
    QFile colors(QStringLiteral(":/portal/covers/colors.json"));
    if (colors.open(QIODevice::ReadOnly)) {
        const QJsonObject table = QJsonDocument::fromJson(colors.readAll()).object();
        for (auto it = table.begin(); it != table.end(); ++it)
            m_artColors.insert(it.key(), QColor(it.value().toString()));
    }

    InstanceList* list = APPLICATION->instances();
    connect(list, &QAbstractItemModel::rowsInserted, this, &Library::rebuild);
    connect(list, &QAbstractItemModel::rowsRemoved, this, &Library::rebuild);
    connect(list, &QAbstractItemModel::modelReset, this, &Library::rebuild);
    connect(list, &InstanceList::groupsChanged, this, &Library::touch);
    // The list announces a freshly committed instance by id, which is how a
    // creation finds out which of the rows is the new one.
    connect(list, &InstanceList::instanceSelectRequest, this, [this](const QString& id) {
        if (m_creating)
            m_createdId = id;
    });
    connect(APPLICATION->icons(), &IconList::iconUpdated, this, [this](const QString& key) {
        // An empty key means "everything changed".
        for (InstanceItem* item : m_items) {
            if (key.isEmpty() || item->iconKey() == key)
                item->bumpIcon();
        }
    });
    rebuild();
}

void Library::rebuild()
{
    InstanceList* list = APPLICATION->instances();
    QHash<QString, InstanceItem*> old = m_byId;
    QList<InstanceItem*> next;
    QHash<QString, InstanceItem*> index;
    next.reserve(list->count());

    for (int i = 0; i < list->count(); i++) {
        BaseInstance* instance = list->at(i);
        InstanceItem* item = old.take(instance->id());
        // An update can rebuild the instance object under the same id.
        if (item && item->instance() != instance) {
            item->deleteLater();
            item = nullptr;
        }
        if (!item) {
            item = new InstanceItem(instance, this);
            connect(item, &InstanceItem::changed, this, &Library::touch);
            item->refreshDetails();
        }
        next.append(item);
        index.insert(instance->id(), item);
        // Back from the recycle bin: its pin and cover are still in the store.
        m_recycled.remove(instance->id());
    }
    for (InstanceItem* gone : old) {
        if (!m_recycled.contains(gone->instanceId()))
            m_store->forget(gone->instanceId());
        gone->deleteLater();
    }

    m_items = next;
    m_byId = index;
    touch();
    emit runningChanged();
}

void Library::touch()
{
    m_revision++;
    emit changed();
}

QVariantList Library::all() const
{
    return toVariants(m_items);
}

QVariantList Library::pinned() const
{
    QList<InstanceItem*> out;
    for (InstanceItem* item : m_items) {
        if (item->pinned())
            out.append(item);
    }
    return toVariants(out);
}

QVariantList Library::running() const
{
    QList<InstanceItem*> out;
    for (InstanceItem* item : m_items) {
        if (item->running() || item->launching())
            out.append(item);
    }
    return toVariants(out);
}

int Library::totalPlaytime() const
{
    qint64 total = 0;
    for (InstanceItem* item : m_items)
        total += item->playtime();
    return static_cast<int>(total);
}

QVariantList Library::groups() const
{
    InstanceList* list = APPLICATION->instances();
    QHash<QString, int> counts;
    for (InstanceItem* item : m_items)
        counts[item->group()]++;

    QStringList names = list->getGroups();
    names.removeAll(QString());
    names.sort(Qt::CaseInsensitive);

    QVariantList out;
    auto add = [&](const QString& name) {
        const Store::GroupStyle style = m_store->groupStyle(name);
        out.append(QVariantMap{ { "name", name },
                                { "title", name.isEmpty() ? tr("Ungrouped") : name },
                                { "count", counts.value(name) },
                                { "icon", style.icon.isEmpty() ? QStringLiteral("folder") : style.icon },
                                { "color", style.color },
                                { "collapsed", list->isGroupCollapsed(name) } });
    };
    for (const QString& name : names)
        add(name);
    if (counts.contains(QString()))
        add(QString());
    return out;
}

QUrl Library::artUrl(const QString& name) const
{
    return QUrl(QStringLiteral("qrc:/portal/covers/%1.png").arg(name));
}

QString Library::defaultArtName(const QString& name, int step) const
{
    if (m_artNames.isEmpty())
        return {};
    const quint32 count = static_cast<quint32>(m_artNames.size());
    return m_artNames.at((spread(name) + static_cast<quint32>(std::max(0, step))) % count);
}

QUrl Library::defaultArtFor(const QString& name, int step) const
{
    const QString art = defaultArtName(name, step);
    return art.isEmpty() ? QUrl() : artUrl(art);
}

QColor Library::coverColorFor(const QUrl& cover) const
{
    if (cover.scheme() != QLatin1String("qrc") || !cover.path().startsWith(QLatin1String("/portal/covers/")))
        return QColor(Qt::transparent);
    const QColor color = artColor(QFileInfo(cover.path()).completeBaseName());
    return color.isValid() ? color : QColor(Qt::transparent);
}

bool Library::screenshotCovers() const
{
    const QJsonValue value = m_store->value(QStringLiteral("screenshotCovers"));
    return value.isUndefined() ? true : value.toBool();
}

InstanceItem* Library::cast(QObject* object) const
{
    return qobject_cast<InstanceItem*>(object);
}

QObject* Library::byId(const QString& id) const
{
    return m_byId.value(id);
}

void Library::launch(QObject* object, const QVariantMap& target)
{
    InstanceItem* item = cast(object);
    if (!item || !item->instance() || item->running() || item->launching())
        return;

    // The same pieces the classic window and the command line hand to the launcher.
    MinecraftTarget::Ptr join;
    const QString server = target.value(QStringLiteral("server")).toString().trimmed();
    const QString world = target.value(QStringLiteral("world")).toString();
    if (!server.isEmpty())
        join = std::make_shared<MinecraftTarget>(MinecraftTarget::parse(server, false));
    else if (!world.isEmpty())
        join = std::make_shared<MinecraftTarget>(MinecraftTarget::parse(world, true));

    MinecraftAccountPtr account;
    const QString accountId = target.value(QStringLiteral("accountId")).toString();
    if (!accountId.isEmpty()) {
        AccountList* accounts = APPLICATION->accounts();
        for (int i = 0; i < accounts->count() && !account; i++) {
            if (accounts->at(i)->internalId() == accountId)
                account = accounts->at(i);
        }
        if (!account) {
            qWarning() << "Launch asked for an account that is not signed in:" << accountId;
            return;
        }
    }

    // Offline mode asks for a player name unless one comes with the request.
    const bool offline = target.value(QStringLiteral("offline")).toBool();
    item->markLaunchRequested();
    if (!APPLICATION->launch(item->instance(), offline ? LaunchMode::Offline : LaunchMode::Normal, join, account,
                             target.value(QStringLiteral("offlineName")).toString()))
        item->markLaunchOver();
}

void Library::stop(QObject* object)
{
    InstanceItem* item = cast(object);
    if (!item || !item->instance())
        return;
    APPLICATION->kill(item->instance());
}

void Library::togglePinned(QObject* object)
{
    InstanceItem* item = cast(object);
    if (!item)
        return;
    m_store->setPinned(item->instanceId(), !item->pinned());
    item->notifyPinned();
    touch();
}

void Library::remove(QObject* object)
{
    InstanceItem* item = cast(object);
    if (!item || !item->instance() || item->running() || item->launching())
        return;
    const QString name = item->name();
    const QString id = item->instanceId();
    InstanceList* list = APPLICATION->instances();
    // The recycle bin first, so it can be undone; a plain delete only when there is none.
    // What the store knows about the instance (pin, cover) stays, so undoing is complete.
    m_recycled.insert(id);
    const bool trashed = list->trashInstance(id);
    if (!trashed) {
        m_recycled.remove(id);
        list->deleteInstance(id);
    }
    emit removed(name, trashed);
}

void Library::undoRemove()
{
    APPLICATION->instances()->undoTrashInstance();
}

void Library::setGroup(QObject* object, const QString& group)
{
    InstanceItem* item = cast(object);
    if (!item)
        return;
    APPLICATION->instances()->setInstanceGroup(item->instanceId(), group);
    item->notifyChanged();
}

void Library::rename(QObject* object, const QString& name)
{
    InstanceItem* item = cast(object);
    const QString clean = name.trimmed();
    if (!item || !item->instance() || clean.isEmpty() || clean == item->name())
        return;
    item->instance()->setName(clean);
    item->notifyCover();
}

void Library::setIcon(QObject* object, const QUrl& icon)
{
    InstanceItem* item = cast(object);
    if (!item || !item->instance())
        return;
    QString key;
    if (icon.scheme() == QLatin1String("image")) {
        key = icon.path().mid(1);
    } else if (icon.isLocalFile()) {
        // A picture from disk becomes a custom icon named after the file.
        const QFileInfo file(icon.toLocalFile());
        key = file.completeBaseName();
        APPLICATION->icons()->installIcon(file.absoluteFilePath(), file.fileName());
    }
    if (key.isEmpty())
        return;
    item->instance()->setIconKey(key);
    item->bumpIcon();
}

void Library::setCover(QObject* object, const QUrl& cover)
{
    InstanceItem* item = cast(object);
    if (!item)
        return;
    QString value;
    if (cover.scheme() == QLatin1String("qrc")) {
        value = QStringLiteral("art:") + QFileInfo(cover.path()).completeBaseName();
    } else if (cover.isLocalFile()) {
        const QFileInfo source(cover.toLocalFile());
        // The newest screenshot is what the automatic cover already shows, so
        // choosing it again (undoing a change, say) goes back to automatic.
        if (item->shotIsUsable() && source.absoluteFilePath() == item->screenshotPath()) {
            m_store->setCover(item->instanceId(), QString());
            item->notifyCover();
            return;
        }
        // Keep our own copy, so the cover survives the original being moved or deleted.
        const QString dir = FS::PathCombine(APPLICATION->dataRoot(), "covers");
        FS::ensureFolderPathExists(dir);
        const QString target = FS::PathCombine(dir, item->instanceId() + QLatin1Char('.') + source.suffix().toLower());
        if (source.absoluteFilePath() != QFileInfo(target).absoluteFilePath()) {
            QFile::remove(target);
            if (!QFile::copy(source.absoluteFilePath(), target))
                return;
        }
        value = target;
    }
    m_store->setCover(item->instanceId(), value);
    item->notifyCover();
}

void Library::setCollapsed(const QString& group, bool collapsed)
{
    APPLICATION->instances()->on_GroupStateChanged(group, collapsed);
    touch();
}

void Library::setGroupStyle(const QString& group, const QString& icon, const QString& color)
{
    m_store->setGroupStyle(group, { icon, color });
    touch();
}

void Library::renameGroup(const QString& from, const QString& to)
{
    if (from == to)
        return;
    m_store->renameGroup(from, to);
    APPLICATION->instances()->renameGroup(from, to);
    touch();
}

void Library::deleteGroup(const QString& group)
{
    m_store->renameGroup(group, QString());
    APPLICATION->instances()->deleteGroup(group);
    touch();
}

void Library::openFolder(QObject* object)
{
    InstanceItem* item = cast(object);
    if (item && item->instance())
        DesktopServices::openPath(item->instance()->instanceRoot());
}

void Library::create(const QVariantMap& spec)
{
    if (m_creating)
        return;

    const QString name = spec.value("name").toString().trimmed();
    if (name.isEmpty()) {
        emit createFailed(tr("The instance needs a name."));
        return;
    }

    Meta::Index* index = APPLICATION->metadataIndex();
    const QString mcId = spec.value("mcVersion").toString();
    const Meta::VersionList::Ptr games = index->get(QStringLiteral("net.minecraft"));
    // getVersion() would invent an empty entry for a version nobody has heard of.
    if (!games->hasVersion(mcId)) {
        emit createFailed(tr("Minecraft %1 is not in the version list. Wait for the list to load and try again.").arg(mcId));
        return;
    }
    const BaseVersion::Ptr game = games->getVersion(mcId);

    InstanceTask* task = nullptr;
    const QString loaderUid = Catalog::loaderUid(spec.value("loader").toString());
    if (loaderUid.isEmpty()) {
        task = new VanillaCreationTask(game);
    } else {
        const Meta::VersionList::Ptr loaders = index->get(loaderUid);
        const QString loaderVersion = spec.value("loaderVersion").toString();
        if (!loaders->hasVersion(loaderVersion)) {
            emit createFailed(tr("%1 %2 is not in the version list. Wait for the list to load and try again.")
                                  .arg(spec.value("loader").toString(), loaderVersion));
            return;
        }
        task = new VanillaCreationTask(game, loaderUid, loaders->getVersion(loaderVersion));
    }

    // The icon arrives as image://icon/<key>, the same url the interface shows.
    const QUrl iconUrl = spec.value("icon").toUrl();
    QString iconKey = iconUrl.scheme() == QLatin1String("image") ? iconUrl.path().mid(1) : iconUrl.toString();
    if (iconKey.isEmpty() || APPLICATION->icons()->getIconIndex(iconKey) < 0)
        iconKey = QStringLiteral("default");

    task->setName(name);
    task->setIcon(iconKey);
    task->setGroup(spec.value("group").toString());

    Task* staged = APPLICATION->instances()->wrapInstanceTask(task);
    connect(staged, &Task::succeeded, this, [this] {
        InstanceItem* item = m_byId.value(m_createdId);
        finishCreating();
        if (item)
            emit created(item);
        else
            emit createFailed(tr("The instance was made but could not be found in the library."));
    });
    connect(staged, &Task::failed, this, [this](const QString& reason) {
        finishCreating();
        emit createFailed(reason);
    });
    connect(staged, &Task::aborted, this, [this] {
        finishCreating();
        emit createFailed(tr("Creating the instance was cancelled."));
    });
    connect(staged, &Task::finished, staged, &QObject::deleteLater);

    m_creating = true;
    m_createdId.clear();
    emit creatingChanged();
    staged->start();
}

void Library::finishCreating()
{
    if (!m_creating)
        return;
    m_creating = false;
    emit creatingChanged();
}

void Library::activityChangedFor(InstanceItem*)
{
    emit runningChanged();
}

}  // namespace Portal
