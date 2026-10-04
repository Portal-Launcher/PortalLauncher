// SPDX-License-Identifier: GPL-3.0-only
#include "SettingsStorage.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QThreadPool>
#include <QUrl>
#include <QtConcurrentRun>

#include <algorithm>
#include <functional>

#include "Application.h"
#include "BaseInstance.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "InstanceList.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "portalsettings/DiskScan.h"
#include "portalsettings/StorageMath.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

namespace {

// Folders inside an instance that hold the flat resource files the pool can link.
const QStringList kLinkedFolders = { QStringLiteral("mods"), QStringLiteral("resourcepacks"), QStringLiteral("texturepacks"),
                                     QStringLiteral("shaderpacks"), QStringLiteral("datapacks") };

// The game keeps its files in minecraft/ on launcher instances and .minecraft/ on imported ones.
const QStringList kGameFolders = { QStringLiteral("minecraft"), QStringLiteral(".minecraft") };

constexpr int kLogAgeDays = 30;

using InstancePairs = QList<QPair<QString, QString>>;  // id and root

// Where everything is, read on the GUI thread and handed to the workers as plain text.
struct Places {
    QString pool;  // files the content pool keeps once and links into instances
    QString libraries;  // game libraries every instance of a version shares
    QString assets;  // sounds and textures of the game itself, shared the same way
    QString cache;  // what the launcher downloaded and can download again
    QString meta;  // version lists
    QString logs;  // the launcher's own logs
    QString java;
    InstancePairs instances;
};

Places placesFor(const InstancePairs& instances)
{
    const QDir data(APPLICATION->dataRoot());
    Places p;
    p.cache = data.absoluteFilePath(QStringLiteral("cache"));
    p.pool = data.absoluteFilePath(QStringLiteral("cache/content"));
    p.libraries = data.absoluteFilePath(QStringLiteral("libraries"));
    p.assets = data.absoluteFilePath(QStringLiteral("assets"));
    p.meta = data.absoluteFilePath(QStringLiteral("meta"));
    p.logs = data.absoluteFilePath(QStringLiteral("logs"));
    p.java = data.absoluteFilePath(APPLICATION->javaPath());
    p.instances = instances;
    return p;
}

PortalSettings::ScanOptions oldLogOptions(const std::atomic_bool* cancel)
{
    PortalSettings::ScanOptions options;
    options.cancel = cancel;
    options.olderThan = QDateTime::currentDateTime().addDays(-kLogAgeDays);
    return options;
}

// The game logs and crash reports of one instance that are older than a month.
// A log the game is writing now is newer than that.
QStringList oldGameLogs(const QString& instanceRoot, const std::atomic_bool* cancel)
{
    const PortalSettings::ScanOptions options = oldLogOptions(cancel);
    QStringList files;
    for (const QString& game : kGameFolders) {
        for (const QString& sub : { QStringLiteral("logs"), QStringLiteral("crash-reports") })
            files += PortalSettings::filesOf(FS::PathCombine(instanceRoot, game, sub), options);
    }
    return files;
}

// Everything the "old logs" cache would clear: the launcher's own old logs and those of every instance.
QStringList oldLogFiles(const Places& places, const std::atomic_bool* cancel)
{
    QStringList files = PortalSettings::filesOf(places.logs, oldLogOptions(cancel));
    for (const auto& instance : places.instances)
        files += oldGameLogs(instance.second, cancel);
    return files;
}

qint64 sizeOfFiles(const QStringList& files)
{
    qint64 total = 0;
    for (const QString& file : files)
        total += QFileInfo(file).size();
    return total;
}

// What `downloads` covers: everything the launcher fetched into cache/ except the shared pool,
// which is not a cache at all. Each file comes back when something asks for it.
PortalSettings::ScanOptions downloadOptions(const std::atomic_bool* cancel)
{
    PortalSettings::ScanOptions options;
    options.cancel = cancel;
    options.skipFolders = { QStringLiteral("content") };
    return options;
}

// Empties a folder and keeps the folder. Files that are in use stay; nothing here throws.
void emptyFolder(const QString& path, const QStringList& keep = {})
{
    const QDir dir(path);
    for (const QFileInfo& entry : dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
        if (keep.contains(entry.fileName()))
            continue;
        if (entry.isDir() && !entry.isSymLink())
            QDir(entry.absoluteFilePath()).removeRecursively();
        else
            QFile::remove(entry.absoluteFilePath());
    }
}

// To the recycle bin, saying where it went. A scripted run works on throwaway files and
// must not fill the real bin with them, so there a folder inside its data folder stands in.
bool toBin(const QString& path, QString* where)
{
#ifdef LAUNCHER_UI_DRIVER
    if (UiDriver::requested()) {
        const QDir bin(FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("scripted-bin")));
        QString target = bin.filePath(QFileInfo(path).fileName());
        for (int n = 2; QFileInfo::exists(target); n++)
            target = bin.filePath(QStringLiteral("%1 (%2)").arg(QFileInfo(path).fileName()).arg(n));
        if (!FS::move(path, target))
            return false;
        if (where)
            *where = target;
        return true;
    }
#endif
    return FS::trash(path, where);
}

