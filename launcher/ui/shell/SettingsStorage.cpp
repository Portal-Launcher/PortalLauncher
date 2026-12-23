// SPDX-License-Identifier: GPL-3.0-only
#include "SettingsStorage.h"
#include "SystemWords.h"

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

#include "ActivityLedger.h"
#include "Application.h"
#include "BaseInstance.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "InstanceList.h"
#include "Leaving.h"
#include "NoticesBackend.h"
#include "ShellApp.h"
#include "ShellBin.h"
#include "ShellLibrary.h"
#include "ShellNotice.h"
#include "archive/Staging.h"
#include "minecraft/FolderSwap.h"
#include "minecraft/sync/SyncService.h"
#include "net/Online.h"
#include "portalsettings/DiskScan.h"
#include "portalsettings/StorageMath.h"
#include "care/Housekeeper.h"
#include "store/StoreKeeper.h"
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
        // What is left of a cache does no harm, and is cleared the next time.
        if (Leaving::begun())
            return;
        if (keep.contains(entry.fileName()))
            continue;
        if (entry.isDir() && !entry.isSymLink())
            QDir(entry.absoluteFilePath()).removeRecursively();
        else
            QFile::remove(entry.absoluteFilePath());
    }
}

// Instances this page asked the library to remove, until the library says they have gone (or were refused).
constexpr const char* kBinning = "portalBinning";
// Archives and restores under way, by instance or archive id, against their line on the activity list.
constexpr const char* kLedger = "portalLedger";

void ledgerAdd(QObject* owner, const QString& id, const QString& title, Activity::Hooks hooks)
{
    Activity* activity = Activity::current();
    if (!activity)
        return;
    QVariantMap jobs = owner->property(kLedger).toMap();
    jobs.insert(id, activity->add(QStringLiteral("archive"), title, {}, std::move(hooks)));
    owner->setProperty(kLedger, jobs);
}

void ledgerProgress(QObject* owner, const QString& id, double progress)
{
    if (Activity* activity = Activity::current())
        activity->setProgress(owner->property(kLedger).toMap().value(id).toString(), progress);
}

