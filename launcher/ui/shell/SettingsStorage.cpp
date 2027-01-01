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
#include <QJsonObject>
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
#include "net/ContentCache.h"
#include "net/Online.h"
#include "portalsettings/DiskScan.h"
#include "portalsettings/StorageMath.h"
#include "care/Housekeeper.h"
#include "diskpress/Press.h"
#include "diskpress/Smaller.h"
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

// Before the instance id in `working`, so clearing backups does not look like archiving.
const QString kTrim = QStringLiteral("trim:");
const QString kShrink = QStringLiteral("shrink:");
const QString kPress = QStringLiteral("press:");
// In the order of DiskPress::Kind.
const QStringList kKinds{ QStringLiteral("worlds"), QStringLiteral("instances"), QStringLiteral("mods"), QStringLiteral("game") };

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
    QStringList instanceDirs;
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
    p.instanceDirs = APPLICATION->instances()->instanceDirs();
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

// The zips of FTB Backups 3 lie in the game folder; they are backups all the same, and counted there.
qint64 ftbBytes(const QString& instanceRoot, const std::atomic_bool* cancel)
{
    PortalSettings::ScanOptions options;
    options.cancel = cancel;
    qint64 bytes = 0;
    for (const QString& folder : PortalSettings::ftbBackupFolders(instanceRoot))
        bytes += PortalSettings::sizeOf(folder, options);
    return bytes;
}

// What is under backups/ without the mods in it that the store keeps: those are counted with the shared files.
qint64 asideBytes(const QString& instanceRoot, const std::atomic_bool* cancel)
{
    PortalSettings::ScanOptions options;
    options.cancel = cancel;
    qint64 bytes = 0;
    for (const QString& file : PortalSettings::filesOf(FS::PathCombine(instanceRoot, QStringLiteral("backups")), options)) {
        if (ContentCache::isContentName(file)) {
            if (const auto id = PortalSettings::identityOf(file); id && id->links > 1)
                continue;
        }
        bytes += PortalSettings::countedSize(QFileInfo(file));
    }
    return bytes;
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
        total += PortalSettings::countedSize(QFileInfo(file));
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

QUrl iconUrl(const QString& key)
{
    QUrl icon;
    icon.setScheme(QStringLiteral("image"));
    icon.setHost(QStringLiteral("icon"));
    icon.setPath(QLatin1Char('/') + key);
    return icon;
}

}  // namespace

Storage* Storage::s_active = nullptr;

Storage::Storage(App* app, Library* library, QObject* parent) : QObject(parent), m_app(app), m_library(library)
{
    s_active = this;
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
        m_binned += entry.bytes;
        scheduleRebuild();
        emit movedToRecycleBin(entry.id, entry.name, entry.bytes);
    });
    // The bin would not take it: the window asks about deleting for good, and nothing is said from here.
    connect(m_library, &Library::removeBlocked, this, [this](const QString& id) {
        QVariantMap binning = property(kBinning).toMap();
        binning.remove(id);
        setProperty(kBinning, binning);
    });
    // The player is asked first. Whatever they answer, the library says the rest itself.
    const auto letGo = [this](const QStringList& ids) {
        QVariantMap binning = property(kBinning).toMap();
        for (const QString& id : ids)
            binning.remove(id);
        setProperty(kBinning, binning);
    };
    connect(m_library, &Library::muchInside, this, [letGo](const QStringList& ids) { letGo(ids); });
    connect(m_library, &Library::worldsAtStake, this, [letGo](const QString& id) { letGo({ id }); });
    reloadArchives();
    rebuildRows();
    m_canBeSmaller = DiskPress::possible(APPLICATION->dataRoot());
    // The notes are there once anything was packed.
    PortalSettings::measureOnDisk(m_canBeSmaller && QFileInfo::exists(Care::Housekeeper::everything(nullptr).notes));
    // The game goes first. The file it is at is finished, which takes a moment.
    connect(APPLICATION, &Application::updateAllowedChanged, this, [this](bool idle) {
        if (!idle)
            stopPressing();
    });
    // Not at once: a start has better things to do than to look for mods that were missing yesterday as well.
    m_missingTimer.setSingleShot(true);
    m_missingTimer.setInterval(30 * 1000);
    connect(&m_missingTimer, &QTimer::timeout, this, &Storage::lookForMissing);
    connect(m_library, &Library::loadedChanged, &m_missingTimer, qOverload<>(&QTimer::start));
    if (m_library->loaded())
        m_missingTimer.start();
    connect(Net::Online::get(), &Net::Online::cameBack, this, [this] {
        for (const QString& id : m_missing.keys())
            searchMissing(id, true);
        waysChanged();
    });
    // Nothing is put into the folder of an instance that is going.
    connect(m_library, &Library::leaving, this, &Storage::stopFetch);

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
    connect(m_keeper, &StoreKeeper::deleteMeasured, this, [this](const QString& id, double frees) {
        for (const auto& waiting : m_waitingForCost.take(id))
            waiting(static_cast<qint64>(frees));
    });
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
    connect(m_housekeeper, &Care::Housekeeper::cleaned, this, [this] {
        measureCaches();
        // It may have shrunk backups.
        if (keepsSmall())
            PortalSettings::measureOnDisk(m_canBeSmaller);
        if (m_everScanned && (shrinksByItself() || keepsSmall()))
            rescan();
    });
    m_housekeeper->start(given ? delay : 4 * 60 * 1000);
}

