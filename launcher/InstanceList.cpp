// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *  Copyright (C) 2023 TheKodeToad <TheKodeToad@proton.me>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#include "InstanceList.h"

#include <QCollator>
#include <QDateTime>
#include <QLocale>

#include <climits>
#include <utility>

#include "MMCTime.h"
#include "StringUtils.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QDirListing>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMimeData>
#include <QSet>
#include <QFutureWatcher>
#include <QPointer>
#include <QStack>
#include <QTimer>
#include <algorithm>
#include <QUuid>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QPointer>
#include <QtConcurrentRun>
#include <algorithm>
#include "Json.h"

#include "Application.h"
#include "BaseInstance.h"
#include "ExponentialSeries.h"
#include "FileSystem.h"
#include "care/Housekeeper.h"
#include "sandbox/BoxKeeper.h"
#include "SafeNames.h"

#include "InstanceTask.h"
#include "InstanceCopyTask.h"
#include "LaunchController.h"
#include "minecraft/VanillaInstanceCreationTask.h"
#include "modplatform/import_launchers/LauncherImportTask.h"
#include "modplatform/modrinth/shared/ModrinthSharedJoinTask.h"
#include "portalaccount/PlayLedger.h"
#include "SetAside.h"
#include "WatchLock.h"
#include "minecraft/FolderSwap.h"
#include "minecraft/InstanceReady.h"
#include "modplatform/modrinth/shared/ModrinthSharedTurn.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PlayersFiles.h"
#include "minecraft/sync/SyncService.h"
#include "settings/INISettingsObject.h"
#include "settings/InstanceDirList.h"

#ifdef Q_OS_WIN32
#include <windows.h>
#endif

const static int g_GROUP_FILE_FORMAT_VERSION = 1;
// First letter of the staging folders Portal makes. The other launchers of the family use hexadecimal digits only.
const static QLatin1Char g_STAGING_MARK('p');

InstanceList::InstanceList(SettingsObject* settings, const QStringList& instDirs, QObject* parent)
    : QAbstractListModel(parent), m_globalSettings(settings), m_watcher(new QFileSystemWatcher(this))
{
    resumeWatch();

    m_groupRetry.setSingleShot(true);
    connect(&m_groupRetry, &QTimer::timeout, this, &InstanceList::retryGroups);

    connect(this, &InstanceList::instancesChanged, this, &InstanceList::providerUpdated);

    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, &InstanceList::instanceDirContentsChanged);

    m_instDirs = takeFolders(instDirs);
    for (const auto& dir : m_instDirs) {
        m_watcher->addPath(dir);
    }
    // A folder whose drive is not connected: nobody says when it is back, so it is looked for when somebody comes back here.
    if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        connect(app, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state == Qt::ApplicationActive)
                lookForFolders();
        });
    }

    // What an install that was stopped or cut off in an earlier run left in staging (a file can be
    // held when the install is stopped, see dropStaging). Only folders from before this start, so an
    // install already under way is never touched; late and off the window's thread, with the disk quiet.
    // Prism and MultiMC keep theirs in the same place when the instance folder is shared with them, and may be filling
    // one right now, so what has no mark of ours is only cleared when it has been lying there for a week.
    const QDateTime started = QDateTime::currentDateTime();
    const QStringList roots = m_instDirs;
    QTimer::singleShot(45 * 1000, this, [roots, started] {
        (void)QtConcurrent::run([roots, started] {
            for (const QString& root : roots) {
                const QDir staging(FS::PathCombine(root, ".tmp"));
                for (const QFileInfo& left : staging.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden)) {
                    const bool ours = left.fileName().startsWith(g_STAGING_MARK);
                    const QDateTime before = ours ? started : started.addDays(-7);
                    if (left.birthTime().isValid() && left.birthTime() < before && left.lastModified() < before &&
                        FS::deletePath(left.absoluteFilePath()))
                        qDebug() << "Cleared what a stopped install left in" << left.absoluteFilePath();
                }
            }
        });
    });
}

Qt::DropActions InstanceList::supportedDragActions() const
{
    return Qt::MoveAction;
}

Qt::DropActions InstanceList::supportedDropActions() const
{
    return Qt::MoveAction;
}

bool InstanceList::canDropMimeData(const QMimeData* data,
                                   [[maybe_unused]] Qt::DropAction action,
                                   [[maybe_unused]] int row,
                                   [[maybe_unused]] int column,
                                   [[maybe_unused]] const QModelIndex& parent) const
{
    return data != nullptr && data->hasFormat("application/x-instanceid");
}

bool InstanceList::dropMimeData(const QMimeData* data,
                                [[maybe_unused]] Qt::DropAction action,
                                [[maybe_unused]] int row,
                                [[maybe_unused]] int column,
                                [[maybe_unused]] const QModelIndex& parent)
{
    return data != nullptr && data->hasFormat("application/x-instanceid");
}

QStringList InstanceList::mimeTypes() const
{
    auto types = QAbstractListModel::mimeTypes();
    types.push_back("application/x-instanceid");
    return types;
}

QMimeData* InstanceList::mimeData(const QModelIndexList& indexes) const
{
    auto* mimeData = QAbstractListModel::mimeData(indexes);
    if (indexes.size() == 1) {
        auto instanceId = data(indexes[0], InstanceIDRole).toString();
        mimeData->setData("application/x-instanceid", instanceId.toUtf8());
    }
    return mimeData;
}

QStringList InstanceList::getLinkedInstancesById(const QString& id) const
{
    QStringList linkedInstances;
    for (const auto& inst : m_instances) {
        if (inst->isLinkedToInstanceId(id)) {
            linkedInstances.append(inst->id());
        }
    }
    return linkedInstances;
}

int InstanceList::rowCount(const QModelIndex& parent) const
{
    Q_UNUSED(parent);
    return count();
}

QModelIndex InstanceList::index(int row, int column, const QModelIndex& parent) const
{
    Q_UNUSED(parent);
    if (row < 0 || row >= count()) {
        return {};
    }
    return createIndex(row, column, m_instances.at(row).get());
}

QVariant InstanceList::data(const QModelIndex& index, int role) const
{
    if (!index.isValid()) {
        return QVariant();
    }
    auto* pdata = static_cast<MinecraftInstance*>(index.internalPointer());
    switch (role) {
        case InstancePointerRole: {
            QVariant v = QVariant::fromValue((void*)pdata);
            return v;
        }
        case InstanceIDRole: {
            return pdata->id();
        }
        case Qt::EditRole:
        case Qt::DisplayRole: {
            return pdata->name();
        }
        case Qt::AccessibleTextRole: {
            return tr("%1 Instance").arg(pdata->name());
        }
        case Qt::ToolTipRole: {
            QString tip = pdata->instanceRoot();
            if (pdata->lastLaunch() > 0)
                tip += tr("\nLast played: %1")
                           .arg(QLocale().toString(QDateTime::fromMSecsSinceEpoch(pdata->lastLaunch()), QLocale::ShortFormat));
            if (pdata->totalTimePlayed() > 0)
                tip += tr("\nTime played: %1").arg(Time::prettifyDuration(pdata->totalTimePlayed()));
            // Qt re-queries the tooltip constantly while it is visible, so
            // this must not re-read the attachment file every time.
            const auto shareInfo = ModrinthShared::cachedShareInfo(pdata->instanceRoot());
            if (!shareInfo.role.isEmpty()) {
                if (shareInfo.role == QLatin1String("owner"))
                    tip += tr("\nShared with friends (hosting, version %1)")
                               .arg(shareInfo.appliedVersion < 0 ? tr("none") : QString::number(shareInfo.appliedVersion));
                else
                    tip += tr("\nShared pack (joined, version %1)")
                               .arg(shareInfo.appliedVersion < 0 ? tr("none") : QString::number(shareInfo.appliedVersion));
            }
            if (pdata->hasUpdateAvailable()) {
                const QString version = pdata->updateAvailableVersion();
                tip += version.isEmpty() ? tr("\nPack update available") : tr("\nPack update available: %1").arg(version);
            }
            return tip;
        }
        case Qt::DecorationRole: {
            return pdata->iconKey();
        }
        // HACK: see InstanceView.h in gui!
        case GroupRole: {
            return getInstanceGroup(pdata->id());
        }
        default:
            break;
    }
    return QVariant();
}

bool InstanceList::setData(const QModelIndex& index, const QVariant& value, int role)
{
    if (!index.isValid()) {
        return false;
    }
    if (role != Qt::EditRole) {
        return false;
    }
    auto* pdata = static_cast<MinecraftInstance*>(index.internalPointer());
    auto newName = value.toString();
    newName.replace('\n', ' ');
    newName = newName.trimmed();
    newName.truncate(128);
    if (pdata->name() == newName) {
        return true;
    }
    if (newName.isEmpty()) {
        return false;
    }
    pdata->setName(newName);
    return true;
}