// Done when reason is empty.
void ledgerEnd(QObject* owner, const QString& id, const QString& reason = {})
{
    QVariantMap jobs = owner->property(kLedger).toMap();
    const QString job = jobs.take(id).toString();
    owner->setProperty(kLedger, jobs);
    Activity* activity = Activity::current();
    if (!activity || job.isEmpty())
        return;
    if (reason.isEmpty())
        activity->succeed(job);
    else
        activity->fail(job, reason);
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
    // The library moves an instance on another thread and says afterwards how it went.
    // What this page asked to have removed is kept as { id: { name, bytes, root } } until then.
    connect(m_library, &Library::leftLibrary, this, [this](const QString& id, const QString&, int removal) {
        QVariantMap binning = property(kBinning).toMap();
        if (!binning.contains(id))
            return;
        const QVariantMap asked = binning.take(id).toMap();
        setProperty(kBinning, binning);
        if (removal == 0)
            return;
        Recycled entry;
        entry.id = id;
        entry.removal = removal;
        entry.name = asked.value(QStringLiteral("name")).toString();
        entry.bytes = asked.value(QStringLiteral("bytes")).toDouble();
        entry.root = asked.value(QStringLiteral("root")).toString();
        m_recycled.append(entry);
        m_sizes.remove(id);
        scheduleRebuild();
        emit movedToRecycleBin(entry.id, entry.name, entry.bytes);
    });
    // The bin would not take it: the window asks about deleting for good, and nothing is said from here.
    connect(m_library, &Library::removeBlocked, this, [this](const QString& id) {
        QVariantMap binning = property(kBinning).toMap();
        binning.remove(id);
        setProperty(kBinning, binning);
    });
    reloadArchives();
    rebuildRows();

    // The shared mod store looks after itself from the start, whether or not this page is ever opened.
    m_keeper = new StoreKeeper(APPLICATION->instances(), this);
    connect(m_keeper, &StoreKeeper::changed, this, &Storage::storeChanged);
    connect(m_keeper, &StoreKeeper::usageChanged, this, [this] {
        m_storeRevision++;
        const auto& usage = m_keeper->usage();
        m_ownStored.clear();
        m_sharedStored.clear();
        for (auto it = usage.instances.constBegin(); it != usage.instances.constEnd(); ++it) {
            m_ownStored.insert(it.key(), it->own);
            m_sharedStored.insert(it.key(), it->shared);
        }
        m_storeEntriesBytes = usage.storeBytes;
        scheduleRebuild();
        emit storeChanged();
    });
    connect(m_keeper, &StoreKeeper::checked, this, [this] {
        emit storeChanged();
        emit filesChecked();
        measureKept();
    });
    connect(m_keeper, &StoreKeeper::deleteMeasured, this, &Storage::deleteMeasured);
    // From the start, because the bell still has what an earlier Portal said.
    connect(NoticeCentre::get(), &NoticeCentre::acted, this, [this](const QString& action, const QString&) {
        if (action == QLatin1String("keptFiles"))
            showKept();
    });
    // Long enough after start that opening the launcher stays quick; a scripted run can say how long.
    bool given = false;
    const int delay = qEnvironmentVariableIntValue("PORTAL_STORE_DELAY", &given);
    m_keeper->start(given ? delay : 20 * 1000);
    m_housekeeper = new Care::Housekeeper(APPLICATION->instances(), this);
    connect(m_housekeeper, &Care::Housekeeper::changed, this, &Storage::housekeepingChanged);
    connect(m_housekeeper, &Care::Housekeeper::cleaned, this, &Storage::measureCaches);
    m_housekeeper->start(given ? delay : 4 * 60 * 1000);
}

