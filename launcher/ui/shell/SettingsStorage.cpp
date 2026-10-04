// SPDX-License-Identifier: GPL-3.0-only
#include "SettingsStorage.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QThreadPool>
#include <QtConcurrent>

#include <algorithm>

#include "Application.h"
#include "BaseInstance.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "InstanceList.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "portalsettings/DiskScan.h"
#include "portalsettings/StorageMath.h"

namespace Portal {

namespace {

// Folders inside an instance that hold the flat resource files the pool can link.
const QStringList kLinkedFolders = { QStringLiteral("mods"), QStringLiteral("resourcepacks"), QStringLiteral("texturepacks"),
                                     QStringLiteral("shaderpacks"), QStringLiteral("datapacks") };

// The game keeps its files in minecraft/ on launcher instances and .minecraft/ on imported ones.
const QStringList kGameFolders = { QStringLiteral("minecraft"), QStringLiteral(".minecraft") };

constexpr int kLogAgeDays = 30;

struct Inputs {
    QString poolDir;
    QString cacheDir;
    QString logsDir;
    QString javaDir;
    QList<QPair<QString, QString>> instances;  // id and root
};

QString poolFolder()
{
    return FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache"), QStringLiteral("content"));
}

QString cacheFolder()
{
    return FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache"));
}

QString launcherLogs()
{
    return FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("logs"));
}

// Everything the "old logs" cache would clear: launcher logs and game logs and crash
// reports older than a month. A log the game is writing now is newer than that.
QStringList oldLogFiles(const QList<QPair<QString, QString>>& instances, const std::atomic_bool* cancel)
{
    PortalSettings::ScanOptions options;
    options.cancel = cancel;
    options.olderThan = QDateTime::currentDateTime().addDays(-kLogAgeDays);
    QStringList files = PortalSettings::filesOf(launcherLogs(), options);
    for (const auto& instance : instances) {
        for (const QString& game : kGameFolders) {
            for (const QString& sub : { QStringLiteral("logs"), QStringLiteral("crash-reports") })
                files += PortalSettings::filesOf(FS::PathCombine(instance.second, game, sub), options);
        }
    }
    return files;
}

qint64 sizeOfFiles(const QStringList& files)
{
    qint64 total = 0;
    for (const QString& file : files)
        total += QFileInfo(file).size();
    return total;
}

// What `downloads` covers: everything the launcher fetched into cache/ except the shared pool
// and the Java download list. Each entry comes back when something asks for it.
PortalSettings::ScanOptions downloadOptions(const std::atomic_bool* cancel)
{
    PortalSettings::ScanOptions options;
    options.cancel = cancel;
    options.skipFolders = { QStringLiteral("content"), QStringLiteral("java") };
    return options;
}

}  // namespace

Storage::Storage(App* app, Library* library, QObject* parent) : QObject(parent), m_app(app), m_library(library)
{
    m_cancel = std::make_shared<std::atomic_bool>(false);
    m_rebuildTimer.setSingleShot(true);
    m_rebuildTimer.setInterval(150);
    connect(&m_rebuildTimer, &QTimer::timeout, this, &Storage::rebuildRows);
    connect(m_library, &Library::changed, this, [this] {
        // A restored instance gets its group back as soon as the library has it.
        for (auto it = m_regroup.begin(); it != m_regroup.end();) {
            if (m_library->itemFor(it.key())) {
                APPLICATION->instances()->setInstanceGroup(it.key(), it.value());
                it = m_regroup.erase(it);
            } else {
                ++it;
            }
        }
        scheduleRebuild();
    });
    reloadArchives();
    rebuildRows();
}

Storage::~Storage()
{
    if (m_cancel)
        m_cancel->store(true);
    QThreadPool::globalInstance()->waitForDone(3000);
}

QStringList Storage::instanceRoots() const
{
    QStringList roots;
    for (const InstanceItem* item : m_library->instances()) {
        if (item->instance())
            roots.append(item->instance()->instanceRoot());
    }
    return roots;
}

QString Storage::archiveFolder() const
{
    return QDir::toNativeSeparators(PortalSettings::archiveFolder(APPLICATION->dataRoot()));
}

// ---- Totals

double Storage::instancesBytes() const
{
    double total = 0;
    for (const QVariant& row : m_rows)
        total += row.toMap().value("bytes").toDouble();
    return total;
}

double Storage::cachesBytes() const
{
    return static_cast<double>(m_downloads + m_logs);
}