Qt::ItemFlags InstanceList::flags(const QModelIndex& index) const
{
    Qt::ItemFlags f;
    if (index.isValid()) {
        f |= (Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable);
    }
    return f;
}

GroupId InstanceList::getInstanceGroup(const InstanceId& id) const
{
    // No getInstanceById validity probe here: this runs per row per paint via
    // GroupRole, and the group index lookup answers the question by itself
    // (an unknown id simply is not in the map).
    auto iter = m_instanceGroupIndex.find(id);
    if (iter != m_instanceGroupIndex.end()) {
        return *iter;
    }
    return {};
}

void InstanceList::setInstanceGroup(const InstanceId& id, GroupId name)
{
    if (name.isEmpty() && !name.isNull()) {
        name = QString();
    }

    auto* inst = getInstanceById(id);
    if (!inst) {
        qDebug() << "Attempt to set a null instance's group";
        return;
    }

    bool changed = false;
    auto iter = m_instanceGroupIndex.find(inst->id());
    if (iter != m_instanceGroupIndex.end()) {
        if (*iter != name) {
            decreaseGroupCount(*iter);
            *iter = name;
            changed = true;
        }
    } else {
        changed = true;
        m_instanceGroupIndex[id] = name;
    }

    if (changed) {
        increaseGroupCount(name);
        auto idx = getInstIndex(inst);
        emit dataChanged(index(idx), index(idx), { GroupRole });
        saveGroupList();
    }
}

QStringList InstanceList::getGroups()
{
    return m_groupDataCache.keys();
}

QString InstanceList::getGroupIconKey(const GroupId& groupName) const
{
    auto iter = m_groupDataCache.find(groupName);
    if (iter != m_groupDataCache.end()) {
        return iter.value().iconKey;
    }
    return {};
}

void InstanceList::setGroupIconKey(const GroupId& groupName, const QString& iconKey)
{
    if (groupName.isEmpty())
        return;

    bool modified = false;
    if (m_groupDataCache.contains(groupName)) {
        if (m_groupDataCache[groupName].iconKey != iconKey) {
            m_groupDataCache[groupName].iconKey = iconKey;
            modified = true;
        }
    } else {
        m_groupDataCache[groupName].iconKey = iconKey;
        modified = true;
    }

    if (modified) {
        saveGroupList();
    }
}

int InstanceList::customOrderRank(const InstanceId& id) const
{
    return m_customOrderRank.value(id, INT_MAX);
}

void InstanceList::rebuildCustomOrderRank()
{
    m_customOrderRank.clear();
    m_customOrderRank.reserve(m_customOrder.size());
    for (int i = 0; i < m_customOrder.size(); i++)
        m_customOrderRank.insert(m_customOrder.at(i), i);
}

void InstanceList::arrangeCustomOrder(const QStringList& displayedIds,
                                      const InstanceId& draggedId,
                                      const GroupId& targetGroup,
                                      const InstanceId& anchorId)
{
    if (draggedId.isEmpty() || draggedId == anchorId || !getInstanceById(draggedId))
        return;

    // Start from where every instance sits right now. When custom sorting is
    // already active that is the stored order; otherwise seed it from what the
    // user is looking at, so the first drag moves exactly one instance.
    const bool alreadyCustom = m_globalSettings->get("InstSortMode").toString() == "Custom";
    QStringList order;
    QSet<QString> seen;
    for (const auto& id : (alreadyCustom ? std::as_const(m_customOrder) : displayedIds)) {
        if (m_instanceSet.contains(id) && !seen.contains(id)) {
            order.append(id);
            seen.insert(id);
        }
    }
    // Instances the seed missed (hidden by the search filter, or added since):
    // give them a stable spot at the end, in name order.
    QList<BaseInstance*> unranked;
    for (auto& inst : m_instances) {
        if (!seen.contains(inst->id()))
            unranked.append(inst.get());
    }
    if (!unranked.isEmpty()) {
        const QCollator collator = StringUtils::naturalCollator();
        std::sort(unranked.begin(), unranked.end(),
                  [&collator](BaseInstance* a, BaseInstance* b) { return collator.compare(a->name(), b->name()) < 0; });
        for (auto* inst : unranked)
            order.append(inst->id());
    }

    setInstanceGroup(draggedId, targetGroup);  // no-op when the group did not change

    order.removeAll(draggedId);
    int at = anchorId.isEmpty() ? -1 : static_cast<int>(order.indexOf(anchorId));
    if (at < 0) {
        // No anchor: place it after the last member of its new group. Only the
        // relative order inside a group matters to the view, so the very end
        // works fine when the group has no other members.
        at = static_cast<int>(order.size());
        for (int i = static_cast<int>(order.size()) - 1; i >= 0; i--) {
            if (getInstanceGroup(order.at(i)) == targetGroup) {
                at = i + 1;
                break;
            }
        }
    }
    order.insert(at, draggedId);

    // The ones that are not here now go after the one they came after.
    for (int i = 0; i < m_customOrder.size(); i++) {
        const QString& id = m_customOrder.at(i);
        if (!alreadyCustom || order.contains(id) || m_deleted.contains(id))
            continue;
        order.insert(i == 0 ? 0 : order.indexOf(m_customOrder.at(i - 1)) + 1, id);
    }

    m_customOrder = order;
    rebuildCustomOrderRank();
    if (!alreadyCustom)
        m_globalSettings->set("InstSortMode", "Custom");
    saveGroupList();
    if (count() > 0)
        emit dataChanged(index(0), index(count() - 1));  // empty roles: make the proxy re-sort everything
}

void InstanceList::deleteGroup(const GroupId& name)
{
    m_groupDataCache.remove(name);
    m_collapsedGroups.remove(name);

    bool removed = false;
    qDebug() << "Delete group" << name;
    for (auto& instance : m_instances) {
        const QString& instID = instance->id();
        const QString instGroupName = getInstanceGroup(instID);
        if (instGroupName == name) {
            m_instanceGroupIndex.remove(instID);
            qDebug() << "Remove" << instID << "from group" << name;
            removed = true;
            auto idx = getInstIndex(instance.get());
            if (idx >= 0) {
                emit dataChanged(index(idx), index(idx), { GroupRole });
            }
        }
    }
    if (removed) {
        saveGroupList();
    }
}

void InstanceList::renameGroup(const QString& src, const QString& dst)
{
    m_groupDataCache[dst].iconKey = m_groupDataCache[src].iconKey;
    m_groupDataCache.remove(src);

    if (m_collapsedGroups.remove(src)) {
        m_collapsedGroups.insert(dst);
    }

    bool modified = false;
    qDebug() << "Rename group" << src << "to" << dst;
    for (auto& instance : m_instances) {
        const QString& instID = instance->id();
        const QString instGroupName = getInstanceGroup(instID);
        if (instGroupName == src) {
            m_instanceGroupIndex[instID] = dst;
            increaseGroupCount(dst);
            qDebug() << "Set" << instID << "group to" << dst;
            modified = true;
            auto idx = getInstIndex(instance.get());
            if (idx >= 0) {
                emit dataChanged(index(idx), index(idx), { GroupRole });
            }
        }
    }
    if (modified) {
        saveGroupList();
    }
}

bool InstanceList::isGroupCollapsed(const QString& group)
{
    return m_collapsedGroups.contains(group);
}