Storage::~Storage()
{
    if (s_active == this)
        s_active = nullptr;
    dropPlan();
    // The workers only hold plain values, a shared stop flag and a guarded pointer, so they are told to
    // stop and not waited for: waiting here held the window on screen for seconds after it was closed.
    // An archive being written is a job the window asks about before it closes (Activity).
    m_cancel->store(true);
    stopPressing();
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
    for (const auto& info : m_archives) {
        if (!info.away)
            total += static_cast<double>(info.bytes);
    }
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
    rebuildBackups();
    emit measured();
    waysChanged();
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
                shared += PortalSettings::countedSize(it.fileInfo());
                if (const auto id = PortalSettings::identityOf(it.filePath()); id && id->links > 1)
                    pooled.insert(id->key);
            }
        }
        PortalSettings::ScanOptions plain;
        plain.cancel = cancel.get();
        shared += PortalSettings::sizeOf(in.libraries, plain);
        shared += PortalSettings::sizeOf(in.assets, plain);
        post({ QStringLiteral("pool"), QString(), shared, 0, {}, {}, {} });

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
            const qint64 bytes = PortalSettings::sizeOf(instance.second, options) - sizeOfFiles(oldGameLogs(instance.second, cancel.get())) -
                                 ftbBytes(instance.second, cancel.get());
            post({ QStringLiteral("instance"), instance.first, std::max<qint64>(0, bytes), 0, {}, {}, {} });
        }
        post({ QStringLiteral("done"), QString(), 0, 0, {}, {}, {} });
    });

    measureKept();
    measureSmaller();
    // Second worker: caches, Java, backups.
    (void)QtConcurrent::run([cancel, in, post] {
        PortalSettings::ScanOptions plain;
        plain.cancel = cancel.get();
        post({ QStringLiteral("downloads"), QString(), PortalSettings::sizeOf(in.cache, downloadOptions(cancel.get())), 0, {}, {}, {} });
        post({ QStringLiteral("metadata"), QString(), PortalSettings::sizeOf(in.meta, plain), 0, {}, {}, {} });
        post({ QStringLiteral("logs"), QString(), sizeOfFiles(oldLogFiles(in, cancel.get())), 0, {}, {}, {} });
        post({ QStringLiteral("java"), QString(), PortalSettings::sizeOf(in.java, plain), 0, {}, {}, {} });
        qint64 backups = 0;
        int count = 0;
        for (const auto& instance : in.instances) {
            if (cancel->load())
                break;
            backups += asideBytes(instance.second, cancel.get()) + ftbBytes(instance.second, cancel.get());
            const auto files = PortalSettings::worldBackupsOf(instance.second, QDateTime::currentMSecsSinceEpoch());
            count += static_cast<int>(files.size());
            post({ QStringLiteral("worldBackups"), instance.first, 0, 0, files, {}, WorldShrink::tallyOf(instance.second, files) });
        }
        if (!cancel->load()) {
            QVariantList half;
            for (const auto& one : PortalSettings::halfInstances(in.instanceDirs, QDateTime::currentMSecsSinceEpoch())) {
                half.append(QVariantMap{ { "path", one.path },
                                         { "name", QFileInfo(one.path).fileName() },
                                         { "bytes", static_cast<double>(PortalSettings::sizeOf(one.path, plain)) },
                                         { "worlds", one.worlds } });
            }
            post({ QStringLiteral("half"), QString(), 0, 0, {}, half, {} });
        }
        post({ QStringLiteral("backups"), QString(), backups, count, {}, {}, {} });
        post({ QStringLiteral("done"), QString(), 0, 0, {}, {}, {} });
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
    if (found.what == QLatin1String("worldBackups")) {
        m_worldBackups.insert(found.id, found.files);
        m_shrunk.insert(found.id, found.shrunk);
        scheduleRebuild();
        return;
    }
    if (found.what == QLatin1String("half")) {
        m_half = found.rows;
        emit halfInstancesChanged();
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
    waysChanged();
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
    else if (m_wantsRoom)
        measureNextStale();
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
                self->waysChanged();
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
        say(QStringLiteral("info"), tr("No connection"), tr("Games may need these files to start, and they can't be downloaded again right now."));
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
        say(QStringLiteral("info"), tr("There are no files there any more"), tr("The files Portal kept there have been moved or deleted."));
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
                                 { "elsewhere", static_cast<int>(info.elsewhere.size()) },
                                 { "away", info.away },
                                 { "drive", OnWindows ? info.zipPath.section(QLatin1Char('/'), 0, 0) : QFileInfo(info.zipPath).absolutePath() },
                                 { "path", QDir::toNativeSeparators(info.zipPath) } });
    }
    return list;
}