QUrl iconUrl(const QString& key)
{
    QUrl icon;
    icon.setScheme(QStringLiteral("image"));
    icon.setHost(QStringLiteral("icon"));
    icon.setPath(QLatin1Char('/') + key);
    return icon;
}

}  // namespace

Storage::Storage(App* app, Library* library, QObject* parent) : QObject(parent), m_app(app), m_library(library)
{
    m_cancel = std::make_shared<std::atomic_bool>(false);
    m_rebuildTimer.setSingleShot(true);
    m_rebuildTimer.setInterval(150);
    connect(&m_rebuildTimer, &QTimer::timeout, this, &Storage::rebuildRows);
    connect(m_library, &Library::changed, this, &Storage::scheduleRebuild);
    // The library's undo takes back the newest thing it removed. Once something else has been
    // removed, an instance this page sent to the recycle bin earlier is no longer that.
    connect(m_library, &Library::removed, this, [this] {
        if (!m_removing)
            m_recycled.removeIf([](const Recycled& entry) { return !entry.archive; });
    });
    reloadArchives();
    rebuildRows();
}

Storage::~Storage()
{
    // The workers only hold plain values and a guarded pointer, but they should not outlive the launcher either.
    m_cancel->store(true);
    if (m_task)
        m_task->abort();
    QThreadPool::globalInstance()->waitForDone(3000);
}

InstancePairs Storage::instancePairs() const
{
    InstancePairs pairs;
    for (const InstanceItem* item : m_library->instances()) {
        if (item->instance())
            pairs.append({ item->instanceId(), item->instance()->instanceRoot() });
    }
    return pairs;
}

QStringList Storage::instanceRoots() const
{
    QStringList roots;
    for (const auto& pair : instancePairs())
        roots.append(pair.second);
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
    const auto parts = PortalSettings::partsInOrder(static_cast<qint64>(instancesBytes()), m_pool, m_downloads + m_metadata + m_logs, m_java,
                                                    m_backups, static_cast<qint64>(archivesBytes()));
    for (const auto& part : parts)
        list.append(QVariantMap{ { "key", part.key }, { "bytes", static_cast<double>(part.bytes) } });
    return list;
}

double Storage::totalBytes() const
{
    return static_cast<double>(PortalSettings::totalOf(PortalSettings::partsInOrder(
        static_cast<qint64>(instancesBytes()), m_pool, m_downloads + m_metadata + m_logs, m_java, m_backups, static_cast<qint64>(archivesBytes()))));
}