bool InstanceList::trashInstance(const InstanceId& id)
{
    auto* inst = getInstanceById(id);
    if (!inst) {
        qWarning() << "Cannot trash instance" << id << ". No such instance is present (deleted externally?).";
        return false;
    }

    if (FolderSwap::underWay(inst->instanceRoot())) {
        qWarning() << "Not deleting" << id << "while it is being updated.";
        return false;
    }

    QString cachedGroupId = m_instanceGroupIndex[id];

    qDebug() << "Will trash instance" << id;
    QString trashedLoc;

    if (m_instanceGroupIndex.remove(id) != 0) {
        decreaseGroupCount(cachedGroupId);
        saveGroupList();
    }

    if (!FS::trash(inst->instanceRoot(), &trashedLoc)) {
        qWarning() << "Trash of instance" << id << "has not been completely successful...";
        return false;
    }

    Care::Housekeeper::forget(inst->instanceRoot());
    Sandbox::Keeper::lookIn(5000);
    qDebug() << "Instance" << id << "has been trashed by the launcher.";
    m_deleted.insert(id);
    if (auto* sync = Sync::Service::instance())
        sync->forget(id);
    m_trashHistory.push({ id, inst->instanceRoot(), trashedLoc, cachedGroupId });

    // Also trash all of its shortcuts; we remove the shortcuts if trash fails since it is invalid anyway
    for (const auto& [name, filePath, target] : inst->shortcuts()) {
        if (!FS::trash(filePath, &trashedLoc)) {
            qWarning() << "Trash of shortcut" << name << "at path" << filePath << "for instance" << id
                       << "has not been successful, trying to delete it instead...";
            if (!FS::deletePath(filePath)) {
                qWarning() << "Deletion of shortcut" << name << "at path" << filePath << "for instance" << id
                           << "has not been successful, given up...";
            } else {
                qDebug() << "Shortcut" << name << "at path" << filePath << "for instance" << id << "has been deleted by the launcher.";
            }
            continue;
        }
        qDebug() << "Shortcut" << name << "at path" << filePath << "for instance" << id << "has been trashed by the launcher.";
        m_trashHistory.top().shortcuts.append({ { name, filePath, target }, trashedLoc });
    }

    return true;
}

bool InstanceList::trashedSomething() const
{
    return !m_trashHistory.empty();
}

bool InstanceList::undoTrashInstance()
{
    if (m_trashHistory.empty()) {
        qWarning() << "Nothing to recover from trash.";
        return true;
    }

    auto top = m_trashHistory.pop();

    while (QDir(top.path).exists()) {
        top.id += "1";
        top.path += "1";
    }

    if (!QFile(top.trashPath).rename(top.path)) {
        qWarning() << "Moving" << top.trashPath << "back to" << top.path << "failed!";
        return false;
    }
    m_deleted.remove(top.id);
    qDebug() << "Moving" << top.trashPath << "back to" << top.path;

    bool ok = true;
    for (const auto& [data, trashPath] : top.shortcuts) {
        if (QDir(data.filePath).exists()) {
            // Don't try to append 1 here as the shortcut may have suffixes like .app, just warn and skip it
            qWarning() << "Shortcut" << trashPath << "original directory" << data.filePath << "already exists!";
            ok = false;
            continue;
        }
        if (!QFile(trashPath).rename(data.filePath)) {
            qWarning() << "Moving shortcut from" << trashPath << "back to" << data.filePath << "failed!";
            ok = false;
            continue;
        }
        qDebug() << "Moving shortcut from" << trashPath << "back to" << data.filePath;
    }

    m_instanceGroupIndex[top.id] = top.groupName;
    increaseGroupCount(top.groupName);

    saveGroupList();
    emit instancesChanged();
    return ok;
}

void InstanceList::deleteInstance(const InstanceId& id)
{
    auto* inst = getInstanceById(id);
    if (!inst) {
        qWarning() << "Cannot delete instance" << id << ". No such instance is present (deleted externally?).";
        return;
    }

    if (FolderSwap::underWay(inst->instanceRoot())) {
        qWarning() << "Not deleting" << id << "while it is being updated.";
        return;
    }

    QString cachedGroupId = m_instanceGroupIndex[id];

    if (m_instanceGroupIndex.remove(id) != 0) {
        decreaseGroupCount(cachedGroupId);
        saveGroupList();
    }

    qDebug() << "Will delete instance" << id;
    if (!FS::deletePath(inst->instanceRoot())) {
        qWarning() << "Deletion of instance" << id << "has not been completely successful...";
        return;
    }
    Care::Housekeeper::forget(inst->instanceRoot());
    Sandbox::Keeper::lookIn(5000);

    qDebug() << "Instance" << id << "has been deleted by the launcher.";
    m_deleted.insert(id);
    if (auto* sync = Sync::Service::instance())
        sync->forget(id);

    for (const auto& [name, filePath, target] : inst->shortcuts()) {
        if (!FS::deletePath(filePath)) {
            qWarning() << "Deletion of shortcut" << name << "at path" << filePath << "for instance" << id << "has not been successful...";
            continue;
        }
        qDebug() << "Shortcut" << name << "at path" << filePath << "for instance" << id << "has been deleted by the launcher.";
    }
}

namespace {
QMap<InstanceId, InstanceLocator> getIdMapping(const std::vector<std::unique_ptr<MinecraftInstance>>& list)
{
    QMap<InstanceId, InstanceLocator> out;
    int i = 0;
    for (const auto& item : list) {
        auto id = item->id();
        if (out.contains(id)) {
            qWarning() << "Duplicate ID" << id << "in instance list";
        }
        out[id] = std::make_pair(item.get(), i);
        i++;
    }
    return out;
}
}  // namespace

InstanceList::Discovery InstanceList::scanInstanceDirs(const QStringList& dirs, bool log)
{
    Discovery found;
    found.dirs = dirs;
    for (const auto& rootDir : dirs) {
        qInfo() << "Discovering instances in" << rootDir;
        QDirIterator iter(rootDir, QDir::Dirs | QDir::NoDot | QDir::NoDotDot | QDir::Readable | QDir::Hidden, QDirIterator::FollowSymlinks);
        while (iter.hasNext()) {
            QString subDir = iter.next();
            QFileInfo dirInfo(subDir);
            if (FS::isUnfinished(dirInfo.fileName()) || !QFileInfo(FS::PathCombine(subDir, "instance.cfg")).exists())
                continue;
            // if it is a symlink, ignore it if it goes to ANY configured instance
            if (dirInfo.isSymLink()) {
                QFileInfo targetInfo(dirInfo.symLinkTarget());
                QString targetCanonical = targetInfo.canonicalFilePath();
                bool pointsIntoAnyRoot = std::ranges::any_of(dirs, [&targetCanonical](const QString& otherRoot) {
                    return SafeNames::isInside(otherRoot, targetCanonical);
                });
                if (pointsIntoAnyRoot) {
                    qDebug() << "Ignoring symlink" << subDir << "that leads into a configured instance root";
                    continue;
                }
            }
            auto id = dirInfo.fileName();
            if (found.roots.contains(id)) {
                qWarning() << "Duplicate instance ID" << id << "found in" << rootDir << "- already claimed by" << found.roots.value(id)
                           << ". Skipping.";
                found.twins.append({ id, rootDir });
                continue;
            }
            found.roots[id] = rootDir;
            found.ids.append(id);
            if (log)
                qInfo() << "Found instance ID" << id << "in" << rootDir;
        }
    }
    return found;
}

QList<InstanceId> InstanceList::adoptDiscovery(const Discovery& found)
{
    m_instanceRootDirMap = found.roots;
    m_instanceSet = QSet<QString>(found.ids.begin(), found.ids.end());
    m_instancesProbed = true;
    m_twins = found.twins;
    if (std::ranges::any_of(m_twins, [this](const auto& twin) { return !m_twinsTold.contains(twin.first); }))
        emit twinsFound();
    return found.ids;
}

QList<InstanceList::Twin> InstanceList::takeTwins()
{
    QList<Twin> news;
    for (const auto& twin : std::as_const(m_twins)) {
        const InstanceId id = twin.first;
        if (m_twinsTold.contains(id))
            continue;
        m_twinsTold.insert(id);
        QString shown = rootDirOf(id);
        QString hidden = twin.second;
        // One that was in the list already stays there when a folder before its own comes back.
        if (const auto* inst = getInstanceById(id); inst && QFileInfo(inst->instanceRoot()).absolutePath() == hidden)
            std::swap(shown, hidden);
        news.append({ FS::PathCombine(shown, id), FS::PathCombine(hidden, id) });
    }
    return news;
}

QList<InstanceId> InstanceList::discoverInstances()
{
    return adoptDiscovery(scanInstanceDirs(m_instDirs, true));
}

QString InstanceList::rootDirOf(const InstanceId& id) const
{
    return m_instanceRootDirMap.value(id, primaryDir());
}

InstanceList::InstListError InstanceList::loadList()
{
    // A load in steps that is under way is overtaken: everything is here when this returns.
    const bool wasStepping = m_stepping;
    // A look at the folders that is under way began before this one, and would take away what came in since.
    if (m_scanRunning)
        m_scanAgain = true;
    m_stepQueue.clear();
    m_stepping = false;
    const InstListError result = applyDiscovered(discoverInstances(), true);
    if (wasStepping)
        emit loaded();
    return result;
}