bool Storage::isArchive(const QString& id) const
{
    return std::any_of(m_archives.begin(), m_archives.end(), [&id](const auto& info) { return info.archiveId == id; }) ||
           std::any_of(m_recycled.begin(), m_recycled.end(), [&id](const Recycled& entry) { return entry.archive && entry.id == id; });
}

// ---- World backups and half instances

bool Storage::shrinksByItself() const
{
    return APPLICATION->settings()->get("ShrinkOldBackups").toBool();
}

void Storage::setShrinksByItself(bool on)
{
    if (on == shrinksByItself())
        return;
    APPLICATION->settings()->set("ShrinkOldBackups", on);
    // Housekeeping does it, so that is on as well then. Off, it stops at the zip it is at.
    if (m_housekeeper && (on || m_housekeeper->about().value("running").toBool())) {
        const bool tidies = on || APPLICATION->settings()->get("AutoHousekeeping").toBool();
        m_housekeeper->setOn(false);
        m_housekeeper->setOn(tidies);
    }
    emit shrinkingChanged();
}

void Storage::rebuildShrinking()
{
    QVariantList rows;
    for (const InstanceItem* item : m_library->instances()) {
        const WorldShrink::Tally tally = m_shrunk.value(item->instanceId());
        if (tally.count == 0 && tally.more == 0)
            continue;
        rows.append(QVariantMap{ { "instanceId", item->instanceId() },
                                 { "name", item->name() },
                                 { "icon", item->icon() },
                                 { "count", tally.count },
                                 { "were", static_cast<double>(tally.were) },
                                 { "bytes", static_cast<double>(tally.bytes) },
                                 { "more", tally.more },
                                 { "moreBytes", static_cast<double>(tally.moreBytes) } });
    }
    std::stable_sort(rows.begin(), rows.end(), [](const QVariant& a, const QVariant& b) {
        const auto size = [](const QVariant& row) { return row.toMap().value("moreBytes").toDouble() + row.toMap().value("were").toDouble(); };
        return size(a) > size(b);
    });
    if (rows == m_shrinkRows)
        return;
    m_shrinkRows = rows;
    emit shrinkingChanged();
}