double Storage::archivesBytes() const
{
    double total = 0;
    for (const auto& info : m_archives)
        total += static_cast<double>(info.bytes);
    return total;
}

QVariantList Storage::parts() const
{
    QVariantList list;
    const auto parts = PortalSettings::partsInOrder(static_cast<qint64>(instancesBytes()), m_pool, m_downloads + m_logs, m_java, m_backups,
                                                    static_cast<qint64>(archivesBytes()));
    for (const auto& part : parts)
        list.append(QVariantMap{ { "key", part.key }, { "bytes", static_cast<double>(part.bytes) } });
    return list;
}

double Storage::totalBytes() const
{
    return static_cast<double>(PortalSettings::totalOf(PortalSettings::partsInOrder(
        static_cast<qint64>(instancesBytes()), m_pool, m_downloads + m_logs, m_java, m_backups, static_cast<qint64>(archivesBytes()))));
}

QVariantList Storage::caches() const
{
    return QVariantList{ QVariantMap{ { "key", "downloads" }, { "bytes", static_cast<double>(m_downloads) } },
                         QVariantMap{ { "key", "logs" }, { "bytes", static_cast<double>(m_logs) } } };
}

double Storage::bytesIn(const QString& folder) const
{
    double total = 0;
    const QString wanted = QDir::cleanPath(QDir::fromNativeSeparators(folder));
    for (const InstanceItem* item : m_library->instances()) {
        if (!item->instance())
            continue;
        const QString parent = QDir::cleanPath(QFileInfo(item->instance()->instanceRoot()).absolutePath());
#ifdef Q_OS_WIN
        const bool same = parent.compare(wanted, Qt::CaseInsensitive) == 0;
#else
        const bool same = parent == wanted;
#endif
        if (same)
            total += static_cast<double>(m_sizes.value(item->instanceId(), 0));
    }
    return total;
}

// ---- Rows

void Storage::scheduleRebuild()
{
    if (!m_rebuildTimer.isActive())
        m_rebuildTimer.start();
}

void Storage::rebuildRows()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QList<PortalSettings::InstanceUse> uses;
    QHash<QString, const InstanceItem*> byId;
    for (const InstanceItem* item : m_library->instances()) {
        PortalSettings::InstanceUse use;
        use.id = item->instanceId();
        use.bytes = m_sizes.value(use.id, 0);
        use.lastPlayedMs = static_cast<qint64>(item->lastPlayed());
        use.createdMs = static_cast<qint64>(item->created());
        uses.append(use);
        byId.insert(use.id, item);
    }
    PortalSettings::sortBiggestFirst(uses);

    QVariantList rows;
    QVariantList stale;
    QVariant longest;
    int longestDays = -1;
    double staleTotal = 0;
    for (const auto& use : uses) {
        const InstanceItem* item = byId.value(use.id);
        const int idle = PortalSettings::idleDays(use, now);
        const bool old = PortalSettings::isStale(use, now, staleMonths());
        const QVariantMap row{ { "instanceId", use.id },
                               { "name", item->name() },
                               { "icon", item->icon() },
                               { "loader", item->loader() },
                               { "mcVersion", item->mcVersion() },
                               { "bytes", static_cast<double>(use.bytes) },
                               { "pending", !m_sizes.contains(use.id) },
                               { "lastPlayed", static_cast<double>(use.lastPlayedMs) },
                               { "idleDays", idle },
                               { "stale", old } };
        rows.append(row);
        if (old) {
            stale.append(row);
            staleTotal += static_cast<double>(use.bytes);
        }
        if (idle > longestDays) {
            longestDays = idle;
            longest = row;
        }
    }
    m_rows = rows;
    m_stale = stale;
    m_staleBytes = staleTotal;
    m_longestIdle = longest;
    emit instancesChanged();
    emit measured();
}

// ---- Measuring

void Storage::ensureScanned()
{
    if (!m_everScanned)
        rescan();
}