InstanceList::InstListError InstanceList::applyDiscovered(const QList<InstanceId>& ids, bool log)
{
    auto existingIds = getIdMapping(m_instances);

    std::vector<std::unique_ptr<MinecraftInstance>> newList;

    for (auto& id : ids) {
        if (existingIds.contains(id)) {
            existingIds.remove(id);
            if (log)
                qInfo() << "Should keep and soft-reload" << id;
        } else {
            std::unique_ptr<MinecraftInstance> instPtr = loadInstance(id);
            if (instPtr) {
                newList.push_back(std::move(instPtr));
            }
        }
    }

    // TODO: looks like a general algorithm with a few specifics inserted. Do something about it.
    if (!existingIds.isEmpty()) {
        // get the list of removed instances and sort it by their original index, from last to first
        auto deadList = existingIds.values();
        auto orderSortPredicate = [](const InstanceLocator& a, const InstanceLocator& b) -> bool { return a.second > b.second; };
        std::ranges::sort(deadList, orderSortPredicate);
        // remove the contiguous ranges of rows
        int frontBookmark = -1;
        int backBookmark = -1;
        int currentItem = -1;
        auto removeNow = [this, &frontBookmark, &backBookmark, &currentItem]() {
            letGo(frontBookmark, backBookmark);
            frontBookmark = -1;
            backBookmark = currentItem;
        };
        for (auto& removedItem : deadList) {
            currentItem = removedItem.second;
            if (backBookmark == -1) {
                // no bookmark yet
                backBookmark = currentItem;
            } else if (currentItem == frontBookmark - 1) {
                // part of contiguous sequence, continue
            } else {
                // seam between previous and current item
                removeNow();
            }
            frontBookmark = currentItem;
        }
        if (backBookmark != -1) {
            removeNow();
        }
    }
    if (!newList.empty()) {
        add(newList);
    }
    m_dirty = false;
    updateTotalPlayTime();
    return NoError;
}

void InstanceList::letGo(int first, int last)
{
    beginRemoveRows(QModelIndex(), first, last);
    const auto from = m_instances.begin() + first;
    const auto to = m_instances.begin() + last + 1;
    for (auto it = from; it != to; ++it)
        (*it)->invalidate();
    m_gone.insert(m_gone.end(), std::make_move_iterator(from), std::make_move_iterator(to));
    m_instances.erase(from, to);
    endRemoveRows();
}

// ---- loading without holding the interface up

void InstanceList::loadListLater()
{
    m_stepping = true;
    m_stepScanned = false;
    m_stepQueue.clear();
    scanLater();
}

void InstanceList::releaseLoading()
{
    if (m_stepReleased)
        return;
    m_stepReleased = true;
    if (m_stepping && m_stepScanned)
        loadStep();
}

void InstanceList::finishLoading()
{
    if (m_stepping)
        loadList();
}

// Walks the instance folders on another thread. With a thousand instances that is a
// thousand folders to look into, which is too long to leave the window frozen for.
void InstanceList::scanLater()
{
    if (m_scanRunning) {
        m_scanAgain = true;
        return;
    }
    m_scanRunning = true;
    QPointer<InstanceList> self(this);
    (void)QtConcurrent::run([self, dirs = m_instDirs] {
        const Discovery found = scanInstanceDirs(dirs, false);
        QMetaObject::invokeMethod(
            qApp,
            [self, found] {
                if (self)
                    self->scanArrived(found);
            },
            Qt::QueuedConnection);
    });
}

void InstanceList::scanArrived(const Discovery& found)
{
    m_scanRunning = false;
    // The folders changed again, or were swapped for others, while this one was on its way.
    if (m_scanAgain || found.dirs != m_instDirs) {
        m_scanAgain = false;
        scanLater();
        return;
    }
    if (m_stepping) {
        if (m_stepScanned)
            return;
        m_stepScanned = true;
        QSet<InstanceId> have;
        for (const auto& instance : m_instances)
            have.insert(instance->id());
        m_stepQueue.clear();
        for (const InstanceId& id : adoptDiscovery(found)) {
            if (!have.contains(id))
                m_stepQueue.append(id);
        }
        if (m_stepReleased)
            loadStep();
        return;
    }
    // Somebody is in the middle of changing the folders; resumeWatch() loads when they are done.
    if (m_watchLevel != 1)
        return;
    applyDiscovered(adoptDiscovery(found), false);
}

// A few instances, then back to the event loop so the window keeps drawing.
void InstanceList::loadStep()
{
    if (!m_stepping)
        return;
    QElapsedTimer spent;
    spent.start();
    std::vector<std::unique_ptr<MinecraftInstance>> batch;
    while (!m_stepQueue.isEmpty() && spent.elapsed() < 6) {
        const InstanceId id = m_stepQueue.takeFirst();
        if (!QFileInfo::exists(FS::PathCombine(rootDirOf(id), id, "instance.cfg")))
            continue;
        if (auto instance = loadInstance(id))
            batch.push_back(std::move(instance));
    }
    if (!batch.empty())
        add(batch);
    if (!m_stepQueue.isEmpty()) {
        QTimer::singleShot(0, this, &InstanceList::loadStep);
        return;
    }
    m_stepping = false;
    updateTotalPlayTime();
    emit loaded();
    // Whatever changed on disk while this was going on is picked up by a fresh look.
    if (m_dirty) {
        m_dirty = false;
        scanLater();
    }
}

void InstanceList::updateTotalPlayTime()
{
    m_totalPlayTime = 0;
    for (const auto& itr : m_instances) {
        if (itr->countTimePlayed()) {
            m_totalPlayTime += itr->totalTimePlayed();
        }
    }
}

void InstanceList::saveNow()
{
    for (auto& item : m_instances) {
        item->saveNow();
    }
}

void InstanceList::add(std::vector<std::unique_ptr<MinecraftInstance>>& t)
{
    beginInsertRows(QModelIndex(), count(), static_cast<int>(count() + t.size() - 1));
    for (auto& ptr : t) {
        MinecraftInstance* inst = ptr.get();
        m_instances.push_back(std::move(ptr));
        connect(inst, &MinecraftInstance::propertiesChanged, this, [this, inst]() { propertiesChanged(inst); });
    }
    endInsertRows();
}

void InstanceList::resumeWatch()
{
    if (m_watchLevel > 0) {
        qWarning() << "Bad suspend level resume in instance list";
        return;
    }
    m_watchLevel++;
    if (m_watchLevel > 0 && m_dirty) {
        loadList();
    }
}

void InstanceList::suspendWatch()
{
    m_watchLevel--;
}

void InstanceList::providerUpdated()
{
    m_dirty = true;
    if (m_watchLevel == 1) {
        loadList();
    }
}

MinecraftInstance* InstanceList::getInstanceById(const QString& instId) const
{
    if (instId.isEmpty()) {
        return nullptr;
    }
    for (const auto& inst : m_instances) {
        if (inst->id() == instId || inst->uuid() == instId) {
            return inst.get();
        }
    }
    return nullptr;
}

MinecraftInstance* InstanceList::getInstanceByManagedName(const QString& managedName) const
{
    if (managedName.isEmpty()) {
        return {};
    }

    for (const auto& instance : m_instances) {
        if (instance->getManagedPackName() == managedName) {
            return instance.get();
        }
    }

    return {};
}

QModelIndex InstanceList::getInstanceIndexById(const QString& id) const
{
    return index(getInstIndex(getInstanceById(id)));
}

int InstanceList::getInstIndex(MinecraftInstance* inst) const
{
    int count = this->count();
    for (int i = 0; i < count; i++) {
        if (inst == m_instances.at(i).get()) {
            return i;
        }
    }
    return -1;
}

void InstanceList::propertiesChanged(MinecraftInstance* inst)
{
    int i = getInstIndex(inst);
    if (i != -1) {
        emit dataChanged(index(i), index(i));
        updateTotalPlayTime();
    }
}

std::unique_ptr<MinecraftInstance> InstanceList::loadInstance(const InstanceId& id)
{
    if (!m_groupsLoaded) {
        loadGroupList();
    }

    auto instanceRoot = FS::PathCombine(rootDirOf(id), id);
    // An update that was interrupted: its old files go back before anything here is read. What cannot go back yet is
    // tried again before the game starts.
    if (const QString why = FolderSwap::settle(instanceRoot); !why.isEmpty())
        qWarning() << id << ":" << why;
    auto instanceSettings = std::make_unique<INISettingsObject>(FS::PathCombine(instanceRoot, "instance.cfg"));

    instanceSettings->registerSetting("InstanceType", "");
    // Instances another launcher made have no uuid. Saving one here would write each
    // instance.cfg in turn on the thread the window draws on, so it is written on a worker.
    instanceSettings->registerSetting("uuid", QString());
    // Empty may also mean that the file cannot be read right now, and then the instance has one: shortcuts start it by that.
    if (instanceSettings->isRead() && instanceSettings->get("uuid").toString().isEmpty())
        instanceSettings->setInBackground("uuid", QUuid::createUuid().toString(QUuid::Id128));

    const QString instType = instanceSettings->get("InstanceType").toString();
    if (!instType.isEmpty() && instType != "OneSix") {
        qDebug() << "Instance " << id << "has invalid type" << instType;
        return nullptr;
    }

    auto inst = std::make_unique<MinecraftInstance>(m_globalSettings, std::move(instanceSettings), instanceRoot);
    // One that was finished but for the name and the version.
    if (InstanceReady::takeUpdate(inst.get()))
        FolderSwap::finish(instanceRoot);
    qDebug() << "Loaded instance" << inst->name() << "from" << inst->instanceRoot();

    auto shortcut = inst->shortcuts();
    if (!shortcut.isEmpty()) {
        qDebug() << "Loaded" << shortcut.size() << "shortcut(s) for instance" << inst->name();
    }

    return inst;
}