void Storage::shrinkBackups(const QString& instanceId)
{
    workOnBackups(instanceId, true);
}

void Storage::unshrinkBackups(const QString& instanceId)
{
    workOnBackups(instanceId, false);
}

void Storage::stopShrinking(const QString& instanceId)
{
    if (const auto stop = m_stopShrinking.value(instanceId))
        stop->store(true);
}

void Storage::workOnBackups(const QString& instanceId, bool shrink)
{
    InstanceItem* item = m_library->itemFor(instanceId);
    const QString key = kShrink + instanceId;
    if (!item || !item->instance() || m_working.contains(key) || m_working.contains(kTrim + instanceId))
        return;
    if (item->running() || item->launching()) {
        m_app->toast(QStringLiteral("info"), tr("Close the game first"), tr("It may be making a backup right now."));
        return;
    }
    const QString root = item->instance()->instanceRoot();
    if (FolderSwap::beingRead(root) || !FolderSwap::claim(root, tr("Its backups are being worked on. Stop that in Settings, Experimental to play it now."))) {
        m_app->toast(QStringLiteral("info"), tr("%1 is busy").arg(item->name()), tr("Try again when that is done."));
        return;
    }
    const auto stop = std::make_shared<std::atomic_bool>(false);
    m_stopShrinking.insert(instanceId, stop);
    setWorking(key, 0);
    const QPointer<Storage> self(this);
    (void)QtConcurrent::run([self, instanceId, key, root, stop, shrink, name = item->name()] {
        WorldShrink::Watch watch;
        watch.stop = [stop] { return stop->load() || Leaving::begun(); };
        watch.awaited = true;
        const auto shown = std::make_shared<std::atomic_int>(0);
        watch.told = [self, key, shown](double done) {
            // Several threads tell it, and a percent is as fine as anybody sees.
            const int percent = static_cast<int>(done * 100);
            int before = shown->load();
            while (percent > before && !shown->compare_exchange_weak(before, percent)) {
            }
            if (percent <= before)
                return;
            QMetaObject::invokeMethod(
                qApp,
                [self, key, percent] {
                    if (self && self->m_working.contains(key))
                        self->setWorking(key, percent / 100.0);
                },
                Qt::QueuedConnection);
        };
        const WorldShrink::Run run = shrink ? WorldShrink::shrinkAll(root, watch) : WorldShrink::putAllBack(root, watch);
        const auto files = PortalSettings::worldBackupsOf(root, QDateTime::currentMSecsSinceEpoch());
        const auto tally = WorldShrink::tallyOf(root, files);
        QMetaObject::invokeMethod(
            qApp,
            [self, instanceId, key, root, name, run, files, tally, shrink] {
                FolderSwap::release(root);
                if (!self)
                    return;
                self->m_stopShrinking.remove(instanceId);
                self->finishWork(key);
                self->m_worldBackups.insert(instanceId, files);
                self->m_shrunk.insert(instanceId, tally);
                self->rebuildBackups();
                self->rescan();
                using WorldShrink::End;
                if (run.end == End::NoRoom)
                    self->m_app->toast(QStringLiteral("warning"), tr("Not enough room on the drive"),
                                       shrink ? tr("Shrinking a backup needs as much free space as it takes now. The rest stayed as they were.")
                                              : tr("As zips they take more room than there is. The rest stay shrunk."));
                else if (run.end != End::Done && run.end != End::Stopped)
                    self->m_app->toast(QStringLiteral("warning"), shrink ? tr("Not every backup was shrunk") : tr("Not every backup could be turned back"),
                                       shrink ? tr("Something had one of them open. Nothing was lost, so you can try again.")
                                              : tr("One of them is damaged or in use. It was left where it is."));
                else if (run.count > 0 && shrink)
                    self->m_app->toast(QStringLiteral("success"), tr("%1 freed").arg(QLocale().formattedDataSize(run.saved)), tr("The backups of %1 were shrunk and checked.").arg(name));
                else if (run.count > 0)
                    self->m_app->toast(QStringLiteral("success"), tr("Backups are zips again"), tr("Every backup of %1 is back exactly as it was.").arg(name));
                else if (run.kept > 0)
                    self->m_app->toast(QStringLiteral("info"), tr("No space to save"), tr("The backups of %1 don't get smaller, so they stay zips.").arg(name));
            },
            Qt::QueuedConnection);
    });
}