void Storage::rescan()
{
    if (m_scanning)
        return;
    m_everScanned = true;
    m_scanning = true;
    if (!m_afterReclaim && m_reclaimState == QLatin1String("done"))
        m_reclaimState = QStringLiteral("idle");
    const int scanId = ++m_scanId;
    const auto cancel = m_cancel;
    emit scanningChanged();
    emit reclaimChanged();

    Inputs in;
    in.poolDir = poolFolder();
    in.cacheDir = cacheFolder();
    in.logsDir = launcherLogs();
    in.javaDir = APPLICATION->javaPath();
    for (const InstanceItem* item : m_library->instances()) {
        if (item->instance())
            in.instances.append({ item->instanceId(), item->instance()->instanceRoot() });
    }
    m_pendingWorkers = 2;

    // Runs `apply` on the GUI thread, unless a newer measuring has started since.
    auto post = [this, scanId](std::function<void()> apply) {
        QMetaObject::invokeMethod(
            this,
            [this, scanId, apply = std::move(apply)] {
                if (scanId == m_scanId)
                    apply();
            },
            Qt::QueuedConnection);
    };
    auto workerDone = [this, post] {
        post([this] {
            if (--m_pendingWorkers == 0)
                finishScan();
        });
    };

    // First worker: the shared pool, then each instance. The pool goes first because a file
    // linked into an instance from the pool is counted once, with the pool.
    QtConcurrent::run([this, cancel, in, post, workerDone] {
        QSet<PortalSettings::FileKey> pooled;
        qint64 pool = 0;
        {
            QDirIterator it(in.poolDir, QDir::Files | QDir::Hidden | QDir::NoSymLinks);
            while (it.hasNext() && !cancel->load()) {
                it.next();
                pool += it.fileInfo().size();
                if (const auto id = PortalSettings::identityOf(it.filePath()); id && id->links > 1)
                    pooled.insert(id->key);
            }
        }
        post([this, pool] {
            m_pool = pool;
            emit measured();
        });

        QSet<PortalSettings::FileKey> seen;
        PortalSettings::ScanOptions options;
        options.cancel = cancel.get();
        options.alreadyCounted = &pooled;
        options.seen = &seen;
        // Backups are counted on their own.
        options.skipFolders = { QStringLiteral("backups") };
        options.linkedFolders = kLinkedFolders;
        for (const auto& instance : in.instances) {
            if (cancel->load())
                break;
            const QString id = instance.first;
            const qint64 bytes = PortalSettings::sizeOf(instance.second, options);
            post([this, id, bytes] {
                m_sizes.insert(id, bytes);
                scheduleRebuild();
            });
        }
        workerDone();
    });

    // Second worker: caches, Java, backups.
    QtConcurrent::run([this, cancel, in, post, workerDone] {
        const qint64 downloads = PortalSettings::sizeOf(in.cacheDir, downloadOptions(cancel.get()));
        post([this, downloads] {
            m_downloads = downloads;
            emit measured();
        });
        const qint64 logs = sizeOfFiles(oldLogFiles(in.instances, cancel.get()));
        post([this, logs] {
            m_logs = logs;
            emit measured();
        });
        PortalSettings::ScanOptions plain;
        plain.cancel = cancel.get();
        const qint64 java = PortalSettings::sizeOf(in.javaDir, plain);
        post([this, java] {
            m_java = java;
            emit measured();
        });
        qint64 backups = 0;
        int count = 0;
        for (const auto& instance : in.instances) {
            if (cancel->load())
                break;
            for (const QString& file : PortalSettings::filesOf(FS::PathCombine(instance.second, QStringLiteral("backups")), plain)) {
                backups += QFileInfo(file).size();
                if (file.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive))
                    count++;
            }
        }
        post([this, backups, count] {
            m_backups = backups;
            m_backupCount = count;
            emit measured();
        });
        workerDone();
    });
}

void Storage::finishScan()
{
    m_scanning = false;
    m_scannedAt = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
    emit scanningChanged();
    emit measured();
    if (m_afterReclaim) {
        m_afterReclaim = false;
        return;
    }
    planReclaim();
}

// Measures the two caches again, after something cleared them.
void Storage::measureCachesAgain()
{
    const auto cancel = m_cancel;
    const QString cacheDir = cacheFolder();
    QList<QPair<QString, QString>> instances;
    for (const InstanceItem* item : m_library->instances()) {
        if (item->instance())
            instances.append({ item->instanceId(), item->instance()->instanceRoot() });
    }
    QtConcurrent::run([this, cancel, cacheDir, instances] {
        const qint64 downloads = PortalSettings::sizeOf(cacheDir, downloadOptions(cancel.get()));
        const qint64 logs = sizeOfFiles(oldLogFiles(instances, cancel.get()));
        QMetaObject::invokeMethod(
            this,
            [this, downloads, logs] {
                m_downloads = downloads;
                m_logs = logs;
                emit measured();
            },
            Qt::QueuedConnection);
    });
}