void InstanceList::increaseGroupCount(const QString& group)
{
    if (group.isEmpty()) {
        return;
    }

    ++m_groupDataCache[group].refs;
}

void InstanceList::decreaseGroupCount(const QString& group)
{
    if (group.isEmpty()) {
        return;
    }

    if (--m_groupDataCache[group].refs < 1) {
        m_groupDataCache.remove(group);
        m_collapsedGroups.remove(group);
    }
}

void InstanceList::saveGroupList()
{
    qDebug() << "Will save group list now.";
    if (!m_instancesProbed) {
        qDebug() << "Group saving prevented because we don't know the full list of instances yet.";
        return;
    }

    if (!m_groupFile.ready([this](const QByteArray& data) { return takeInGroups(data); })) {
        qWarning() << "The groups cannot be read yet, so they are not written either.";
        m_groupsUnsaved = true;
        m_groupRetry.start(2000);
        return;
    }

    QMap<QString, QSet<QString>> reverseGroupMap;
    for (auto iter = m_instanceGroupIndex.begin(); iter != m_instanceGroupIndex.end(); iter++) {
        const QString& id = iter.key();
        const QString& group = iter.value();
        if (group.isEmpty()) {
            continue;
        }
        reverseGroupMap[group].insert(id);
    }

    QJsonObject toplevel;
    toplevel.insert("formatVersion", QJsonValue(QString("1")));
    QJsonObject groupsArr;
    for (auto iter = reverseGroupMap.begin(); iter != reverseGroupMap.end(); iter++) {
        auto list = iter.value();
        const auto& name = iter.key();
        QJsonObject groupObj;
        QJsonArray instanceArr;
        groupObj.insert("hidden", QJsonValue(m_collapsedGroups.contains(name)));
        groupObj.insert("icon", QJsonValue(m_groupDataCache.value(name, {}).iconKey));
        for (const auto& item : list) {
            instanceArr.append(QJsonValue(item));
        }
        groupObj.insert("instances", instanceArr);
        groupsArr.insert(name, groupObj);
    }
    toplevel.insert("groups", groupsArr);
    // drag-to-arrange order (used when the sorting mode is Custom)
    if (!m_customOrder.isEmpty()) {
        QJsonArray orderArr;
        for (const auto& id : m_customOrder) {
            // One that merely is not here (a drive that is not plugged in) keeps its place.
            if (m_instanceSet.contains(id) || !m_deleted.contains(id))
                orderArr.append(QJsonValue(id));
        }
        toplevel.insert("customOrder", orderArr);
    }
    // empty string represents ungrouped "group"
    if (m_collapsedGroups.contains("")) {
        QJsonObject ungrouped;
        ungrouped.insert("hidden", QJsonValue(true));
        toplevel.insert("ungrouped", ungrouped);
    }
    QJsonDocument doc(toplevel);
    const bool nothingToSay = m_instanceGroupIndex.isEmpty() && m_customOrder.isEmpty() && m_collapsedGroups.isEmpty();
    if (nothingToSay && m_groupFile.state() == KeptFile::State::Missing) {
        // An empty file here would hide the one an older launcher keeps in the instances folder.
        m_groupsUnsaved = false;
        return;
    }
    const QString why = m_groupFile.write(doc.toJson());
    m_groupsUnsaved = !why.isEmpty();
    if (m_groupsUnsaved) {
        qCritical() << "Failed to write instance group file, trying again later:" << why;
        m_groupRetry.start(5000);
    } else {
        qDebug() << "Group list saved.";
    }
}

void InstanceList::loadGroupList()
{
    qDebug() << "Will load group list now.";

    m_groupFile = KeptFile(QDir::current().filePath("instgroups.json"), tr("It could not be read, so instances show without their groups."));
    m_groupsLoaded = true;

    m_instanceGroupIndex.clear();
    m_groupDataCache.clear();
    m_collapsedGroups.clear();
    m_customOrder.clear();
    rebuildCustomOrderRank();

    if (const auto data = m_groupFile.read()) {
        bool newer = false;
        if (!takeInGroups(*data, &newer)) {
            // Nothing wrong with it. Left alone until something has to be saved, and kept aside then without another word.
            if (newer) {
                SetAside::newer(m_groupFile.path(), tr("Instances show without the groups in it. Once a group is saved here, the file is kept next to it under another name."));
                m_groupFile = KeptFile(m_groupFile.path());
            } else {
                m_groupFile.damaged();
            }
        } else
            qDebug() << "Group list loaded.";
        return;
    }
    if (m_groupFile.state() == KeptFile::State::Unreadable) {
        SetAside::waiting(m_groupFile.path(), tr("Your groups are in it. Another program may have it open; Portal keeps trying."));
        m_groupRetry.start(2000);
        return;
    }

    // If there's no group file, try the legacy location.
    KeptFile legacy(FS::PathCombine(primaryDir(), "instgroups.json"));
    if (const auto data = legacy.read(); data && takeInGroups(*data)) {
        qInfo() << "Migrating instance groups from legacy location" << legacy.path();
        saveGroupList();
    }
}

// A file that could not be read, or a change that could not be saved.
void InstanceList::retryGroups()
{
    if (m_groupsUnsaved) {
        saveGroupList();
        return;
    }
    if (!m_groupFile.tryAgain([this](const QByteArray& data) { return takeInGroups(data); })) {
        m_groupRetry.start(5000);
        return;
    }
    if (count() > 0)
        emit dataChanged(index(0), index(count() - 1), { GroupRole });
    emit instancesChanged();
}

// Puts what the file says under what is here already: an instance that was given a group meanwhile keeps that one.
// False when the file is not a list of groups.
bool InstanceList::takeInGroups(const QByteArray& jsonData, bool* newer)
{
    auto jsonDoc = Json::requireObject(jsonData);

    // if the json was bad or its root wasn't an object, fail
    if (!jsonDoc) {
        qCritical() << QString("Failed to parse instance group file: %1").arg(jsonDoc.error()).toUtf8();
        return false;
    }

    const auto& rootObj = jsonDoc.value();

    // Make sure the format version matches, otherwise fail.
    if (const int version = rootObj.value("formatVersion").toVariant().toInt(); version != g_GROUP_FILE_FORMAT_VERSION) {
        if (newer)
            *newer = version > g_GROUP_FILE_FORMAT_VERSION;
        return false;
    }

    // drag-to-arrange order; optional, parsed before the groups so a broken
    // groups object cannot wipe it
    QSet<QString> orderSeen(m_customOrder.begin(), m_customOrder.end());
    for (auto value : rootObj.value("customOrder").toArray()) {
        const QString id = value.toString();
        if (!id.isEmpty() && !orderSeen.contains(id)) {
            m_customOrder.append(id);
            orderSeen.insert(id);
        }
    }
    rebuildCustomOrderRank();

    // Get the groups. if it's not an object, fail
    if (!rootObj.value("groups").isObject()) {
        qWarning() << "Invalid group list JSON: 'groups' should be an object.";
        return false;
    }

    QJsonObject groupMapping = rootObj.value("groups").toObject();
    for (auto iter = groupMapping.begin(); iter != groupMapping.end(); iter++) {
        QString groupName = iter.key();
        if (groupName.isEmpty()) {
            qWarning() << "Redundant empty group found";
            continue;
        }
        if (!iter.value().isObject()) {
            qWarning() << QString("Group '%1' in the group list should be an object").arg(groupName).toUtf8();
            continue;
        }

        QJsonObject groupObj = iter.value().toObject();
        if (!groupObj.value("instances").isArray()) {
            qWarning() << QString("Group '%1' in the group list is invalid. It should contain an array called 'instances'.")
                              .arg(groupName)
                              .toUtf8();
            continue;
        }

        auto hidden = groupObj.value("hidden").toBool(false);
        if (hidden) {
            m_collapsedGroups.insert(groupName);
        }

        auto icon = groupObj.value("icon").toString("");
        if (auto& known = m_groupDataCache[groupName]; known.iconKey.isEmpty())
            known.iconKey = icon;

        QJsonArray instancesArray = groupObj.value("instances").toArray();
        for (auto value : instancesArray) {
            const QString id = value.toString();
            if (m_instanceGroupIndex.contains(id))
                continue;
            m_instanceGroupIndex[id] = groupName;
            increaseGroupCount(groupName);
        }
    }

    bool ungroupedHidden = false;
    if (rootObj.value("ungrouped").isObject()) {
        ungroupedHidden = rootObj.value("ungrouped").toObject().value("hidden").toBool(false);
    }
    if (ungroupedHidden) {
        // empty string represents ungrouped "group"
        m_collapsedGroups.insert("");
    }
    return true;
}