// ---- Everything smaller

bool Storage::keepsSmall() const
{
    return APPLICATION->settings()->get("KeepFilesSmall").toBool();
}

void Storage::setKeepsSmall(bool on)
{
    if (on == keepsSmall())
        return;
    APPLICATION->settings()->set("KeepFilesSmall", on);
    // Like the backups: housekeeping does it.
    if (m_housekeeper && (on || m_housekeeper->about().value("running").toBool())) {
        const bool tidies = on || APPLICATION->settings()->get("AutoHousekeeping").toBool();
        m_housekeeper->setOn(false);
        m_housekeeper->setOn(tidies);
    }
    emit smallerChanged();
}

void Storage::measureSmaller()
{
    if (!m_canBeSmaller)
        return;
    const QPointer<Storage> self(this);
    (void)QtConcurrent::run([self, cancel = m_cancel, places = Care::Housekeeper::everything(APPLICATION->instances())] {
        QVariantList rows;
        for (int kind = 0; kind < DiskPress::KINDS; kind++) {
            const auto tally = DiskPress::tallyOf(places, static_cast<DiskPress::Kind>(kind), *cancel);
            if (cancel->load())
                return;
            if (tally.files > 0)
                rows.append(QVariantMap{ { "key", kKinds.at(kind) },
                                         { "were", static_cast<double>(tally.were) },
                                         { "bytes", static_cast<double>(tally.are) },
                                         { "pressed", tally.pressed } });
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, rows] {
                if (!self || self->m_smaller == rows)
                    return;
                self->m_smaller = rows;
                emit self->smallerChanged();
            },
            Qt::QueuedConnection);
    });
}

void Storage::makeSmaller(const QString& key)
{
    pressSome(key.isEmpty() ? kKinds : QStringList{ key }, true);
}

void Storage::makePlain(const QString& key)
{
    pressSome({ key }, false);
}

void Storage::stopPressing()
{
    if (m_stopPressing)
        m_stopPressing->store(true);
}

void Storage::pressSome(const QStringList& keys, bool press)
{
    if (m_stopPressing || !m_canBeSmaller)
        return;
    if (!m_housekeeper || !m_housekeeper->free()) {
        m_app->toast(QStringLiteral("info"), tr("Portal is busy"), tr("Close your games and let downloads finish, then try again."));
        return;
    }
    const auto stop = std::make_shared<std::atomic_bool>(false);
    m_stopPressing = stop;
    PortalSettings::measureOnDisk(true);
    for (const QString& key : keys)
        setWorking(kPress + key, 0);
    emit smallerChanged();
    const QPointer<Storage> self(this);
    (void)QtConcurrent::run([self, stop, keys, press, places = Care::Housekeeper::everything(APPLICATION->instances())] {
        DiskPress::Run all;
        for (const QString& key : keys) {
            const auto shown = std::make_shared<std::atomic_int>(0);
            const auto told = [self, stop, key, shown](double done) {
                if (Leaving::begun())
                    stop->store(true);
                const int percent = static_cast<int>(done * 100);
                int before = shown->load();
                while (percent > before && !shown->compare_exchange_weak(before, percent)) {
                }
                if (percent <= before)
                    return;
                QMetaObject::invokeMethod(
                    qApp,
                    [self, key, percent] {
                        if (self && self->m_working.contains(kPress + key))
                            self->setWorking(kPress + key, percent / 100.0);
                    },
                    Qt::QueuedConnection);
            };
            const auto kind = static_cast<DiskPress::Kind>(kKinds.indexOf(key));
            const DiskPress::Watch watch{ *stop, told, true };
            if (!stop->load() && !all.noRoom) {
                const auto run = press ? DiskPress::press(places, kind, watch) : DiskPress::unpress(places, kind, watch);
                all.count += run.count;
                all.saved += run.saved;
                all.busy += run.busy;
                all.noRoom = run.noRoom;
            }
            QMetaObject::invokeMethod(
                qApp,
                [self, key] {
                    if (self)
                        self->finishWork(kPress + key);
                },
                Qt::QueuedConnection);
        }
        all.stopped = stop->load();
        QMetaObject::invokeMethod(
            qApp,
            [self, all, press] {
                if (!self)
                    return;
                self->m_stopPressing.reset();
                emit self->smallerChanged();
                self->rescan();
                const QString freed = tr("%1 freed").arg(QLocale().formattedDataSize(all.saved));
                if (all.noRoom)
                    self->m_app->toast(QStringLiteral("warning"), tr("Not enough room on the drive"),
                                       press ? tr("Portal needs a little free space to work in. What is done stays done.") : tr("Unpacked, these files take more room than there is. The rest stay packed."));
                else if (press && all.saved > 0)
                    self->m_app->toast(QStringLiteral("success"), freed,
                                       all.busy > 0 ? tr("Some files were in use and stayed as they were.") : all.stopped ? tr("Stopped there. You can go on any time.") : tr("Everything still works exactly as before."));
                else if (!press && all.count > 0)
                    self->m_app->toast(QStringLiteral("success"), tr("Back to normal"), all.busy > 0 ? tr("Some files were in use and are still packed.") : tr("These files take their full size again."));
                else if (all.busy > 0)
                    self->m_app->toast(QStringLiteral("info"), tr("These files are in use"), tr("Nothing was changed. Try again when no game is open."));
                else if (!all.stopped)
                    self->m_app->toast(QStringLiteral("info"), press ? tr("No more space to save") : tr("Nothing to unpack"), QString());
            },
            Qt::QueuedConnection);
    });
}