QVariantList Storage::caches() const
{
    return QVariantList{ QVariantMap{ { "key", "downloads" }, { "bytes", static_cast<double>(m_downloads) } },
                         QVariantMap{ { "key", "metadata" }, { "bytes", static_cast<double>(m_metadata) } },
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
        if (old)
            stale.append(row);
        if (idle > longestDays) {
            longestDays = idle;
            longest = row;
        }
    }
    m_rows = rows;
    m_stale = stale;
    m_staleBytes = static_cast<double>(PortalSettings::staleBytes(uses, now, staleMonths()));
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
    if (m_scanning) {
        m_scanAgain = true;
        return;
    }
    m_scanAgain = false;
    m_everScanned = true;
    m_scanning = true;
    // What was found or freed belongs to the numbers that are about to be replaced.
    if (!m_afterReclaim && (m_reclaimState == QLatin1String("done") || m_reclaimState == QLatin1String("planned"))) {
        m_reclaimState = QStringLiteral("idle");
        m_plan = {};
    }
    const int scanId = ++m_scanId;
    const auto cancel = m_cancel;
    emit scanningChanged();
    emit reclaimChanged();

    const Places in = placesFor(instancePairs());
    m_pendingWorkers = 2;

    // Each number goes back to the GUI thread as it is found. The worker never touches this object.
    const QPointer<Storage> self(this);
    auto post = [self, scanId](const Found& found) {
        QMetaObject::invokeMethod(
            qApp,
            [self, scanId, found] {
                if (self)
                    self->take(scanId, found);
            },
            Qt::QueuedConnection);
    };

    // First worker: what instances share, then each instance. The shared files go first because
    // a file linked into an instance from the pool is counted once, with the pool.
    (void)QtConcurrent::run([cancel, in, post] {
        QSet<PortalSettings::FileKey> pooled;
        qint64 shared = 0;
        {
            QDirIterator it(in.pool, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
            while (it.hasNext() && !cancel->load()) {
                it.next();
                shared += it.fileInfo().size();
                if (const auto id = PortalSettings::identityOf(it.filePath()); id && id->links > 1)
                    pooled.insert(id->key);
            }
        }
        PortalSettings::ScanOptions plain;
        plain.cancel = cancel.get();
        shared += PortalSettings::sizeOf(in.libraries, plain);
        shared += PortalSettings::sizeOf(in.assets, plain);
        post({ QStringLiteral("pool"), QString(), shared, 0 });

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
            // Its old logs are counted with the caches, where they can be cleared, so not here as well.
            const qint64 bytes = PortalSettings::sizeOf(instance.second, options) - sizeOfFiles(oldGameLogs(instance.second, cancel.get()));
            post({ QStringLiteral("instance"), instance.first, std::max<qint64>(0, bytes), 0 });
        }
        post({ QStringLiteral("done"), QString(), 0, 0 });
    });

    // Second worker: caches, Java, backups.
    (void)QtConcurrent::run([cancel, in, post] {
        PortalSettings::ScanOptions plain;
        plain.cancel = cancel.get();
        post({ QStringLiteral("downloads"), QString(), PortalSettings::sizeOf(in.cache, downloadOptions(cancel.get())), 0 });
        post({ QStringLiteral("metadata"), QString(), PortalSettings::sizeOf(in.meta, plain), 0 });
        post({ QStringLiteral("logs"), QString(), sizeOfFiles(oldLogFiles(in, cancel.get())), 0 });
        post({ QStringLiteral("java"), QString(), PortalSettings::sizeOf(in.java, plain), 0 });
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
        post({ QStringLiteral("backups"), QString(), backups, count });
        post({ QStringLiteral("done"), QString(), 0, 0 });
    });
}

void Storage::take(int scanId, const Found& found)
{
    // A number from a measuring that has been replaced by a newer one.
    if (scanId != m_scanId)
        return;
    if (found.what == QLatin1String("instance")) {
        m_sizes.insert(found.id, found.bytes);
        scheduleRebuild();
        return;
    }
    if (found.what == QLatin1String("done")) {
        if (--m_pendingWorkers == 0)
            finishScan();
        return;
    }
    if (found.what == QLatin1String("pool"))
        m_pool = found.bytes;
    else if (found.what == QLatin1String("downloads"))
        m_downloads = found.bytes;
    else if (found.what == QLatin1String("metadata"))
        m_metadata = found.bytes;
    else if (found.what == QLatin1String("logs"))
        m_logs = found.bytes;
    else if (found.what == QLatin1String("java"))
        m_java = found.bytes;
    else if (found.what == QLatin1String("backups")) {
        m_backups = found.bytes;
        m_backupCount = found.count;
    }
    emit measured();
}