// Something in an instance folder changed (an instance added, removed or renamed by
// anyone). The folders are read again off the main thread; only what differs is then
// loaded or dropped here.
void InstanceList::instanceDirContentsChanged(const QString& path)
{
    // The watcher lets go of a folder that is gone.
    if (!m_watcher->directories().contains(path))
        lookForFolders();
    noteChange();
}

void InstanceList::noteChange()
{
    m_dirty = true;
    if (m_stepping)
        return;
    if (m_watchLevel == 1)
        scanLater();
}

void InstanceList::on_InstFolderChanged([[maybe_unused]] const Setting& setting, [[maybe_unused]] const QVariant& value)
{
    QString instDir = m_globalSettings->get("InstanceDir").toString();
    const QStringList additionalDirs = InstanceDirList::read(m_globalSettings->get("AdditionalInstanceDirs"));

    const QStringList newDirs = takeFolders(QStringList{ instDir } + additionalDirs);

    if (newDirs != m_instDirs) {
        if (m_groupsLoaded) {
            saveGroupList();
        }
        for (const auto& dir : m_instDirs) {
            m_watcher->removePath(dir);
        }
        m_instDirs = newDirs;
        for (const auto& dir : m_instDirs) {
            m_watcher->addPath(dir);
        }
        m_groupsLoaded = false;
        if (count() > 0)
            letGo(0, count() - 1);
        emit instancesChanged();
    }
    emit foldersChanged();
}

// The folders of these that are there, made if need be, as the file system calls them. The first is the main one. What is
// not there is remembered, for lookForFolders() and for telling the player.
QStringList InstanceList::takeFolders(const QStringList& wanted)
{
    m_missingMain.clear();
    m_missingDirs.clear();
    m_lostDirs.clear();
    QStringList there;
    for (qsizetype i = 0; i < wanted.size(); i++) {
        const QString& dir = wanted.at(i);
        if (dir.isEmpty()) {
            continue;
        }
        QDir::current().mkpath(dir);
        // NOTE: canonicalPath requires the path to exist. Do not move this above the creation block!
        const QString canonical = QDir(dir).canonicalPath();
        if (canonical.isEmpty()) {
            qWarning() << "The instance folder" << dir << "is not there";
            m_missingDirs << dir;
            if (i == 0) {
                m_missingMain = dir;
            }
        } else if (!there.contains(canonical)) {
            there << canonical;
        }
    }
    return there;
}

QString InstanceList::missingMainDir() const
{
    if (!m_missingMain.isEmpty())
        return m_missingMain;
    const QString folder = primaryDir();
    return m_lostDirs.contains(folder) && !m_watcher->directories().contains(folder) ? folder : QString();
}

// Folders that were not there when they were asked for, or that went away since (a drive pulled out). A network path that
// does not answer can take many seconds, so another thread looks.
void InstanceList::lookForFolders()
{
    QStringList asked = m_missingDirs;
    const QStringList watched = m_watcher->directories();
    for (const QString& dir : std::as_const(m_instDirs)) {
        if (!watched.contains(dir))
            asked.append(dir);
    }
    if (asked.isEmpty() || m_looking)
        return;
    m_looking = true;
    QPointer<InstanceList> self(this);
    (void)QtConcurrent::run([self, asked] {
        QHash<QString, QString> there;
        for (const QString& dir : asked) {
            if (const QString canonical = QDir(dir).canonicalPath(); !canonical.isEmpty())
                there.insert(dir, canonical);
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, asked, there] {
                if (self)
                    self->takeLook(asked, there);
            },
            Qt::QueuedConnection);
    });
}

void InstanceList::takeLook(const QStringList& asked, const QHash<QString, QString>& there)
{
    m_looking = false;
    bool news = false;
    for (const QString& dir : asked) {
        const QString canonical = there.value(dir);
        if (m_missingDirs.contains(dir)) {
            if (canonical.isEmpty())
                continue;
            qInfo() << "The instance folder" << dir << "is there now";
            m_missingDirs.removeAll(dir);
            if (dir == m_missingMain) {
                m_missingMain.clear();
                m_instDirs.removeAll(canonical);
                m_instDirs.prepend(canonical);
            } else if (!m_instDirs.contains(canonical)) {
                m_instDirs.append(canonical);
            }
            m_watcher->addPath(canonical);
            news = true;
        } else if (m_instDirs.contains(dir)) {
            if (canonical.isEmpty()) {
                if (!m_lostDirs.contains(dir)) {
                    qWarning() << "The instance folder" << dir << "is gone";
                    m_lostDirs.append(dir);
                    news = true;
                }
            } else {
                const bool wasLost = m_lostDirs.removeAll(dir) > 0;
                if (m_watcher->addPath(dir) || wasLost)
                    news = true;
            }
        }
    }
    if (news) {
        emit foldersChanged();
        noteChange();
    }
    emit foldersLookedFor();
}

void InstanceList::on_GroupStateChanged(const QString& group, bool collapsed)
{
    qDebug() << "Group" << group << (collapsed ? "collapsed" : "expanded");
    if (collapsed) {
        m_collapsedGroups.insert(group);
    } else {
        m_collapsedGroups.remove(group);
    }
    saveGroupList();
}

namespace {

// Drops a staging folder. A file in it that was just written can still be held for a moment (a
// download closing, a virus scanner reading it), and a try then stops at that file and leaves
// everything after it; it is tried again a few times, and what still stands is cleared at the next start.
void dropStaging(const QString& path, int attempt = 0)
{
    if (path.isEmpty())
        return;
    // A big pack is thousands of files, which is seconds of work.
    (void)QtConcurrent::run([path, attempt] {
        if (FS::deletePath(path) || !QFileInfo::exists(path) || attempt >= 6)
            return;
        QMetaObject::invokeMethod(qApp, [path, attempt] {
            QTimer::singleShot(250 << attempt, qApp, [path, attempt] { dropStaging(path, attempt + 1); });
        });
    });
}

class InstanceStaging : public Task {
    Q_OBJECT
    const unsigned m_minBackoff = 1;
    const unsigned m_maxBackoff = 16;

   public:
    InstanceStaging(InstanceList* parent, InstanceTask* child, SettingsObject* settings)
        : m_parent(parent), m_backoff(m_minBackoff, m_maxBackoff)
    {
        m_stagingPath = parent->getStagedInstancePath(child->targetDir());

        m_child.reset(child);

        m_child->setStagingPath(m_stagingPath);
        m_child->setParentSettings(settings);

        connect(child, &Task::succeeded, this, &InstanceStaging::childSucceeded);
        connect(child, &Task::failed, this, &InstanceStaging::childFailed);
        connect(child, &Task::aborted, this, &InstanceStaging::childAborted);
        connect(child, &Task::abortStatusChanged, this, [this](bool can) {
            setAbortable(can);
            // A stop asked for at a step that could not end. Not from inside the step that says this: it goes on after it.
            if (can && m_cancelled)
                QMetaObject::invokeMethod(this, &InstanceStaging::stopNow, Qt::QueuedConnection);
        });
        connect(child, &Task::abortButtonTextChanged, this, &InstanceStaging::setAbortButtonText);
        connect(child, &Task::status, this, &InstanceStaging::setStatus);
        connect(child, &Task::details, this, &InstanceStaging::setDetails);
        connect(child, &Task::progress, this, &InstanceStaging::setProgress);
        connect(child, &Task::stepProgress, this, &InstanceStaging::propagateStepProgress);
        connect(&m_backoffTimer, &QTimer::timeout, this, &InstanceStaging::commitWithRetry);
        m_waitTimer.setSingleShot(true);
        connect(&m_waitTimer, &QTimer::timeout, this, &InstanceStaging::putInPlace);
    }