void Storage::rebuildBackups()
{
    rebuildShrinking();
    QVariantList rows;
    double all = 0;
    double free = 0;
    for (const InstanceItem* item : m_library->instances()) {
        const auto files = m_worldBackups.value(item->instanceId());
        if (files.isEmpty())
            continue;
        qint64 bytes = 0;
        int broken = 0;
        for (const auto& file : files)
            bytes += file.bytes;
        const auto goes = PortalSettings::trimmable(files, m_keepBackups);
        qint64 freeBytes = 0;
        for (const auto& file : goes) {
            freeBytes += file.bytes;
            broken += file.whole ? 0 : 1;
        }
        all += static_cast<double>(bytes);
        free += static_cast<double>(freeBytes);
        rows.append(QVariantMap{ { "instanceId", item->instanceId() },
                                 { "name", item->name() },
                                 { "icon", item->icon() },
                                 { "bytes", static_cast<double>(bytes) },
                                 { "count", static_cast<int>(files.size()) },
                                 { "freeCount", static_cast<int>(goes.size()) },
                                 { "freeBytes", static_cast<double>(freeBytes) },
                                 { "broken", broken } });
    }
    std::stable_sort(rows.begin(), rows.end(), [](const QVariant& a, const QVariant& b) {
        return a.toMap().value("bytes").toDouble() > b.toMap().value("bytes").toDouble();
    });
    if (rows == m_backupRows)
        return;
    m_backupRows = rows;
    m_backupRowsBytes = all;
    m_trimBytes = free;
    emit worldBackupsChanged();
}

void Storage::setKeepBackups(int keep)
{
    keep = std::clamp(keep, 1, 100);
    if (keep == m_keepBackups)
        return;
    m_keepBackups = keep;
    rebuildBackups();
    // The rows can be the same with another number.
    emit worldBackupsChanged();
}

double Storage::halfInstancesBytes() const
{
    double total = 0;
    for (const QVariant& row : m_half)
        total += row.toMap().value("bytes").toDouble();
    return total;
}

int Storage::keepBinned(Binned binned)
{
    if (binned.moved.isEmpty())
        return 0;
    binned.token = ++m_lastToken;
    m_binnedLots.append(binned);
    return binned.token;
}