// ---- Caches

void Storage::clearCache(const QString& key)
{
    if (key != QLatin1String("downloads") && key != QLatin1String("logs"))
        return;
    const auto cancel = m_cancel;
    const QString cacheDir = cacheFolder();
    QList<QPair<QString, QString>> instances;
    for (const InstanceItem* item : m_library->instances()) {
        if (item->instance())
            instances.append({ item->instanceId(), item->instance()->instanceRoot() });
    }
    QtConcurrent::run([this, key, cancel, cacheDir, instances] {
        if (key == QLatin1String("downloads")) {
            const QDir dir(cacheDir);
            for (const QFileInfo& entry : dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden)) {
                if (!entry.isDir()) {
                    QFile::remove(entry.absoluteFilePath());
                } else if (entry.fileName() != QLatin1String("content") && entry.fileName() != QLatin1String("java")) {
                    // The folder stays; what is in it goes. The meta cache sees the files are
                    // gone and fetches them again when something asks.
                    FS::deleteContents(entry.absoluteFilePath());
                }
            }
        } else {
            for (const QString& file : oldLogFiles(instances, cancel.get()))
                QFile::remove(file);
        }
        QMetaObject::invokeMethod(
            this,
            [this, key] {
                if (key == QLatin1String("downloads"))
                    m_downloads = 0;
                else
                    m_logs = 0;
                emit measured();
                emit cacheCleared(key);
                measureCachesAgain();
            },
            Qt::QueuedConnection);
    });
}

void Storage::clearAllCaches()
{
    clearCache(QStringLiteral("downloads"));
    clearCache(QStringLiteral("logs"));
}

// ---- Duplicate files

void Storage::planReclaim()
{
    if (m_reclaimState == QLatin1String("working") || m_reclaimState == QLatin1String("planning"))
        return;
    m_reclaimState = QStringLiteral("planning");
    m_plan = {};
    emit reclaimChanged();

    // The same two steps as the classic window: a run that only looks, and one that links.
    auto* task = new ContentPoolDedupTask(instanceRoots(), this);
    m_planTask = task;
    auto settle = [this, task](bool ok) {
        m_plan = ok ? task->plan() : ContentPoolDedupTask::Plan{};
        m_planTask = nullptr;
        m_reclaimState = QStringLiteral("idle");
        emit reclaimChanged();
        task->deleteLater();
    };
    connect(task, &Task::succeeded, this, [settle] { settle(true); });
    connect(task, &Task::failed, this, [settle](const QString&) { settle(false); });
    connect(task, &Task::aborted, this, [settle] { settle(false); });
    task->start();
}

void Storage::reclaim()
{
    if (m_reclaimState != QLatin1String("idle") || m_plan.isEmpty())
        return;
    auto* task = new ContentPoolDedupTask(m_plan, this);
    m_reclaimState = QStringLiteral("working");
    m_reclaimProgress = 0;
    emit reclaimChanged();
    connect(task, &Task::progress, this, [this](qint64 current, qint64 total) {
        m_reclaimProgress = total > 0 ? static_cast<double>(current) / static_cast<double>(total) : 0;
        emit reclaimChanged();
    });
    connect(task, &Task::succeeded, this, [this, task] {
        m_reclaimed = task->result().bytesFreed;
        m_plan = {};
        m_reclaimState = QStringLiteral("done");
        m_afterReclaim = true;
        emit reclaimChanged();
        task->deleteLater();
        rescan();
    });
    auto stopped = [this, task](const QString& reason) {
        m_reclaimState = QStringLiteral("idle");
        emit reclaimChanged();
        m_app->toast(QStringLiteral("warning"), tr("Reclaiming space did not finish"), reason);
        task->deleteLater();
    };
    connect(task, &Task::failed, this, stopped);
    connect(task, &Task::aborted, this, [stopped] { stopped(QString()); });
    task->start();
}

// ---- Archives

void Storage::reloadArchives()
{
    m_archives = PortalSettings::listArchives(PortalSettings::archiveFolder(APPLICATION->dataRoot()));
    emit archivesChanged();
    emit measured();
}