    ~InstanceStaging() override = default;

    bool abort() override
    {
        if (m_placing)
            return false;
        if (m_held || m_waiting || m_backoffTimer.isActive()) {
            // Whole in staging, held there by a scripted run, waiting for a game to close or for a folder somebody has
            // open: stopping it leaves nothing behind.
            m_held = false;
            m_waiting = false;
            m_waitTimer.stop();
            m_backoffTimer.stop();
            dropStaging(m_stagingPath);
            emitAborted();
            return true;
        }
        if (!canAbort()) {
            return false;
        }

        return m_child->abort();
    }
    // Stopped for good. An abort can mean "skip" to the step it reaches (the game's own files at
    // the end of an install take it that way and the install goes on), so nothing is committed
    // after this whatever the child does with it.
    // Once the files are going in it is refused: that ends in a moment, and ends whole.
    bool cancel()
    {
        if (m_placing)
            return false;
        m_cancelled = true;
        return abort();
    }
    bool canAbort() const override
    {
        return !m_placing && (m_held || m_waiting || m_backoffTimer.isActive() || (m_child && m_child->canAbort()));
    }

   protected:
    void executeTask() override
    {
        if (m_stagingPath.isNull()) {
            const QString missing = m_parent->missingMainDir();
            const QString folder = !m_child->targetDir().isEmpty() ? m_child->targetDir() : !missing.isEmpty() ? missing : m_parent->primaryDir();
            if (!folder.isEmpty() && !QDir(folder).exists())
                emitFailed(tr("The instance folder %1 is not there. Is its drive connected?").arg(QDir::toNativeSeparators(folder)));
            else
                emitFailed(tr("Could not create staging folder"));
            return;
        }

        m_child->start();
    }
    QStringList warnings() const override { return m_child->warnings() + m_Warnings; }

   private slots:
    void stopNow()
    {
        if (m_cancelled && isRunning() && canAbort())
            abort();
    }
    void childSucceeded()
    {
        // A scripted run of the new window can ask for new instances to wait here, whole but not yet in
        // the list, so it can close the window on one being made. Nothing else ever sets this.
        static const bool s_hold =
            !qEnvironmentVariableIsEmpty("PORTAL_UI_SCRIPT") && qEnvironmentVariable("PORTAL_UI_HOLD") == QLatin1String("staging");
        if (m_cancelled) {
            dropStaging(m_stagingPath);
            emitAborted();
            return;
        }
        if (s_hold && !m_held) {
            m_held = true;
            setStatus(tr("Held before it goes into the library"));
            return;
        }
        if (m_held) {
            return;
        }
        if (m_child->shouldCopyTemplateDir()) {
            QString templateDir = APPLICATION->settings()->get("TemplateDir").toString();
            if (!templateDir.isEmpty() && QDir(templateDir).exists()) {
                qDebug() << "trying to copy instance template directory";

                FS::copy folderCopy(templateDir, FS::PathCombine(m_stagingPath, "minecraft"));
                folderCopy.followSymlinks(false).copyDirectories(true).overwrite(true);

                if (!folderCopy()) {
                    logWarning(tr(
                        "Failed to copy instance template. The instance has still been created, but contains only partial or no template "
                        "files."));
                }
            }
        } else {
            qDebug() << "Skip template copy";
        }
        if (m_child->shouldOverride())
            putInPlace();
        else
            commitWithRetry();
    }
    // An update is whole in staging now. It goes into the instance in one piece, while no game is using it.
    void putInPlace()
    {
        BaseInstance* inst = m_parent->getInstanceById(m_child->originalInstanceID());
        if (!inst) {
            childFailed(tr("The instance was removed while its update was being prepared."));
            return;
        }
        const auto* starting = inst->launchController();
        const bool played = inst->isRunning() || starting != nullptr;
        const bool changing = ModrinthShared::PackTurn::get()->busy(inst->instanceRoot());
        if (played || changing || FolderSwap::beingRead(inst->instanceRoot())) {
            m_waiting = true;
            setAbortable(true);
            setAbortButtonText(tr("Cancel"));
            setStatus(played ? tr("Waiting for the game to close") : changing ? tr("Waiting for another change to this instance") : tr("Waiting for a copy of the instance to finish"));
            m_waitTimer.start(1000);
            return;
        }
        m_waiting = false;
        setAbortable(false);
        if (const QString why = InstanceReady::unsettled(inst); !why.isEmpty()) {
            childFailed(tr("The update was not put in place, and nothing was changed. %1").arg(why));
            return;
        }
        m_placing = true;
        setStatus(tr("Putting the new version in place"));
        const QPointer<InstanceStaging> self(this);
        m_parent->placeUpdate(
            m_stagingPath, *m_child,
            [self](int done, int total) {
                if (self)
                    self->setProgress(done, total);
            },
            [self, path = m_stagingPath](const QString& why) {
                dropStaging(path);
                if (!self)
                    return;
                if (why.isEmpty()) {
                    InstanceList::countPack(*self->m_child, QStringLiteral("pack.update"));
                    self->emitSucceeded();
                } else
                    self->emitFailed(tr("The new version could not be put in place, so the instance stays as it was. %1").arg(why));
            });
    }
    void commitWithRetry()
    {
        const unsigned sleepTime = m_backoff();
        const bool lastTry = sleepTime == m_maxBackoff;
        if (m_parent->commitStagedInstance(m_stagingPath, *m_child, m_child->group())) {
            m_backoffTimer.stop();
            emitSucceeded();
            return;
        }
        // we actually failed, retry?
        if (lastTry) {
            m_backoffTimer.stop();
            commitCopy();
            return;
        }
        qDebug() << "Failed to commit instance" << m_child->name() << "Initiating backoff:" << sleepTime;
        m_backoffTimer.start(static_cast<int>(sleepTime * 500));
    }
    // Whatever has the files open does not let go of them, but they can be read: a copy goes in, which nobody has open, and
    // the ones in staging go when they can.
    void commitCopy()
    {
        m_placing = true;
        setAbortable(false);
        const QString copy = m_parent->getStagedInstancePath(m_child->targetDir());
        const QPointer<InstanceStaging> self(this);
        (void)QtConcurrent::run([self, from = m_stagingPath, copy] {
            const bool copied = !copy.isEmpty() && QDir().rmdir(copy) && FS::copyWhole(from, copy);
            QMetaObject::invokeMethod(
                qApp,
                [self, from, copy, copied] {
                    dropStaging(from);
                    if (self && copied && self->m_parent->commitStagedInstance(copy, *self->m_child, self->m_child->group())) {
                        self->emitSucceeded();
                        return;
                    }
                    if (!copy.isEmpty())
                        dropStaging(copy);
                    if (self)
                        self->emitFailed(tr("Failed to commit instance, even after multiple retries. It is being blocked by something."));
                },
                Qt::QueuedConnection);
        });
    }
    void childFailed(const QString& reason)
    {
        m_backoffTimer.stop();
        dropStaging(m_stagingPath);
        emitFailed(reason);
    }

    void childAborted()
    {
        m_backoffTimer.stop();
        dropStaging(m_stagingPath);
        emitAborted();
    }

   private:
    InstanceList* m_parent;
    /*
     * WHY: the whole reason why this uses an exponential backoff retry scheme is antivirus on Windows.
     * Basically, it starts messing things up while the launcher is extracting/creating instances
     * and causes that horrible failure that is NTFS to lock files in place because they are open.
     */
    ExponentialSeries m_backoff;
    QString m_stagingPath;
    std::unique_ptr<InstanceTask> m_child;
    QTimer m_backoffTimer;
    QTimer m_waitTimer;
    bool m_held = false;
    bool m_waiting = false;
    bool m_placing = false;
    bool m_cancelled = false;
};
}  // namespace

Task* InstanceList::wrapInstanceTask(InstanceTask* task)
{
    return new InstanceStaging(this, task, m_globalSettings);
}

bool InstanceList::cancelInstanceTask(Task* staged)
{
    if (auto* staging = qobject_cast<InstanceStaging*>(staged))
        return staging->cancel();
    return staged && staged->abort();
}