void Storage::trimBackups(const QString& instanceId)
{
    InstanceItem* item = m_library->itemFor(instanceId);
    if (!item || !item->instance() || m_working.contains(kTrim + instanceId))
        return;
    if (item->running() || item->launching()) {
        m_app->toast(QStringLiteral("info"), tr("Close the game first"), tr("It may be making a backup right now."));
        return;
    }
    const QString root = item->instance()->instanceRoot();
    // A world may be coming back from one of these, or the instance may be on its way into an archive.
    if (FolderSwap::beingRead(root) || !FolderSwap::claim(root, tr("Its old backups are being moved. That takes a moment."))) {
        m_app->toast(QStringLiteral("info"), tr("%1 is busy").arg(item->name()), tr("Try again when that is done."));
        return;
    }
    setWorking(kTrim + instanceId, 0);
    Binned start;
    start.instanceId = instanceId;
    start.name = item->name();
    start.root = root;
    const QPointer<Storage> self(this);
    (void)QtConcurrent::run([self, start, keep = m_keepBackups] {
        Binned done = start;
        // Looked at again: what the page shows may be from a while ago.
        const auto files = PortalSettings::trimmable(PortalSettings::worldBackupsOf(start.root, QDateTime::currentMSecsSinceEpoch()), keep);
        QHash<QString, QStringList> ftb;
        for (const auto& file : files) {
            if (Leaving::begun())
                break;
            QString where;
            if (!Bin::toBin(file.path, &where)) {
                done.refused = true;
                break;
            }
            done.count++;
            done.bytes += file.bytes;
            if (!where.isEmpty())
                done.moved.append({ file.path, where });
            if (file.maker == PortalSettings::BackupFile::Maker::Ftb)
                ftb[QFileInfo(file.path).absolutePath()].append(QFileInfo(file.path).fileName());
        }
        for (auto it = ftb.constBegin(); it != ftb.constEnd(); ++it)
            done.ftbLines.insert(it.key(), PortalSettings::leaveFtbList(it.key(), it.value()));
        const auto left = PortalSettings::worldBackupsOf(start.root, QDateTime::currentMSecsSinceEpoch());
        QMetaObject::invokeMethod(
            qApp,
            [self, done, left] {
                FolderSwap::release(done.root);
                if (!self)
                    return;
                self->finishWork(kTrim + done.instanceId);
                self->m_worldBackups.insert(done.instanceId, left);
                self->m_backups = std::max<qint64>(0, self->m_backups - done.bytes);
                self->m_backupCount = std::max(0, self->m_backupCount - done.count);
                self->rebuildBackups();
                emit self->measured();
                if (done.count > 0)
                    emit self->backupsTrimmed(done.name, done.count, static_cast<double>(done.bytes), self->keepBinned(done));
                if (done.refused)
                    self->m_app->toast(QStringLiteral("warning"), tr("Not every backup was moved"),
                                       (OnWindows ? tr("The recycle bin did not take one of them, so it and the rest stayed where they were.")
                                                  : tr("The trash did not take one of them, so it and the rest stayed where they were.")));
            },
            Qt::QueuedConnection);
    });
}

void Storage::binHalfInstance(const QString& path)
{
    const auto at = std::find_if(m_half.begin(), m_half.end(), [&path](const QVariant& row) { return row.toMap().value("path").toString() == path; });
    if (at == m_half.end() || m_working.contains(path))
        return;
    setWorking(path, 0);
    Binned start;
    start.name = at->toMap().value("name").toString();
    start.root = path;
    start.bytes = static_cast<qint64>(at->toMap().value("bytes").toDouble());
    const QPointer<Storage> self(this);
    (void)QtConcurrent::run([self, start] {
        Binned done = start;
        QString where;
        // It may have become an instance since it was looked at.
        const bool still = PortalSettings::isHalfInstance(start.root, QDateTime::currentMSecsSinceEpoch());
        done.refused = still && !Bin::toBin(start.root, &where);
        if (still && !done.refused && !where.isEmpty())
            done.moved.append({ start.root, where });
        QMetaObject::invokeMethod(
            qApp,
            [self, done, still] {
                if (!self)
                    return;
                self->finishWork(done.root);
                if (done.refused) {
                    self->m_app->toast(QStringLiteral("warning"), tr("%1 was not moved").arg(done.name),
                                       (OnWindows ? tr("It could not be moved to the recycle bin.") : tr("It could not be moved to the trash.")));
                    return;
                }
                self->m_half.removeIf([&done](const QVariant& row) { return row.toMap().value("path").toString() == done.root; });
                emit self->halfInstancesChanged();
                if (still)
                    emit self->halfInstanceBinned(done.name, static_cast<double>(done.bytes), self->keepBinned(done));
            },
            Qt::QueuedConnection);
    });
}