QVariantList Storage::archives() const
{
    QVariantList list;
    for (const auto& info : m_archives) {
        QUrl icon;
        icon.setScheme(QStringLiteral("image"));
        icon.setHost(QStringLiteral("icon"));
        icon.setPath(QLatin1Char('/') + info.iconKey);
        list.append(QVariantMap{ { "archiveId", info.archiveId },
                                 { "name", info.name },
                                 { "icon", icon },
                                 { "loader", info.loader },
                                 { "mcVersion", info.mcVersion },
                                 { "bytes", static_cast<double>(info.bytes) },
                                 { "originalBytes", static_cast<double>(info.originalBytes) },
                                 { "archivedAt", static_cast<double>(info.archivedAtMs) },
                                 { "path", QDir::toNativeSeparators(info.zipPath) } });
    }
    return list;
}

bool Storage::isArchive(const QString& id) const
{
    return std::any_of(m_archives.begin(), m_archives.end(), [&id](const auto& info) { return info.archiveId == id; }) ||
           std::any_of(m_recycled.begin(), m_recycled.end(), [&id](const Recycled& entry) { return entry.archive && entry.id == id; });
}

void Storage::setWorking(const QString& id, double progress)
{
    m_working.insert(id, progress);
    emit workingChanged();
}

void Storage::finishWork(const QString& id)
{
    m_working.remove(id);
    emit workingChanged();
}

