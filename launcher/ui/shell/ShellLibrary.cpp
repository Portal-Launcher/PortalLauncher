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

QVariantList toVariants(const QList<InstanceItem*>& items)
{
    QVariantList out;
    out.reserve(items.size());
    for (InstanceItem* item : items)
        out.append(QVariant::fromValue(static_cast<QObject*>(item)));
    return out;
}

}  // namespace

Library::Library(Store* store, QObject* parent) : ItemSource(parent), m_store(store)
{
    m_artNames = QDir(QStringLiteral(":/portal/covers")).entryList({ QStringLiteral("*.png") }, QDir::Files, QDir::Name);
    for (QString& name : m_artNames)
        name.chop(4);
    m_covers = CoverPicker(m_artNames);

    // Average colour of each cover, from tools/dev/cover-colors.ps1.
    QFile colors(QStringLiteral(":/portal/covers/colors.json"));
    if (colors.open(QIODevice::ReadOnly)) {
        const QJsonObject table = QJsonDocument::fromJson(colors.readAll()).object();
        for (auto it = table.begin(); it != table.end(); ++it)
            m_artColors.insert(it.key(), QColor(it.value().toString()));
    }

    // A pile of instances changing in one turn (all icons reloading, details
    // arriving) is announced once.
    m_touchTimer.setSingleShot(true);
    m_touchTimer.setInterval(0);
    connect(&m_touchTimer, &QTimer::timeout, this, &Library::touch);
    m_detailsTimer.setSingleShot(true);
    m_detailsTimer.setInterval(150);
    connect(&m_detailsTimer, &QTimer::timeout, this, &Library::touch);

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

// Follows the instance list. Items that are still there are kept, new ones are
// made, and the ones that are gone are announced before they are deleted so the
// view can let go of them. Nothing is forgotten here: an instance that is not
// in the list right now (a drive that is unplugged) keeps its pin and cover.
void Library::rebuild()
{
    InstanceList* list = APPLICATION->instances();
    QHash<QString, InstanceItem*> old = m_byId;
    QList<InstanceItem*> next;
    QHash<QString, InstanceItem*> index;
    QList<InstanceItem*> added;
    QList<InstanceItem*> replaced;
    next.reserve(list->count());

    for (int i = 0; i < list->count(); i++) {
        BaseInstance* instance = list->at(i);
        InstanceItem* item = old.take(instance->id());
        // An update can rebuild the instance object under the same id.
        if (item && item->instance() != instance) {
            replaced.append(item);
            item = nullptr;
        }
        if (!item) {
            // Back from the recycle bin: what the store knew about it is given back first.
            if (const auto back = m_restoring.take(instance->id()); back.pinned || !back.cover.isEmpty() || back.hasDetails)
                m_store->restore(instance->id(), back);
            item = new InstanceItem(instance, this);
            connect(item, &InstanceItem::changed, this, &Library::touchSoon);
            item->refreshDetails();
            added.append(item);
        }
        next.append(item);
        index.insert(instance->id(), item);
    }

    m_items = next;
    m_byId = index;
    const QList<InstanceItem*> gone = old.values() + replaced;
    for (InstanceItem* item : gone) {
        emit itemRemoving(item);
        item->deleteLater();
    }
    for (InstanceItem* item : std::as_const(added))
        emit itemAdded(item);
    m_revision++;
    emit changed();
    emit runningChanged();
}

void Library::touch()
{
    m_revision++;
    emit changed();
    emit invalidated();
}

void Library::touchSoon()
{
    m_touchTimer.start();
}

void Library::detailsArrived()
{
    m_detailsTimer.start();
}

QList<Listed*> Library::items() const
{
    QList<Listed*> out;
    out.reserve(m_items.size());
    for (InstanceItem* item : m_items)
        out.append(item);
    return out;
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

QUrl Library::defaultCoverFor(const QString& name) const
{
    const QString art = m_covers.baseName(name);
    return art.isEmpty() ? QUrl() : artUrl(art);
}

QColor Library::defaultCoverColorFor(const QString& name) const
{
    const QColor color = artColor(m_covers.baseName(name));
    return color.isValid() ? color : QColor(Qt::transparent);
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
    const QString group = item->group();
    InstanceList* list = APPLICATION->instances();
    const Store::Entry before = m_store->entry(id);
    if (!list->trashInstance(id)) {
        // Nothing was deleted. The list took the instance out of its group on the
        // way, so that is put back, and the person is asked what to do instead.
        list->setInstanceGroup(id, group);
        emit removeBlocked(id, name);
        return;
    }
    // The pin and cover are given back if this is undone.
    m_trashed.append({ id, before });
    m_store->forget(id);
    emit removed(name, true);
}

void Library::removeForGood(QObject* object)
{
    InstanceItem* item = cast(object);
    if (!item || !item->instance() || item->running() || item->launching())
        return;
    const QString name = item->name();
    const QString id = item->instanceId();
    const QString root = item->instance()->instanceRoot();
    APPLICATION->instances()->deleteInstance(id);
    if (QDir(root).exists()) {
        emit removeFailed(name);
        return;
    }
    m_store->forget(id);
    emit removed(name, false);
}

void Library::undoRemove()
{
    if (!m_trashed.isEmpty()) {
        const Trashed back = m_trashed.takeLast();
        m_restoring.insert(back.id, back.entry);
    }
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