void Storage::finishScan()
{
    // The rows are up to date before anybody is told the measuring is over.
    m_rebuildTimer.stop();
    rebuildRows();
    m_scanning = false;
    m_scannedAt = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
    emit scanningChanged();
    if (m_scanAgain) {
        rescan();
        return;
    }
    m_afterReclaim = false;
}

// Measures the caches again, after something cleared them.
void Storage::measureCaches()
{
    const auto cancel = m_cancel;
    const Places in = placesFor(instancePairs());
    const QPointer<Storage> self(this);
    (void)QtConcurrent::run([self, cancel, in] {
        PortalSettings::ScanOptions plain;
        plain.cancel = cancel.get();
        const qint64 downloads = PortalSettings::sizeOf(in.cache, downloadOptions(cancel.get()));
        const qint64 metadata = PortalSettings::sizeOf(in.meta, plain);
        const qint64 logs = sizeOfFiles(oldLogFiles(in, cancel.get()));
        QMetaObject::invokeMethod(
            qApp,
            [self, downloads, metadata, logs] {
                if (!self)
                    return;
                self->m_downloads = downloads;
                self->m_metadata = metadata;
                self->m_logs = logs;
                emit self->measured();
            },
            Qt::QueuedConnection);
    });
}

// ---- Caches

void Storage::clearCaches(const QStringList& keys, const QString& announce)
{
    const auto cancel = m_cancel;
    const Places in = placesFor(instancePairs());
    const QPointer<Storage> self(this);
    (void)QtConcurrent::run([self, keys, announce, cancel, in] {
        // The folders stay and what is in them goes. The launcher notices a missing file
        // and fetches it again the next time something asks for it.
        if (keys.contains(QLatin1String("downloads")))
            emptyFolder(in.cache, { QStringLiteral("content") });
        if (keys.contains(QLatin1String("metadata")))
            emptyFolder(in.meta);
        if (keys.contains(QLatin1String("logs"))) {
            for (const QString& file : oldLogFiles(in, cancel.get()))
                QFile::remove(file);
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, announce] {
                if (!self)
                    return;
                emit self->cacheCleared(announce);
                // Whatever was in use and stayed behind shows up in the new numbers.
                self->measureCaches();
            },
            Qt::QueuedConnection);
    });
}

void Storage::clearCache(const QString& key)
{
    if (key == QLatin1String("downloads") || key == QLatin1String("metadata") || key == QLatin1String("logs"))
        clearCaches({ key }, key);
}

void Storage::clearAllCaches()
{
    clearCaches({ QStringLiteral("downloads"), QStringLiteral("metadata"), QStringLiteral("logs") }, QString());
}

// ---- Duplicate files

