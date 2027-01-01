// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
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

#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPair>
#include <QSet>
#include <QStack>
#include <QStringList>
#include <QTimer>
#include <cstdint>
#include <functional>

#include "KeptFile.h"
#include "minecraft/MinecraftInstance.h"

class QFileSystemWatcher;
class InstanceTask;

using InstanceId = QString;
using GroupId = QString;
using InstanceLocator = std::pair<MinecraftInstance*, int>;

struct TrashShortcutItem {
    ShortcutData data;
    QString trashPath;
};

struct TrashHistoryItem {
    QString id;
    QString path;
    QString trashPath;
    QString groupName;
    QList<TrashShortcutItem> shortcuts;
};

struct GroupData {
    QString iconKey = "";
    int refs = 0;
};

class InstanceList : public QAbstractListModel {
    Q_OBJECT

   public:
    explicit InstanceList(SettingsObject* settings, const QStringList& instDirs, QObject* parent = nullptr);
    ~InstanceList() override = default;

   public:
    QModelIndex index(int row, int column = 0, const QModelIndex& parent = QModelIndex()) const override;
    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;

    bool setData(const QModelIndex& index, const QVariant& value, int role) override;

    enum AdditionalRoles {
        GroupRole = Qt::UserRole,
        InstancePointerRole = 0x34B1CB48,  ///< Return pointer to real instance
        InstanceIDRole = 0x34B1CB49        ///< Return id if the instance
    };
    /*!
     * \brief Error codes returned by functions in the InstanceList class.
     * NoError Indicates that no error occurred.
     * UnknownError indicates that an unspecified error occurred.
     */
    enum InstListError : std::uint8_t { NoError = 0, UnknownError };

    /// What walking the instance folders finds. Reads the disk only, so it may run on any thread.
    struct Discovery {
        QStringList dirs;
        QList<InstanceId> ids;
        QHash<InstanceId, QString> roots;
        /// Folders of the same name in another instances folder, by that folder. Only one of them can be shown.
        QList<QPair<InstanceId, QString>> twins;
    };
    static Discovery scanInstanceDirs(const QStringList& dirs, bool log);

    MinecraftInstance* at(int i) const { return m_instances.at(i).get(); }

    int count() const { return static_cast<int>(m_instances.size()); }

    /// Two instance folders of the same name: the one the list shows, and the one it does not.
    struct Twin {
        QString shown;
        QString hidden;
    };
    /// Those nobody has been told about yet. Each name comes once.
    QList<Twin> takeTwins();

    InstListError loadList();
    /// The first load for an interface that wants to be on screen before it. The folders are
    /// walked on another thread, and once releaseLoading() has been called the instances
    /// come in a few at a time, each turn of the event loop, ending with loaded().
    void loadListLater();
    void releaseLoading();
    /// Whatever loadListLater() has not brought in yet is loaded now, in one go.
    void finishLoading();
    /// False from loadListLater() until every instance it found is in the list.
    bool isLoaded() const { return !m_stepping; }
    /// How many instances a load under way will come to, or -1 while the folders are still being looked through.
    int expectedCount() const { return !m_stepping ? count() : m_stepScanned ? count() + static_cast<int>(m_stepQueue.size()) : -1; }
    void saveNow();

    /* O(n) */
    MinecraftInstance* getInstanceById(const QString& id) const;
    int getInstIndex(MinecraftInstance* inst) const;
    /* O(n) */
    MinecraftInstance* getInstanceByManagedName(const QString& managedName) const;
    QModelIndex getInstanceIndexById(const QString& id) const;
    QStringList getGroups();
    bool isGroupCollapsed(const QString& groupName);

    GroupId getInstanceGroup(const InstanceId& id) const;
    void setInstanceGroup(const InstanceId& id, GroupId name);

    /// position of the instance in the drag-to-arrange order; INT_MAX when it was never placed
    int customOrderRank(const InstanceId& id) const;
    /**
     * Drop @draggedId into @targetGroup, right before @anchorId (or at the end of the
     * group when @anchorId is empty), and make the custom order the active sort mode.
     * @displayedIds is everything the view currently shows, in shown order - it seeds
     * the custom order the first time so nothing except the dragged instance moves.
     */
    void arrangeCustomOrder(const QStringList& displayedIds,
                            const InstanceId& draggedId,
                            const GroupId& targetGroup,
                            const InstanceId& anchorId);

    QString getGroupIconKey(const GroupId& groupName) const;
    void setGroupIconKey(const GroupId& groupName, const QString& iconKey);

    void deleteGroup(const GroupId& name);
    void renameGroup(const GroupId& src, const GroupId& dst);
    bool trashInstance(const InstanceId& id);
    bool trashedSomething() const;
    bool undoTrashInstance();
    void deleteInstance(const InstanceId& id);

    // Wrap an instance creation task in some more task machinery and make it ready to be used
    Task* wrapInstanceTask(InstanceTask* task);
    // Stops a task made by wrapInstanceTask for good: nothing of it reaches the library, even
    // from a step that takes a plain abort as "skip this" (the game's files after an install).
    bool cancelInstanceTask(Task* staged);

    /**
     * Create a new empty staging area for instance creation and @return a path/key top commit it later.
     * Used by instance manipulation tasks.
     */
    QString getStagedInstancePath(const QString& targetDir);

    /**
     * Puts the new version of an instance that is ready in \p staged in the place of the old one, on a worker thread, all of
     * it or none of it (FolderSwap). \p done gets an empty text, or why the instance stays as it was. What the player
     * changed is looked after by PlayersFiles.
     */
    void placeUpdate(const QString& staged,
                     const InstanceTask& instanceTask,
                     const std::function<void(int done, int total)>& progress,
                     const std::function<void(const QString& why)>& done);
    static void countPack(const InstanceTask& instanceTask, const QString& what);