QString InstanceList::getStagedInstancePath(const QString& targetDir)
{
    QString root = primaryDir();
    if (!targetDir.isEmpty()) {
        if (!m_instDirs.contains(targetDir) || !QDir(targetDir).exists()) {
            qCritical() << "Requested instance directory" << targetDir << "is no longer configured or accessible on disk";
            return {};
        }
        root = targetDir;
    }
    if (root.isEmpty()) {
        // A path without it would lie in Portal's own data folder, where nobody looks for instances.
        qCritical() << "The instance folder" << m_missingMain << "is not there";
        return {};
    }
    const QString tempRoot = FS::PathCombine(root, ".tmp");

    QString result;
    int tries = 0;

    do {
        if (++tries > 256) {
            return {};
        }

        const QString key = g_STAGING_MARK + QUuid::createUuid().toString(QUuid::Id128).left(6);
        result = FS::PathCombine(tempRoot, key);
    } while (QFileInfo::exists(result));

    if (!QDir::current().mkpath(result)) {
        return {};
    }
#ifdef Q_OS_WIN32
    SetFileAttributesA(tempRoot.toStdString().c_str(), FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED);
#endif
    return result;
}

namespace {
// Work the launcher was in the middle of is about the files of one instance on one PC. What came out of a zip or a pack
// has none of its own, whichever way it got in there. A copy, and an instance brought from another launcher here, are
// somebody's own files.
bool withoutOwnWork(const QString& path, const InstanceTask& instanceTask)
{
    if (dynamic_cast<const InstanceCopyTask*>(&instanceTask) || dynamic_cast<const LauncherImportTask*>(&instanceTask))
        return true;
    QStringList work;
    if (!SafeNames::removeOwnWorkFiles(path, &work)) {
        qWarning() << "The new instance carries work of another launcher that could not be taken out:" << work;
        return false;
    }
    if (!work.isEmpty())
        qInfo() << "Left out of the new instance:" << work;
    return true;
}
}  // namespace

bool InstanceList::commitStagedInstance(const QString& path, const InstanceTask& instanceTask, QString groupName)
{
    if (groupName.isEmpty() && !groupName.isNull()) {
        groupName = QString();
    }

    if (!withoutOwnWork(path, instanceTask))
        return false;

    QString targetDir = instanceTask.targetDir();
    if (!targetDir.isEmpty() && !m_instDirs.contains(targetDir)) {
        qCritical() << "Target directory" << targetDir << "for instance is no longer configured or accessible";
        return false;
    }
    if (targetDir.isEmpty()) {
        targetDir = primaryDir();
    }
    if (targetDir.isEmpty()) {
        qCritical() << "The instance folder" << m_missingMain << "is not there";
        return false;
    }

    const QString instID = FS::DirNameFromString(instanceTask.modifiedName(), m_instDirs);
    Q_ASSERT(!instID.isEmpty());

    {
        WatchLock lock(m_watcher, targetDir);
        QString destination = FS::PathCombine(targetDir, instID);
        // Something may be looking at the new files for a moment, which is worth waiting for.
        if (!FS::rename(path, destination)) {
            qWarning() << "Failed to move" << path << "to" << destination;
            return false;
        }

        m_instanceGroupIndex[instID] = groupName;
        increaseGroupCount(groupName);
        m_instanceRootDirMap[instID] = targetDir;
        m_instanceSet.insert(instID);
        if (auto* sync = Sync::Service::instance())
            sync->made(instID);

        emit instancesChanged();
        emit instanceSelectRequest(instID);
    }

    countPack(instanceTask, QStringLiteral("pack.install"));
    saveGroupList();
    return true;
}

// A modpack put in, or brought up to a newer version, counts for the play statistics. A new empty instance, a copy,
// one brought from another launcher and a friend's pack joined do not.
void InstanceList::countPack(const InstanceTask& instanceTask, const QString& what)
{
    if (!dynamic_cast<const VanillaCreationTask*>(&instanceTask) && !dynamic_cast<const InstanceCopyTask*>(&instanceTask) &&
        !dynamic_cast<const LauncherImportTask*>(&instanceTask) && !dynamic_cast<const ModrinthSharedJoinTask*>(&instanceTask))
        PortalAccount::PlayLedger::count(what);
}

void InstanceList::placeUpdate(const QString& staged,
                               const InstanceTask& instanceTask,
                               const std::function<void(int done, int total)>& progress,
                               const std::function<void(const QString& why)>& done)
{
    const QString id = instanceTask.originalInstanceID();
    BaseInstance* inst = getInstanceById(id);
    if (!inst) {
        done(tr("It is no longer in the library."));
        return;
    }
    if (!withoutOwnWork(staged, instanceTask)) {
        done(tr("A file of the new version is open in another program. Close it, then try again."));
        return;
    }
    const QString root = inst->instanceRoot();
    const QDir rootDir(root);
    if (!FolderSwap::claim(root)) {
        done(FolderSwap::settle(root));
        return;
    }
    inst->saveNow();

    FolderSwap::Plan plan;
    plan.live = root;
    plan.staged = staged;
    for (const QString& path : instanceTask.filesToRemove())
        plan.gone.append(rootDir.relativeFilePath(path));
    plan.after = instanceTask.afterUpdate();

    // The settings of the instance are the player's: its name, notes, memory, Java and play time stay, and what the new
    // version has to say goes in through `after`. A world of the same name is the player's as well.
    QStringList worlds;
    if (!instanceTask.replacesWorlds()) {
        const QString saves = rootDir.relativeFilePath(inst->gameRoot()) + QStringLiteral("/saves/");
        for (const QString& world : QDir(rootDir.filePath(saves)).entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot))
            worlds.append(saves + world + QLatin1Char('/'));
    }
    plan.leaveOut = [worlds](const QString& path) {
        if (path.compare(QLatin1String("instance.cfg"), Qt::CaseInsensitive) == 0)
            return true;
        return std::ranges::any_of(worlds, [&path](const QString& world) { return path.startsWith(world, Qt::CaseInsensitive); });
    };
    plan.progress = [progress](int now, int total) {
        QMetaObject::invokeMethod(qApp, [progress, now, total] { progress(now, total); }, Qt::QueuedConnection);
    };

    // Why not, where the player's own settings went, and how many of them are in the new files.
    struct Placed {
        QString why;
        QString kept;
        int carried = 0;
    };
    auto* swapping = new QFutureWatcher<Placed>(this);
    connect(swapping, &QFutureWatcher<Placed>::finished, this, [this, swapping, id, root, done] {
        swapping->deleteLater();
        const auto [why, kept, carried] = swapping->result();
        // Looked up again: it may have left the list meanwhile, and is then finished when it is loaded the next time.
        auto* now = getInstanceById(id);
        if (now && now->instanceRoot() == root)
            now->componentsChangedOnDisk();
        const bool settled = why.isEmpty() && now && InstanceReady::takeUpdate(now);

        // The old files are deleted beside the window, and the folder is nobody else's until that is through.
        auto* clearing = new QFutureWatcher<void>(this);
        connect(clearing, &QFutureWatcher<void>::finished, this, [this, clearing, id, root, why = why, kept = kept, carried = carried, done] {
            clearing->deleteLater();
            FolderSwap::release(root);
            if (why.isEmpty()) {
                emit instancesChanged();
                emit instanceSelectRequest(id);
            }
            done(why);
            if (!kept.isEmpty())
                emit settingsKept(id, kept, carried);
        });
        clearing->setFuture(QtConcurrent::run([settled, root] {
            if (settled)
                FolderSwap::finish(root);
        }));
    });
    // The game's settings in the new version are the pack's, not what the player chose.
    auto* sync = Sync::Service::instance();
    const QString game = rootDir.relativeFilePath(inst->gameRoot());
    swapping->setFuture(QtConcurrent::run([plan, sync, game, facts = Sync::factsOf(inst)]() -> Placed {
        if (sync)
            sync->beforeUpdate(facts);
        Placed placed;
        const PlayersFiles::Decision players = PlayersFiles::decide(plan.live, plan.staged, game, plan.gone);
        const std::optional<QString> kept = players.keepOld.isEmpty() ? std::optional<QString>(QString()) : PlayersFiles::keep(plan.live, players.keepOld);
        if (!kept) {
            placed.why = tr("The settings you changed could not be copied somewhere safe first.");
        } else {
            FolderSwap::Plan whole = plan;
            whole.gone.removeIf([&players](const QString& path) { return players.stays.contains(QDir::cleanPath(path)); });
            whole.leaveOut = [&plan, &players](const QString& path) { return players.stays.contains(path) || plan.leaveOut(path); };
            placed.why = FolderSwap::swap(whole);
            placed.carried = players.carried;
            if (placed.why.isEmpty())
                placed.kept = *kept;
            else if (!kept->isEmpty())
                QDir(*kept).removeRecursively();
        }
        if (sync)
            sync->afterUpdate(facts, placed.why.isEmpty());
        return placed;
    }));
}

int64_t InstanceList::getTotalPlayTime()
{
    updateTotalPlayTime();
    return m_totalPlayTime;
}

#include "InstanceList.moc"