void Storage::undoBinned(int token)
{
    const auto at = std::find_if(m_binnedLots.begin(), m_binnedLots.end(), [token](const Binned& one) { return one.token == token; });
    if (at == m_binnedLots.end())
        return;
    const Binned binned = *at;
    m_binnedLots.erase(at);
    const QPointer<Storage> self(this);
    (void)QtConcurrent::run([self, binned] {
        bool back = true;
        QSet<QString> returned;
        for (const auto& [was, is] : binned.moved) {
            if (!QFileInfo::exists(was) && FS::move(is, was))
                returned.insert(QFileInfo(was).fileName());
            else
                back = false;
        }
        for (auto it = binned.ftbLines.constBegin(); it != binned.ftbLines.constEnd(); ++it) {
            QJsonArray lines;
            for (const QJsonValue& line : it.value()) {
                if (returned.contains(line.toObject().value(QLatin1String("file")).toString()))
                    lines.append(line);
            }
            back = PortalSettings::returnToFtbList(it.key(), lines) && back;
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, binned, back] {
                if (!self)
                    return;
                if (back)
                    self->m_app->toast(QStringLiteral("success"), tr("%1 is back as it was").arg(binned.name), {});
                else
                    self->m_app->toast(QStringLiteral("warning"), tr("Not everything of %1 came back").arg(binned.name), (OnWindows ? tr("Look for it in the recycle bin.") : tr("Look for it in the trash.")));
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
        // The description alone must not go: without it nobody finds the file again when the drive is back.
        if (m_working.contains(id) || at->away)
            return;
        Recycled entry;
        entry.id = id;
        entry.name = at->name;
        entry.bytes = static_cast<double>(at->bytes);
        entry.archive = true;
        entry.info = *at;
        const QStringList original = PortalSettings::filesOfArchive(*at);
        for (const QString& path : original) {
            // A zip can be there without its description.
            if (path != at->zipPath && !QFileInfo::exists(path)) {
                entry.trashed.append(QString());
                continue;
            }
            QString where;
            if (!Bin::toBin(path, &where)) {
                // Put back what already went, so an archive is never left without its description.
                for (int i = 0; i < entry.trashed.size(); i++) {
                    if (!entry.trashed.at(i).isEmpty())
                        FS::move(entry.trashed.at(i), original.at(i));
                }
                m_app->toast(QStringLiteral("warning"), tr("%1 was not moved").arg(at->name), (OnWindows ? tr("It could not be moved to the recycle bin.") : tr("It could not be moved to the trash.")));
                return;
            }
            entry.trashed.append(where);
        }
        m_recycled.append(entry);
        m_binned += entry.bytes;
        reloadArchives([this, id, entry] { emit movedToRecycleBin(id, entry.name, entry.bytes); });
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
            back = (entry.trashed.at(i).isEmpty() || FS::move(entry.trashed.at(i), original.at(i))) && back;
        reloadArchives();
        if (!back) {
            m_app->toast(QStringLiteral("warning"), tr("%1 could not be restored").arg(entry.name), (OnWindows ? tr("Look for it in the recycle bin.") : tr("Look for it in the trash.")));
            return;
        }
    } else {
        // The window's own Undo may have brought it back already. When it did not come back, the library has said so.
        const bool back = m_library->undoRemove(entry.removal);
        scheduleRebuild();
        if (!back && !QDir(entry.root).exists())
            return;
    }
    m_binned = std::max(0.0, m_binned - entry.bytes);
    waysChanged();
    emit movedBack(entry.id, entry.name, entry.bytes);
}

}  // namespace Portal