void Storage::archive(const QString& instanceId)
{
    if (m_working.contains(instanceId))
        return;
    InstanceItem* item = m_library->itemFor(instanceId);
    if (!item || !item->instance())
        return;
    if (item->running() || item->launching()) {
        m_app->toast(QStringLiteral("info"), tr("Close the game first"), tr("An instance that is running cannot be archived."));
        return;
    }
    const QString root = item->instance()->instanceRoot();
    PortalSettings::ArchiveInfo info;
    info.archiveId = PortalSettings::archiveIdFor(instanceId);
    info.name = item->name();
    info.iconKey = item->iconKey();
    info.loader = item->loader();
    info.mcVersion = item->mcVersion();
    info.group = item->group();
    info.folderName = QFileInfo(root).fileName();
    info.instancesDir = QFileInfo(root).absolutePath();
    info.archivedAtMs = QDateTime::currentMSecsSinceEpoch();
    info.zipPath = FS::PathCombine(PortalSettings::archiveFolder(APPLICATION->dataRoot()),
                                   info.folderName + QLatin1Char('-') + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")) + QStringLiteral(".zip"));
    setWorking(instanceId, 0);

    const auto cancel = m_cancel;
    QtConcurrent::run([this, info, root, instanceId, cancel] {
        QString error;
        qint64 total = 0;
        QElapsedTimer since;
        since.start();
        const bool ok = PortalSettings::writeArchive(
            root, info.zipPath,
            [this, instanceId, &total, &since](qint64 done, qint64 all) {
                total = all;
                if (since.elapsed() < 120)
                    return;
                since.restart();
                const double fraction = all > 0 ? static_cast<double>(done) / static_cast<double>(all) : 0;
                QMetaObject::invokeMethod(
                    this,
                    [this, instanceId, fraction] {
                        if (m_working.contains(instanceId))
                            setWorking(instanceId, fraction);
                    },
                    Qt::QueuedConnection);
            },
            cancel.get(), &error);
        QMetaObject::invokeMethod(
            this,
            [this, info, ok, error, total, instanceId]() mutable {
                auto discard = [&info] {
                    for (const QString& path : PortalSettings::filesOfArchive(info))
                        QFile::remove(path);
                };
                if (!ok) {
                    finishWork(instanceId);
                    m_app->toast(QStringLiteral("error"), tr("%1 was not archived").arg(info.name), error);
                    return;
                }
                info.originalBytes = total;
                info.bytes = QFileInfo(info.zipPath).size();
                QString saveError;
                if (!PortalSettings::saveInfo(info, &saveError)) {
                    discard();
                    finishWork(instanceId);
                    m_app->toast(QStringLiteral("error"), tr("%1 was not archived").arg(info.name), saveError);
                    return;
                }
                InstanceItem* item = m_library->itemFor(instanceId);
                // The instance goes to the recycle bin only once the archive is safely written.
                if (!item || item->running() || item->launching() || !APPLICATION->instances()->trashInstance(instanceId)) {
                    if (item)
                        APPLICATION->instances()->setInstanceGroup(instanceId, info.group);
                    discard();
                    finishWork(instanceId);
                    m_app->toast(QStringLiteral("warning"), tr("%1 was not archived").arg(info.name),
                                 tr("The instance could not be moved to the recycle bin, so nothing was changed."));
                    return;
                }
                reloadArchives();
                finishWork(instanceId);
                scheduleRebuild();
                emit archived(instanceId, info.name, static_cast<double>(std::max<qint64>(0, info.originalBytes - info.bytes)));
            },
            Qt::QueuedConnection);
    });
}

void Storage::restore(const QString& archiveId)
{
    if (m_working.contains(archiveId))
        return;
    const auto at = std::find_if(m_archives.begin(), m_archives.end(), [&archiveId](const auto& info) { return info.archiveId == archiveId; });
    if (at == m_archives.end())
        return;
    const PortalSettings::ArchiveInfo info = *at;
    setWorking(archiveId, 0);
    QtConcurrent::run([this, info, archiveId] {
        QString error;
        const bool ok = PortalSettings::restoreArchive(info, &error);
        QMetaObject::invokeMethod(
            this,
            [this, info, archiveId, ok, error] {
                finishWork(archiveId);
                if (!ok) {
                    m_app->toast(QStringLiteral("error"), tr("%1 was not restored").arg(info.name), error);
                    return;
                }
                if (!info.group.isEmpty())
                    m_regroup.insert(info.folderName, info.group);
                // The library watches its folders, but asking makes it certain and quick.
                APPLICATION->instances()->loadList();
                reloadArchives();
                emit restored(info.name);
            },
            Qt::QueuedConnection);
    });
}

// ---- Recycle bin

void Storage::moveToRecycleBin(const QString& id)
{
    const auto at = std::find_if(m_archives.begin(), m_archives.end(), [&id](const auto& info) { return info.archiveId == id; });
    if (at != m_archives.end()) {
        Recycled entry;
        entry.id = id;
        entry.name = at->name;
        entry.bytes = static_cast<double>(at->bytes);
        entry.archive = true;
        entry.info = *at;
        const QStringList original = PortalSettings::filesOfArchive(*at);
        for (const QString& path : original) {
            QString where;
            if (!FS::trash(path, &where)) {
                // Put back what already went, so an archive is never left without its description.
                for (int i = 0; i < entry.trashed.size(); i++)
                    FS::move(entry.trashed.at(i), original.at(i));
                m_app->toast(QStringLiteral("warning"), tr("%1 was not moved").arg(at->name), tr("The recycle bin would not take it."));
                return;
            }
            entry.trashed.append(where);
        }
        m_recycled.append(entry);
        reloadArchives();
        emit movedToRecycleBin(id, entry.name, entry.bytes);
        return;
    }

    InstanceItem* item = m_library->itemFor(id);
    if (!item || !item->instance() || item->running() || item->launching()) {
        if (item)
            m_app->toast(QStringLiteral("info"), tr("Close the game first"), tr("An instance that is running cannot be moved to the recycle bin."));
        return;
    }
    // Library::remove does the work and the shell offers the Undo; if the bin refuses, the
    // shell asks about deleting for good and nothing is reported from here.
    bool removed = false;
    const auto connection = connect(
        m_library, &Library::removed, this, [&removed](const QString&, bool undoable) { removed = removed || undoable; }, Qt::DirectConnection);
    const QString name = item->name();
    const double bytes = static_cast<double>(m_sizes.value(id, 0));
    m_library->remove(item);
    disconnect(connection);
    if (removed) {
        Recycled entry;
        entry.id = id;
        entry.name = name;
        entry.bytes = bytes;
        m_recycled.append(entry);
        scheduleRebuild();
        emit movedToRecycleBin(id, name, bytes);
    }
}

void Storage::undoMove(const QString& id)
{
    int at = -1;
    if (id.isEmpty()) {
        at = static_cast<int>(m_recycled.size()) - 1;
    } else {
        for (int i = static_cast<int>(m_recycled.size()) - 1; i >= 0; i--) {
            if (m_recycled.at(i).id == id) {
                at = i;
                break;
            }
        }
    }
    if (at < 0)
        return;
    const Recycled entry = m_recycled.at(at);
    if (entry.archive) {
        const QStringList original = PortalSettings::filesOfArchive(entry.info);
        for (int i = 0; i < entry.trashed.size() && i < original.size(); i++)
            FS::move(entry.trashed.at(i), original.at(i));
        m_recycled.removeAt(at);
        reloadArchives();
    } else {
        // The launcher's own undo takes back the newest thing it moved.
        if (at != m_recycled.size() - 1)
            return;
        m_recycled.removeAt(at);
        m_library->undoRemove();
        scheduleRebuild();
    }
    emit movedBack(entry.id, entry.name, entry.bytes);
}

}  // namespace Portal