void Storage::findDuplicates()
{
    if (m_reclaimState == QLatin1String("working") || m_reclaimState == QLatin1String("planning"))
        return;
    m_reclaimState = QStringLiteral("planning");
    m_reclaimProgress = 0;
    m_plan = {};
    m_planRoots = instanceRoots();
    emit reclaimChanged();

    // The same two steps as the classic window: a run that only looks, and one that links.
    auto* task = new ContentPoolDedupTask(m_planRoots, this);
    m_task = task;
    connect(task, &Task::progress, this, [this](qint64 current, qint64 total) {
        m_reclaimProgress = total > 0 ? static_cast<double>(current) / static_cast<double>(total) : 0;
        emit reclaimChanged();
    });
    auto settle = [this, task](bool ok) {
        m_plan = ok ? task->plan() : ContentPoolDedupTask::Plan{};
        m_reclaimState = ok ? QStringLiteral("planned") : QStringLiteral("idle");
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
    if (m_reclaimState != QLatin1String("planned") || m_plan.isEmpty())
        return;
    // An instance came or went since the look: the plan is for a library that is no longer there.
    if (m_planRoots != instanceRoots()) {
        findDuplicates();
        return;
    }
    if (!m_library->running().isEmpty()) {
        m_app->toast(QStringLiteral("info"), tr("Close the game first"), tr("Files a running game has open cannot be shared."));
        return;
    }
    auto* task = new ContentPoolDedupTask(m_plan, this);
    m_task = task;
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
        m_plan = {};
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
        list.append(QVariantMap{ { "archiveId", info.archiveId },
                                 { "name", info.name },
                                 { "icon", iconUrl(info.iconKey) },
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
    const QPointer<Storage> self(this);
    (void)QtConcurrent::run([self, info, root, instanceId, cancel] {
        QString error;
        qint64 total = 0;
        QElapsedTimer since;
        since.start();
        const bool ok = PortalSettings::writeArchive(
            root, info.zipPath,
            [self, instanceId, &total, &since](qint64 done, qint64 all) {
                total = all;
                // A few times a second is plenty for a progress bar.
                if (since.elapsed() < 120)
                    return;
                since.restart();
                const double fraction = all > 0 ? static_cast<double>(done) / static_cast<double>(all) : 0;
                QMetaObject::invokeMethod(
                    qApp,
                    [self, instanceId, fraction] {
                        if (self && self->m_working.contains(instanceId))
                            self->setWorking(instanceId, fraction);
                    },
                    Qt::QueuedConnection);
            },
            cancel.get(), &error);
        QMetaObject::invokeMethod(
            qApp,
            [self, info, root, ok, error, total, instanceId] {
                if (self)
                    self->finishArchive(instanceId, info, root, ok, total, error);
            },
            Qt::QueuedConnection);
    });
}

// Back on the GUI thread with the zip written (or not). The instance only leaves once its archive is safe.
void Storage::finishArchive(const QString& instanceId, PortalSettings::ArchiveInfo info, const QString& root, bool ok, qint64 total, const QString& error)
{
    auto discard = [&info] {
        for (const QString& path : PortalSettings::filesOfArchive(info))
            QFile::remove(path);
    };
    auto fail = [&](const QString& why) {
        discard();
        finishWork(instanceId);
        m_app->toast(QStringLiteral("error"), tr("%1 was not archived").arg(info.name), why);
    };
    if (!ok) {
        fail(error);
        return;
    }
    info.originalBytes = total;
    info.bytes = QFileInfo(info.zipPath).size();
    QString saveError;
    if (!PortalSettings::saveInfo(info, &saveError)) {
        fail(saveError);
        return;
    }
    const InstanceItem* item = m_library->itemFor(instanceId);
    if (item && (item->running() || item->launching())) {
        fail(tr("The game was started while the archive was being made, so the instance stays as it is."));
        return;
    }
    // Straight to the recycle bin, not through the library's own undo: taking an archive back
    // is Restore, and the library's undo must keep meaning the instance removed last.
    if (!toBin(root, nullptr)) {
        fail(tr("The instance could not be moved to the recycle bin, so nothing was changed."));
        return;
    }
    m_sizes.remove(instanceId);
    // The launcher watches its folders, but asking makes it certain and quick.
    APPLICATION->instances()->loadList();
    reloadArchives();
    finishWork(instanceId);
    scheduleRebuild();
    emit archived(instanceId, info.name, static_cast<double>(std::max<qint64>(0, info.originalBytes - info.bytes)));
}

void Storage::restore(const QString& archiveId)
{
    if (m_working.contains(archiveId))
        return;
    const auto at = std::find_if(m_archives.begin(), m_archives.end(), [&archiveId](const auto& info) { return info.archiveId == archiveId; });
    if (at == m_archives.end())
        return;
    const PortalSettings::ArchiveInfo info = *at;
    // Unpacking has no steps to count, so the bar only says that it is busy.
    setWorking(archiveId, 0);
    const QPointer<Storage> self(this);
    (void)QtConcurrent::run([self, info, archiveId] {
        QString error;
        const bool ok = PortalSettings::restoreArchive(info, &error);
        QMetaObject::invokeMethod(
            qApp,
            [self, info, archiveId, ok, error] {
                if (!self)
                    return;
                self->finishWork(archiveId);
                if (!ok) {
                    self->m_app->toast(QStringLiteral("error"), tr("%1 was not restored").arg(info.name), error);
                    return;
                }
                APPLICATION->instances()->loadList();
                // The group it was in is still written down under its folder name, unless it was the only one in it.
                if (!info.group.isEmpty() && APPLICATION->instances()->getInstanceById(info.folderName))
                    APPLICATION->instances()->setInstanceGroup(info.folderName, info.group);
                self->reloadArchives();
                self->scheduleRebuild();
                emit self->restored(info.name);
                // The instance is back on disk and has no size yet.
                if (self->m_everScanned)
                    self->rescan();
            },
            Qt::QueuedConnection);
    });
}

// ---- Recycle bin

void Storage::moveToRecycleBin(const QString& id)
{
    const auto at = std::find_if(m_archives.begin(), m_archives.end(), [&id](const auto& info) { return info.archiveId == id; });
    if (at != m_archives.end()) {
        if (m_working.contains(id))
            return;
        Recycled entry;
        entry.id = id;
        entry.name = at->name;
        entry.bytes = static_cast<double>(at->bytes);
        entry.archive = true;
        entry.info = *at;
        const QStringList original = PortalSettings::filesOfArchive(*at);
        for (const QString& path : original) {
            QString where;
            if (!toBin(path, &where)) {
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
    if (!item || !item->instance() || m_working.contains(id))
        return;
    if (item->running() || item->launching()) {
        m_app->toast(QStringLiteral("info"), tr("Close the game first"), tr("An instance that is running cannot be moved to the recycle bin."));
        return;
    }
    // Library::remove does the work. If the bin refuses, the window asks about deleting
    // for good and nothing is reported from here.
    bool removed = false;
    const auto connection = connect(
        m_library, &Library::removed, this, [&removed](const QString&, bool undoable) { removed = removed || undoable; }, Qt::DirectConnection);
    const QString name = item->name();
    const QString root = item->instance()->instanceRoot();
    const double bytes = static_cast<double>(m_sizes.value(id, 0));
    m_removing = true;
    m_library->remove(item);
    m_removing = false;
    disconnect(connection);
    if (!removed)
        return;
    // Only the newest removal can be taken back, as in the library.
    m_recycled.removeIf([](const Recycled& entry) { return !entry.archive; });
    Recycled entry;
    entry.id = id;
    entry.name = name;
    entry.bytes = bytes;
    entry.root = root;
    m_recycled.append(entry);
    scheduleRebuild();
    emit movedToRecycleBin(id, name, bytes);
}

void Storage::undoMove(const QString& id)
{
    int at = -1;
    for (int i = static_cast<int>(m_recycled.size()) - 1; i >= 0; i--) {
        if (id.isEmpty() || m_recycled.at(i).id == id) {
            at = i;
            break;
        }
    }
    if (at < 0)
        return;
    const Recycled entry = m_recycled.takeAt(at);
    if (entry.archive) {
        const QStringList original = PortalSettings::filesOfArchive(entry.info);
        bool back = true;
        for (int i = 0; i < entry.trashed.size() && i < original.size(); i++)
            back = FS::move(entry.trashed.at(i), original.at(i)) && back;
        reloadArchives();
        if (!back) {
            m_app->toast(QStringLiteral("warning"), tr("%1 could not be taken back").arg(entry.name), tr("Look for it in the recycle bin."));
            return;
        }
    } else {
        // The window's own Undo may have brought it back already; a second undo would take back something older.
        if (!QFileInfo::exists(entry.root))
            m_library->undoRemove();
        scheduleRebuild();
    }
    emit movedBack(entry.id, entry.name, entry.bytes);
}

}  // namespace Portal