    /**
     * Commit the staging area given by @keyPath to the provider - used when creation succeeds.
     * Used by instance manipulation tasks.
     * should_override is used when another similar instance already exists, and we want to override it
     * - for instance, when updating it.
     */
    // On the last try the files are copied when they cannot be moved.
    bool commitStagedInstance(const QString& keyPath, const InstanceTask& instanceTask, QString groupName);

    int64_t getTotalPlayTime();

    Qt::DropActions supportedDragActions() const override;

    Qt::DropActions supportedDropActions() const override;

    bool canDropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column, const QModelIndex& parent) const override;

    bool dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column, const QModelIndex& parent) override;

    QStringList mimeTypes() const override;
    QMimeData* mimeData(const QModelIndexList& indexes) const override;

    QStringList getLinkedInstancesById(const QString& id) const;

    /// Where new instances go. Empty while it is not there (its drive is not connected).
    QString primaryDir() const { return m_instDirs.isEmpty() || !m_missingMain.isEmpty() ? QString() : m_instDirs.first(); }
    /// That folder, while it is not there; empty while it is.
    QString missingMainDir() const;
    const QStringList& instanceDirs() const { return m_instDirs; }

   signals:
    void instancesChanged();
    void instanceSelectRequest(QString instanceId);
    /// An update brought its own version of settings the player had changed; theirs are in \p folder.
    void settingsKept(const QString& instanceId, const QString& folder, int carried);
    void groupsChanged(QSet<QString> groups);
    /// The load that loadListLater() started is complete.
    void loaded();
    /// An instance folder is not there any more, or is there again, or others were chosen.
    void foldersChanged();
    /// takeTwins() has something new.
    void twinsFound();
    /// What lookForFolders() started is over, whatever it found.
    void foldersLookedFor();

   public slots:
    /// Looks again for the instance folders that were not there, on another thread.
    void lookForFolders();
    void on_InstFolderChanged(const Setting& setting, const QVariant& value);
    void on_GroupStateChanged(const QString& group, bool collapsed);

   private slots:
    void propertiesChanged(MinecraftInstance* inst);
    void instanceDirContentsChanged(const QString& path);

   private:
    void updateTotalPlayTime();
    // While a caller rearranges the folders, changes on disk are only noted; resuming loads them.
    void suspendWatch();
    void resumeWatch();
    void providerUpdated();
    void add(std::vector<std::unique_ptr<MinecraftInstance>>& list);
    void loadGroupList();
    bool takeInGroups(const QByteArray& jsonData, bool* newer = nullptr);
    void retryGroups();
    void saveGroupList();
    QList<InstanceId> discoverInstances();
    std::unique_ptr<MinecraftInstance> loadInstance(const InstanceId& id);

    QList<InstanceId> adoptDiscovery(const Discovery& found);
    InstListError applyDiscovered(const QList<InstanceId>& ids, bool log);
    void scanLater();
    void scanArrived(const Discovery& found);
    void noteChange();
    QStringList takeFolders(const QStringList& wanted);
    void takeLook(const QStringList& asked, const QHash<QString, QString>& there);
    void loadStep();

    void increaseGroupCount(const QString& group);
    void decreaseGroupCount(const QString& group);
    void rebuildCustomOrderRank();

   private:
    int64_t m_totalPlayTime = 0;
    int m_watchLevel = 0;
    bool m_dirty = false;
    std::vector<std::unique_ptr<MinecraftInstance>> m_instances;
    // Taken off the list. A download, a check or a page that was at work on one finds it still there: it is kept until
    // Portal closes, marked as gone, and writes nothing any more.
    std::vector<std::unique_ptr<MinecraftInstance>> m_gone;
    void letGo(int first, int last);
    // id -> refs
    QMap<QString, GroupData> m_groupDataCache;

    SettingsObject* m_globalSettings;
    QStringList m_instDirs;
    // Folders that are chosen and were not there, as they are written in the settings, and the main one when it is among them.
    QStringList m_missingDirs;
    QString m_missingMain;
    // Folders of m_instDirs that have gone away since.
    QStringList m_lostDirs;
    bool m_looking = false;
    QList<QPair<InstanceId, QString>> m_twins;
    QSet<InstanceId> m_twinsTold;
    QHash<InstanceId, QString> m_instanceRootDirMap;
    QString rootDirOf(const InstanceId& id) const;
    QFileSystemWatcher* m_watcher;
    // FIXME: this is so inefficient that looking at it is almost painful.
    QSet<QString> m_collapsedGroups;
    QMap<InstanceId, GroupId> m_instanceGroupIndex;
    // drag-to-arrange order; the list is what gets saved, the hash is for O(1) rank lookups
    QStringList m_customOrder;
    QHash<InstanceId, int> m_customOrderRank;
    QSet<InstanceId> m_instanceSet;
    bool m_groupsLoaded = false;
    KeptFile m_groupFile;
    QTimer m_groupRetry;
    bool m_groupsUnsaved = false;
    // Deleted in this run. An instance that merely stopped showing up is not in here, and keeps its place in the order.
    QSet<InstanceId> m_deleted;
    bool m_instancesProbed = false;

    // loadListLater(): the ids still to load, and whether the interface has said go.
    QList<InstanceId> m_stepQueue;
    bool m_stepping = false;
    bool m_stepReleased = false;
    bool m_stepScanned = false;
    // A walk of the folders is running on another thread; another was asked for meanwhile.
    bool m_scanRunning = false;
    bool m_scanAgain = false;

    QStack<TrashHistoryItem> m_trashHistory;
};