Storage::~Storage()
{
    // The workers only hold plain values, a shared stop flag and a guarded pointer, so they are told to
    // stop and not waited for: waiting here held the window on screen for seconds after it was closed.
    // An archive being written is a job the window asks about before it closes (Activity).
    m_cancel->store(true);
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

// The stored files only one instance uses are shown with that instance, so they are taken off the shared part.
qint64 Storage::ownStoredTotal() const
{
    // Until the shared files are measured there is nothing to take them off.
    if (m_pool <= 0)
        return 0;
    qint64 total = 0;
    for (const InstanceItem* item : m_library->instances())
        total += m_ownStored.value(item->instanceId(), 0);
    return std::min(total, m_pool);
}

qint64 Storage::ownBytesOf(const QString& instanceId) const
{
    return m_sizes.value(instanceId, 0) + (m_pool > 0 ? m_ownStored.value(instanceId, 0) : 0);
}

QVariantList Storage::parts() const
{
    QVariantList list;
    const auto parts = PortalSettings::partsInOrder(static_cast<qint64>(instancesBytes()), m_pool - ownStoredTotal(), m_downloads + m_metadata + m_logs,
                                                    m_java, m_backups, static_cast<qint64>(archivesBytes()));
    for (const auto& part : parts)
        list.append(QVariantMap{ { "key", part.key }, { "bytes", static_cast<double>(part.bytes) } });
    return list;
}

double Storage::totalBytes() const
{
    return static_cast<double>(PortalSettings::totalOf(PortalSettings::partsInOrder(static_cast<qint64>(instancesBytes()), m_pool - ownStoredTotal(),
                                                                                    m_downloads + m_metadata + m_logs, m_java, m_backups,
                                                                                    static_cast<qint64>(archivesBytes()))));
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
            total += static_cast<double>(ownBytesOf(item->instanceId()));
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
        use.bytes = ownBytesOf(use.id);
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
                               { "sharedBytes", static_cast<double>(m_pool > 0 ? m_sharedStored.value(use.id, 0) : 0) },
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
    const int scanId = ++m_scanId;
    const auto cancel = m_cancel;
    emit scanningChanged();
    // A look at the store with it, so what is shared and what is only one instance's is current too.
    if (m_keeper)
        m_keeper->sweepSoon();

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

    measureKept();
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
    if (m_scanAgain)
        rescan();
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

void Storage::measureKept()
{
    const QPointer<Storage> self(this);
    (void)QtConcurrent::run([self, folder = StoreKeeper::keptFolder()] {
        qint64 bytes = 0;
        int count = 0;
        for (const QFileInfo& file : QDir(folder).entryInfoList(QDir::Files | QDir::Hidden)) {
            bytes += file.size();
            count++;
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, bytes, count] {
                if (!self || (self->m_kept == bytes && self->m_keptCount == count))
                    return;
                self->m_kept = bytes;
                self->m_keptCount = count;
                emit self->measured();
            },
            Qt::QueuedConnection);
    });
}

// ---- Caches

void Storage::clearCaches(const QStringList& keys, const QString& announce)
{
    // An install under way reads what it has just downloaded from there.
    const bool usedByInstalls = keys.contains(QLatin1String("downloads")) || keys.contains(QLatin1String("metadata"));
    if (const Activity* activity = Activity::current(); usedByInstalls && activity && activity->busy() > 0) {
        m_app->toast(QStringLiteral("info"), tr("Portal is still busy"), tr("Let the downloads finish, then clear these."));
        return;
    }
    // What nobody can fetch again stays, whoever asks.
    if (Net::Online::silent() && usedByInstalls) {
        say(QStringLiteral("info"), tr("Not without a connection"), tr("What is in there could not be downloaded again now, and games may need it to start."));
        return;
    }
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

// ---- The shared mod store

QVariantMap Storage::housekeeping() const
{
    return m_housekeeper ? m_housekeeper->about() : QVariantMap{};
}

void Storage::setHousekeeping(bool on)
{
    if (m_housekeeper)
        m_housekeeper->setOn(on);
}

QString Storage::storeState() const
{
    return m_keeper ? m_keeper->state() : QStringLiteral("idle");
}

double Storage::storeProgress() const
{
    return m_keeper ? m_keeper->progress() : 0;
}

QVariantMap Storage::sharing() const
{
    QVariantMap out{ { "known", false } };
    if (m_keeper && !m_keeper->hasUsage())
        m_keeper->wantUsage();
    if (!m_keeper || !m_keeper->hasUsage())
        return out;
    const auto& usage = m_keeper->usage();
    out.insert("known", true);
    out.insert("entries", usage.entries);
    out.insert("storeBytes", static_cast<double>(usage.storeBytes));
    out.insert("sharedFiles", usage.sharedEntries);
    out.insert("sharedBytes", static_cast<double>(usage.sharedBytes));
    out.insert("savedBytes", static_cast<double>(usage.savedBytes));
    out.insert("heldBytes", static_cast<double>(usage.heldByBackups + usage.heldElsewhere));
    out.insert("heldByBackups", static_cast<double>(usage.heldByBackups));
    out.insert("heldElsewhere", static_cast<double>(usage.heldElsewhere));
    out.insert("unusedBytes", static_cast<double>(usage.unusedBytes));
    QVariantList apart;
    int waiting = 0;
    if (m_keeper->hasReport()) {
        const auto& report = m_keeper->lastReport();
        out.insert("linked", report.linked);
        out.insert("freed", static_cast<double>(report.bytesFreed));
        for (auto it = report.apart.constBegin(); it != report.apart.constEnd(); ++it)
            apart.append(QVariantMap{ { "folder", QDir::toNativeSeparators(it.key()) }, { "why", it.value() } });
        // Only the games still running now: one that closed since has been seen to again.
        for (const QString& id : report.running) {
            const InstanceItem* item = m_library->itemFor(id);
            if (item && (item->running() || item->launching()))
                waiting++;
        }
    }
    out.insert("apart", apart);
    out.insert("waitingOnGames", waiting);
    out.insert("paused", m_keeper->hasReport() && m_keeper->lastReport().yielded && !m_library->running().isEmpty());
    return out;
}

QVariantMap Storage::fileCheck() const
{
    QVariantMap out{ { "done", false } };
    if (!m_keeper || !m_keeper->hasCheck())
        return out;
    const auto& check = m_keeper->lastCheck();
    const auto namesOf = [&check](const QStringList& all) {
        QStringList out;
        for (const QString& sha1 : all) {
            const QStringList names = check.where.value(sha1);
            out.append(names.isEmpty() ? sha1.left(12) : QFileInfo(names.first()).fileName());
        }
        return out;
    };
    out.insert("done", true);
    out.insert("entries", check.entries);
    out.insert("bytes", static_cast<double>(check.bytes));
    out.insert("damaged", static_cast<int>(check.damaged.size()));
    out.insert("repaired", static_cast<int>(check.repaired.size()));
    out.insert("lost", namesOf(check.lost));
    out.insert("waiting", namesOf(check.waiting));
    out.insert("released", check.released);
    QStringList kept;
    for (const auto& [name, path] : check.kept)
        kept.append(name);
    out.insert("kept", kept);
    out.insert("spoilt", static_cast<int>(check.spoilt.size()));
    out.insert("busy", static_cast<int>(check.busy.size()));
    return out;
}

void Storage::showKept()
{
    const QDir folder(StoreKeeper::keptFolder());
    if (folder.exists() && !folder.isEmpty())
        DesktopServices::openPath(folder.path());
    else
        say(QStringLiteral("info"), tr("Nothing is kept there any more"), tr("The files Portal put aside have been moved or deleted since."));
}

void Storage::shareNow()
{
    if (m_keeper)
        m_keeper->shareNow();
}

void Storage::checkFiles()
{
    if (m_keeper)
        m_keeper->checkFiles();
}

int Storage::alsoIn(const QString& filePath) const
{
    // Worked out the first time a row asks, not at every start.
    if (m_keeper && !m_keeper->hasUsage())
        m_keeper->wantUsage();
    return m_keeper ? m_keeper->alsoIn(filePath) : 0;
}

void Storage::measureDelete(const QString& instanceId)
{
    if (m_keeper)
        m_keeper->measureDelete(instanceId);
}

// ---- Archives

void Storage::reloadArchives()
{
    // While that folder is not there its name still goes along: a restore then says which one is missing.
    const QString missing = APPLICATION->instances()->missingMainDir();
    m_archives = PortalSettings::listArchives(PortalSettings::archiveFolder(APPLICATION->dataRoot()), missing.isEmpty() ? APPLICATION->instances()->primaryDir() : missing);
    // A restore that was cut off leaves gigabytes nobody would find.
    QSet<QString> folders;
    for (const auto& info : std::as_const(m_archives))
        folders.insert(info.instancesDir);
    folders.remove(QString());
    if (!folders.isEmpty()) {
        (void)QtConcurrent::run([folders] {
            for (const QString& folder : folders)
                MMCZip::Staging::settle(folder);
        });
    }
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
    ledgerProgress(this, id, progress > 0 ? progress : -1);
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
    if (FolderSwap::beingRead(root)) {
        m_app->toast(QStringLiteral("info"), tr("%1 was not archived").arg(item->name()), tr("It is being copied or exported right now. Try again when that is done."));
        return;
    }
    // The files are read one after the other. A game started meanwhile would leave a world that is half old and half new.
    if (!FolderSwap::claim(root, tr("It is being archived right now. Stop that first to play it."))) {
        m_app->toast(QStringLiteral("info"), tr("%1 was not archived").arg(item->name()), FolderSwap::settle(root));
        return;
    }
    PortalSettings::ArchiveInfo info;
    const QString folder = PortalSettings::archiveFolder(APPLICATION->dataRoot());
    const QDateTime now = QDateTime::currentDateTime();
    info.archiveId = PortalSettings::newArchiveId(folder, instanceId, now);
    info.name = item->name();
    info.iconKey = item->iconKey();
    info.loader = item->loader();
    info.mcVersion = item->mcVersion();
    info.group = item->group();
    info.folderName = QFileInfo(root).fileName();
    info.instancesDir = QFileInfo(root).absolutePath();
    info.archivedAtMs = now.toMSecsSinceEpoch();
    info.zipPath = PortalSettings::zipPathFor(folder, info.archiveId);
    setWorking(instanceId, 0);

    // Its own flag, so stopping this archive leaves the rest of the page's work alone. Closing the
    // window stops it too, and the window waits for that before it goes.
    const auto cancel = std::make_shared<std::atomic_bool>(false);
    const auto pageGone = m_cancel;
    const QPointer<Storage> self(this);
    Activity::Hooks hooks;
    hooks.cancel = [cancel] { cancel->store(true); };
    hooks.retry = [self, instanceId] {
        if (self)
            self->archive(instanceId);
    };
    ledgerAdd(this, instanceId, tr("Archiving %1").arg(info.name), std::move(hooks));
    connect(this, &QObject::destroyed, qApp, [cancel] { cancel->store(true); });
    (void)QtConcurrent::run([self, info, root, instanceId, cancel, pageGone]() mutable {
        if (pageGone->load())
            cancel->store(true);
        QString error;
        qint64 total = 0;
        QElapsedTimer since;
        since.start();
        bool ok = PortalSettings::writeArchive(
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
        // The instance only leaves once its archive is safe, with the description that brings it back.
        if (ok) {
            info.originalBytes = total;
            info.bytes = QFileInfo(info.zipPath).size();
            ok = !cancel->load() && PortalSettings::saveInfo(info, &error);
        }
        // Straight to the recycle bin, not through the library's own undo: taking an archive back
        // is Restore, and the library's undo must keep meaning the instance removed last.
        // Whatever the bin says: once the instance is not there anymore, the archive is what is left of it.
        if (ok && (cancel->load() || (!Bin::toBin(root, nullptr) && QFileInfo::exists(root + QStringLiteral("/instance.cfg"))))) {
            ok = false;
            error = (OnWindows ? tr("The instance could not be moved to the recycle bin, so nothing was changed.") : tr("The instance could not be moved to the trash, so nothing was changed."));
        }
        // Stopped or broken half way: no part of an archive is left behind, even with the page gone.
        if (!ok) {
            for (const QString& path : PortalSettings::filesOfArchive(info))
                QFile::remove(path);
        }
        // An empty reason is how a stop is told apart from a failure.
        if (!ok && cancel->load())
            error.clear();
        QMetaObject::invokeMethod(
            qApp,
            [self, info, root, ok, error, instanceId] {
                FolderSwap::release(root);
                if (ok)
                    Care::Housekeeper::forget(root);
                if (auto* sync = Sync::Service::instance(); ok && sync)
                    sync->forget(instanceId);
                if (self)
                    self->finishArchive(instanceId, info, root, ok, error);
            },
            Qt::QueuedConnection);
    });
}

// Back on the GUI thread with the archive made and the instance gone, or neither.
void Storage::finishArchive(const QString& instanceId, const PortalSettings::ArchiveInfo& info, const QString& root, bool ok, const QString& error)
{
    if (!ok) {
        // Stopped from the activity list or by closing: nothing to report, the instance is as it was.
        if (error.isEmpty()) {
            finishWork(instanceId);
            QVariantMap jobs = property(kLedger).toMap();
            const QString job = jobs.take(instanceId).toString();
            setProperty(kLedger, jobs);
            if (Activity* activity = Activity::current())
                activity->drop(job);
            return;
        }
        finishWork(instanceId);
        ledgerEnd(this, instanceId, error);
        m_app->toast(QStringLiteral("error"), tr("%1 was not archived").arg(info.name), error);
        return;
    }
    m_sizes.remove(instanceId);
    // The launcher watches its folders, but asking makes it certain and quick.
    APPLICATION->instances()->loadList();
    reloadArchives();
    finishWork(instanceId);
    ledgerEnd(this, instanceId);
    scheduleRebuild();
    emit archived(instanceId, info.name, static_cast<double>(std::max<qint64>(0, info.originalBytes - info.bytes)));
}

void Storage::restore(const QString& asked)
{
    auto at = std::find_if(m_archives.begin(), m_archives.end(), [&asked](const auto& info) { return info.archiveId == asked; });
    // The page's Undo names an archive by "ar-" and the instance id; archives are dated now, and the
    // newest of that instance is the one just made (the list is newest first).
    if (at == m_archives.end())
        at = std::find_if(m_archives.begin(), m_archives.end(), [&asked](const auto& info) { return PortalSettings::isArchiveOf(info.archiveId, asked); });
    if (at == m_archives.end() || m_working.contains(at->archiveId))
        return;
    const PortalSettings::ArchiveInfo info = *at;
    const QString archiveId = info.archiveId;
    // Unpacking has no steps to count, so the bar only says that it is busy.
    setWorking(archiveId, 0);
    const QPointer<Storage> self(this);
    // Unpacking half way and stopping would leave half an instance, so a restore is waited for, not stopped.
    Activity::Hooks hooks;
    hooks.retry = [self, archiveId] {
        if (self)
            self->restore(archiveId);
    };
    ledgerAdd(this, archiveId, tr("Restoring %1").arg(info.name), std::move(hooks));
    (void)QtConcurrent::run([self, info, archiveId] {
        QString error;
        const bool ok = PortalSettings::restoreArchive(info, &error);
        // Unpacked and checked, the archive has done its work. The recycle bin keeps it a while longer.
        if (ok) {
            for (const QString& path : PortalSettings::filesOfArchive(info)) {
                if (!Bin::toBin(path))
                    QFile::remove(path);
            }
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, info, archiveId, ok, error] {
                if (!self)
                    return;
                self->finishWork(archiveId);
                ledgerEnd(self, archiveId, ok ? QString() : (error.isEmpty() ? tr("It did not finish.") : error));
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
            if (!Bin::toBin(path, &where)) {
                // Put back what already went, so an archive is never left without its description.
                for (int i = 0; i < entry.trashed.size(); i++)
                    FS::move(entry.trashed.at(i), original.at(i));
                m_app->toast(QStringLiteral("warning"), tr("%1 was not moved").arg(at->name), (OnWindows ? tr("The recycle bin would not take it.") : tr("The trash would not take it.")));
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
        m_app->toast(QStringLiteral("info"), tr("Close the game first"), (OnWindows ? tr("An instance that is running cannot be moved to the recycle bin.") : tr("An instance that is running cannot be moved to the trash.")));
        return;
    }
    // Library::remove does the work, on another thread; what it says when it is done finishes this (see the constructor).
    QVariantMap binning = property(kBinning).toMap();
    if (binning.contains(id))
        return;
    binning.insert(id, QVariantMap{ { "name", item->name() },
                                    { "bytes", static_cast<double>(m_sizes.value(id, 0)) },
                                    { "root", item->instance()->instanceRoot() } });
    setProperty(kBinning, binning);
    m_library->remove(item);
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
            m_app->toast(QStringLiteral("warning"), tr("%1 could not be taken back").arg(entry.name), (OnWindows ? tr("Look for it in the recycle bin.") : tr("Look for it in the trash.")));
            return;
        }
    } else {
        // The window's own Undo may have brought it back already. When it did not come back, the library has said so.
        const bool back = m_library->undoRemove(entry.removal);
        scheduleRebuild();
        if (!back && !QDir(entry.root).exists())
            return;
    }
    emit movedBack(entry.id, entry.name, entry.bytes);
}

}  // namespace Portal
