// SPDX-License-Identifier: GPL-3.0-only
#include "HomeFeed.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QPointer>
#include <QStorageInfo>
#include <QTimeZone>
#include <QUrl>
#include <QtConcurrentRun>

#include <algorithm>
#include <cstdlib>

#include "Application.h"
#include "BaseInstance.h"
#include "DiscoverImageProvider.h"
#include "InstanceItem.h"
#include "InstanceList.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "ShellStore.h"
#include "home/HomeRecorder.h"
#include "home/HomeSessions.h"
#include "home/HomeShade.h"
#include "minecraft/AssetsUtils.h"
#include "minecraft/Component.h"
#include "minecraft/LaunchProfile.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/MojangDownloadInfo.h"
#include "minecraft/PackProfile.h"
#include "minecraft/launch/MinecraftTarget.h"
#include "minecraft/update/AssetUpdateTask.h"
#include "minecraft/update/GameFiles.h"
#include "minecraft/update/LibrariesTask.h"
#include "net/Online.h"
#include "ui/pages/instance/ServerPingTask.h"

namespace Portal {

namespace {

// Under this much room left on the drive the instances are on, Home says so.
constexpr qint64 lowDisk = 10'000'000'000;
// Instances read per round on the worker thread; the most recently played go first.
constexpr int scanChunk = 24;
// Without a full look this often, Home reads every instance again when it opens.
constexpr qint64 rescanEvery = 60'000;
constexpr qint64 pingEvery = 20'000;
// The files of the game are looked at once Home has been up for a moment, and not again for a while.
constexpr int filesAfter = 2'500;
constexpr qint64 filesEvery = 10 * 60'000;
// Less than this is there before anybody has read about it.
constexpr qint64 downloadFelt = 5'000'000;
const QString keptFirstKey = QStringLiteral("homeKeptFirst");
const QString shotsSeenKey = QStringLiteral("homeShotsSeen");
// A server that has not answered by then is shown as offline (a late answer still wins).
constexpr int pingGiveUp = 5'000;
// Latency differences below this are not worth redrawing a row for.
constexpr int pingJitter = 10;

qint64 nowMs()
{
    return QDateTime::currentMSecsSinceEpoch();
}

}  // namespace

Feed::Feed(Library* library, App* app, QObject* parent) : QObject(parent), m_library(library), m_app(app)
{
    // Ping answers arrive one by one; a short wait lets them land in one redraw.
    m_publishTimer.setSingleShot(true);
    m_publishTimer.setInterval(120);
    connect(&m_publishTimer, &QTimer::timeout, this, &Feed::publish);

    // "No answer" was about this PC's connection, not about the servers.
    connect(Net::Online::get(), &Net::Online::cameBack, this, [this] {
        for (Ping& ping : m_pings)
            ping.asked = 0;
        ensurePings(true);
    });

    m_scanTimer.setSingleShot(true);
    m_scanTimer.setInterval(0);
    connect(&m_scanTimer, &QTimer::timeout, this, &Feed::startScan);

    m_filesTimer.setSingleShot(true);
    m_filesTimer.setInterval(filesAfter);
    connect(&m_filesTimer, &QTimer::timeout, this, &Feed::lookAtFiles);

    for (const QJsonValue& id : m_library->store()->value(keptFirstKey).toArray())
        m_keptFirst.append(id.toString());
    m_shotsSeen = m_library->store()->value(shotsSeenKey).toDouble();

    m_midnight.setSingleShot(true);
    connect(&m_midnight, &QTimer::timeout, this, [this] {
        rebuildWeek();
        armMidnight();
    });

    m_recorder = Home::SessionRecorder::ensure();
    connect(m_recorder, &Home::SessionRecorder::recorded, this, &Feed::rebuildWeek);
    connect(m_recorder, &Home::SessionRecorder::recorded, this, &Feed::visitsChanged);

    connect(m_library, &Library::changed, this, &Feed::libraryChanged);
    connect(m_library, &Library::loadedChanged, this, &Feed::libraryChanged);
    connect(m_library, &Library::runningChanged, this, &Feed::runningChanged);

    m_lastFullScan = nowMs();
    libraryChanged();
    runningChanged();
    rebuildWeek();
    armMidnight();
#ifdef LAUNCHER_UI_DRIVER
    QTimer::singleShot(0, this, &Feed::applyTestStates);
#endif
}

Feed::~Feed() = default;

#ifdef LAUNCHER_UI_DRIVER
// Scripted runs only: the states a hidden run cannot reach by itself, because they
// need the game to crash, a pack to publish an update, the drive to fill up or a
// session to be played. PORTAL_HOME_TEST is a list separated by semicolons:
//   crash=<instance id>             the instance's own crash flag
//   update=<instance id>:<version>  the instance's own update flag
//   disk=<bytes free>               what the drive holding the instances reports
//   pending=<instance id>:<bytes>   what Play has to download first
//   session=<instance id>           nine seconds in, the game coming up and going down
//                                   again 1.5 seconds later, through the instance's own
//                                   start and stop
// The game itself is never started.
void Feed::applyTestStates()
{
    if (!m_library->loaded()) {
        connect(m_library, &Library::loadedChanged, this, &Feed::applyTestStates, Qt::SingleShotConnection);
        return;
    }
    const QStringList states = qEnvironmentVariable("PORTAL_HOME_TEST").split(QLatin1Char(';'), Qt::SkipEmptyParts);
    for (const QString& state : states) {
        const QString kind = state.section(QLatin1Char('='), 0, 0);
        const QString value = state.section(QLatin1Char('='), 1);
        if (kind == QLatin1String("disk")) {
            m_diskOverride = value.toLongLong();
            continue;
        }
        const QString id = value.section(QLatin1Char(':'), 0, 0);
        if (kind == QLatin1String("pending")) {
            m_filesBusy = true;  // what is really there would say otherwise
            m_pending = { { id, QVariantMap{ { "kind", QStringLiteral("files") }, { "bytes", value.section(QLatin1Char(':'), 1).toDouble() } } } };
            emit pendingChanged();
            continue;
        }
        const InstanceItem* item = m_library->itemFor(id);
        if (!item || !item->instance())
            continue;
        BaseInstance* instance = item->instance();
        if (kind == QLatin1String("crash")) {
            instance->setCrashed(true);
        } else if (kind == QLatin1String("update")) {
            instance->setUpdateAvailableVersion(value.section(QLatin1Char(':'), 1));
            instance->setUpdateAvailable(true);
        } else if (kind == QLatin1String("session")) {
            // Late enough that a script can look at the page before and after.
            QTimer::singleShot(9000, instance, [instance] {
                instance->setRunning(true);
                instance->setMinecraftRunning(true);
                QTimer::singleShot(1500, instance, [instance] {
                    instance->setMinecraftRunning(false);
                    instance->setRunning(false);
                });
            });
        }
    }
    m_diskWanted = true;
    m_scanTimer.start();
}
#endif

// ---- instances played lately

// The order only changes when the instances do or when a game ends, never while one
// starts, so the page does not shuffle under the person's eyes.
void Feed::rebuildRecent()
{
    // The time each was last played is read from its settings, so it is read once per
    // instance here and not once per comparison: with a big library that was most of
    // what a delete cost.
    struct Entry {
        double when;
        QString id;
    };
    QList<Entry> played;
    QList<Entry> fresh;
    for (const InstanceItem* item : m_library->instances()) {
        const double last = item->lastPlayed();
        if (last > 0)
            played.append({ last, item->instanceId() });
        else
            fresh.append({ item->created(), item->instanceId() });
    }
    const auto newest = [](const Entry& a, const Entry& b) { return a.when != b.when ? a.when > b.when : a.id < b.id; };
    std::sort(played.begin(), played.end(), newest);
    std::sort(fresh.begin(), fresh.end(), newest);

    m_recentIds.clear();
    for (const Entry& entry : played + fresh) {
        if (m_recentIds.size() >= recentLimit())
            break;
        m_recentIds.append(entry.id);
    }
    syncRecent();
}

// The list holds the library's own objects, so it is rebuilt from the ids each time
// the library changes: an instance that was removed or rebuilt must not be left in it.
void Feed::syncRecent()
{
    QStringList kept;
    QList<QObject*> items;
    for (const QString& id : std::as_const(m_recentIds)) {
        if (InstanceItem* item = m_library->itemFor(id)) {
            kept.append(id);
            items.append(item);
        }
    }
    m_recentIds = kept;
    if (items == m_recentItems)
        return;
    m_recentItems = items;
    m_recent.clear();
    for (QObject* item : std::as_const(items))
        m_recent.append(QVariant::fromValue(item));
    emit recentChanged();
}

void Feed::libraryChanged()
{
    // While the instances are still coming in after the window opened, Home waits: what it
    // leads with is the instance played last, and that is only known once they are all here.
    if (!m_library->loaded())
        return;

    QSet<QString> present;
    for (const InstanceItem* item : m_library->instances())
        present.insert(item->instanceId());

    bool membership = false;
    for (const QString& id : std::as_const(present)) {
        if (!m_known.contains(id)) {
            membership = true;
            queueScan(id);
        }
    }
    for (const QString& id : std::as_const(m_known)) {
        if (!present.contains(id)) {
            membership = true;
            m_scans.remove(id);
            m_queue.removeAll(id);
        }
    }
    m_known = present;

    if (membership) {
        rebuildRecent();
        rebuildJumps();
        publish();
    } else {
        syncRecent();
    }
    followLead();
    rebuildAttention();
}

// The instance Home leads with is told apart from itself: its game files can come in, or its version change, with no
// game played in between.
void Feed::followLead()
{
    InstanceItem* lead = m_library->itemFor(m_recentIds.value(0));
    if (lead != m_lead) {
        if (m_lead)
            disconnect(m_lead, nullptr, this, nullptr);
        m_lead = lead;
        m_leadState.clear();
        if (lead) {
            connect(lead, &InstanceItem::activityChanged, this, &Feed::followLead);
            connect(lead, &InstanceItem::detailsChanged, this, &Feed::followLead);
        }
    }
    if (!lead)
        return;
    const QStringList state{ lead->instanceId(), lead->mcVersion(), lead->loader(), lead->loaderVersion(),
                             lead->fetching() ? QStringLiteral("fetching") : QString() };
    if (state == m_leadState)
        return;
    m_leadState = state;
    m_filesOf.clear();
    if (lead->fetching())
        setPending({});
    else
        m_filesTimer.start();
}

// A game that has just ended left new worlds and a new play time behind.
void Feed::runningChanged()
{
    QSet<QString> now;
    for (const InstanceItem* item : m_library->instances()) {
        if (item->running() || item->launching())
            now.insert(item->instanceId());
    }
    bool ended = false;
    for (const QString& id : std::as_const(m_running)) {
        if (!now.contains(id) && m_known.contains(id)) {
            ended = true;
            queueScan(id);
        }
    }
    m_running = now;
    if (ended) {
        rebuildRecent();
        followLead();
        m_filesOf.clear();
        m_filesTimer.start();
    }
}

// ---- worlds and servers

void Feed::queueScan(const QString& id)
{
    if (!m_queue.contains(id))
        m_queue.append(id);
    if (!m_scanTimer.isActive())
        m_scanTimer.start();
}

void Feed::startScan()
{
    if (m_scanBusy || (m_queue.isEmpty() && !m_diskWanted))
        return;

    struct Request {
        QString id;
        QString root;
        Home::Scan cached;
        QStringList keep;
    };
    QList<Request> requests;

    // The most recently played go first: what Home leads with is read first.
    std::stable_sort(m_queue.begin(), m_queue.end(), [this](const QString& a, const QString& b) {
        const InstanceItem* x = m_library->itemFor(a);
        const InstanceItem* y = m_library->itemFor(b);
        return (x ? x->lastPlayed() : 0) > (y ? y->lastPlayed() : 0);
    });
    while (!m_queue.isEmpty() && requests.size() < scanChunk) {
        const QString id = m_queue.takeFirst();
        const InstanceItem* item = m_library->itemFor(id);
        if (item && item->instance())
            requests.append({ id, item->instance()->gameRoot(), m_scans.value(id), keptWorlds(id) });
    }

    const QString instanceDir = APPLICATION->instances()->primaryDir();
    const bool wantDisk = m_diskWanted;
    m_diskWanted = false;
    m_scanBusy = true;

    QPointer<Feed> self(this);
    (void)QtConcurrent::run([self, requests, instanceDir, wantDisk] {
        ScanResult result;
        for (const Request& request : requests)
            result.scans.insert(request.id, Home::scanInstance(request.root, &request.cached, request.keep));
        if (wantDisk && !instanceDir.isEmpty()) {
            const QStorageInfo storage(instanceDir);
            if (storage.isValid() && storage.isReady()) {
                result.disk.known = true;
                result.disk.free = storage.bytesAvailable();
                QString drive = QDir::toNativeSeparators(storage.rootPath());
                if (drive.size() > 1 && drive.endsWith(QDir::separator()))
                    drive.chop(1);
                result.disk.drive = drive;
            }
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, result] {
                if (self)
                    self->scanFinished(result);
            },
            Qt::QueuedConnection);
    });
}

void Feed::scanFinished(const ScanResult& result)
{
    m_scanBusy = false;
    for (auto it = result.scans.cbegin(); it != result.scans.cend(); ++it) {
        // An instance deleted while it was being read is not brought back.
        if (m_known.contains(it.key()))
            m_scans.insert(it.key(), it.value());
    }
    emit visitsChanged();
    if (result.disk.known)
        m_disk = result.disk;
#ifdef LAUNCHER_UI_DRIVER
    if (m_diskOverride >= 0 && m_disk.known)
        m_disk.free = m_diskOverride;
#endif

    rebuildJumps();
    publish();
    ensurePings(false);
    rebuildAttention();

    if (!m_queue.isEmpty() || m_diskWanted) {
        m_scanTimer.start();
    } else if (!m_scanned) {
        m_scanned = true;
        emit scannedChanged();
    }
}

void Feed::rebuildJumps()
{
    struct Entry {
        double when;
        QString id;
    };
    QList<Entry> all;
    all.reserve(m_library->instances().size());
    for (const InstanceItem* item : m_library->instances())
        all.append({ item->lastPlayed(), item->instanceId() });
    std::sort(all.begin(), all.end(), [](const Entry& a, const Entry& b) { return a.when != b.when ? a.when > b.when : a.id < b.id; });
    QStringList order;
    order.reserve(all.size());
    for (const Entry& entry : std::as_const(all))
        order.append(entry.id);
    m_jumps = Home::rankJumps(order, m_scans);
}

QVariantMap Feed::entryFor(const Home::Jump& jump) const
{
    const auto scan = m_scans.constFind(jump.instanceId);
    if (scan == m_scans.cend())
        return {};

    if (!jump.server) {
        const Home::WorldEntry& world = scan->worlds.at(jump.index);
        return { { "entryId", QStringLiteral("w:%1:%2").arg(jump.instanceId, world.folder) },
                 { "kind", QStringLiteral("world") },
                 { "instanceId", jump.instanceId },
                 { "name", world.name },
                 { "folder", world.folder },
                 { "icon", world.icon.isEmpty() ? QString() : QUrl::fromLocalFile(world.icon).toString() },
                 { "gameMode", world.gameMode },
                 { "keptFirst", m_keptFirst.contains(QStringLiteral("w:%1:%2").arg(jump.instanceId, world.folder)) },
                 { "lastPlayed", static_cast<double>(world.lastPlayed) } };
    }

    const Home::ServerEntry& server = scan->servers.at(jump.index);
    const Ping ping = m_pings.value(server.address.toLower());
    const bool online = ping.status == QLatin1String("online");
    return { { "entryId", QStringLiteral("s:%1:%2").arg(jump.instanceId, server.address) },
             { "kind", QStringLiteral("server") },
             { "instanceId", jump.instanceId },
             { "name", server.name },
             { "address", server.address },
             { "icon", server.favicon.isEmpty() ? QString() : QStringLiteral("data:image/png;base64,") + QString::fromLatin1(server.favicon.toBase64()) },
             { "keptFirst", m_keptFirst.contains(QStringLiteral("s:%1:%2").arg(jump.instanceId, server.address)) },
             { "status", ping.status },
             { "players", online ? ping.players : 0 },
             { "maxPlayers", online ? ping.max : 0 },
             { "ping", online ? ping.shown : 0 },
             { "lastPlayed", static_cast<double>(scan->serversChanged) } };
}

QVariantList Feed::quickPlayFor(const QString& instanceId) const
{
    QVariantList out;
    for (const Home::Jump& jump : m_jumps) {
        if (jump.instanceId == instanceId)
            out.append(entryFor(jump));
    }
    return out;
}

QVariantMap Feed::lastVisit(const QString& instanceId) const
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    const std::optional<Home::Visit> visit = Home::lastVisit(m_recorder->log().sessions(), instanceId);
    // Started again since, and what came of that is not known: the visit before is not the last one.
    if (!item || !visit || visit->seconds < 60 || item->lastPlayed() > static_cast<double>(visit->end))
        return {};
    const auto scan = m_scans.constFind(instanceId);
    const Home::WorldEntry* world = scan == m_scans.cend() ? nullptr : Home::worldBetween(scan->worlds, visit->start, visit->end);
    return { { "start", static_cast<double>(visit->start) },
             { "end", static_cast<double>(visit->end) },
             { "seconds", static_cast<double>(visit->seconds) },
             { "world", world ? world->name : QString() } };
}

// What the Quick play list shows, as places in m_jumps. A server saved in several
// instances is listed once, under the one played last.
QList<int> Feed::listedJumps() const
{
    QList<int> out;
    QSet<QString> servers;
    // The ones kept first, in their own order, and then the others by when they were played.
    QList<int> order;
    order.reserve(m_jumps.size());
    if (!m_keptFirst.isEmpty()) {
        QHash<QString, int> at;
        for (int i = 0; i < m_jumps.size(); i++)
            at.insert(entryFor(m_jumps[i]).value(QStringLiteral("entryId")).toString(), i);
        for (const QString& id : m_keptFirst) {
            if (const auto found = at.constFind(id); found != at.cend())
                order.append(found.value());
        }
    }
    for (int i = 0; i < m_jumps.size(); i++) {
        if (!order.contains(i))
            order.append(i);
    }
    for (const int i : std::as_const(order)) {
        if (out.size() >= quickPlayLimit())
            break;
        const Home::Jump& jump = m_jumps[i];
        const auto scan = m_scans.constFind(jump.instanceId);
        if (scan == m_scans.cend())
            continue;
        if (jump.server) {
            const QString address = scan->servers.at(jump.index).address.toLower();
            if (servers.contains(address))
                continue;
            servers.insert(address);
        }
        out.append(i);
    }
    return out;
}

// Redraws only when the top of the list, or what a server said, actually differs.
void Feed::publish()
{
    QVariantList top;
    for (const int at : listedJumps())
        top.append(entryFor(m_jumps[at]));

    QString signature;
    for (const QString& key : pingTargets()) {
        const Ping ping = m_pings.value(key);
        signature += QStringLiteral("%1|%2|%3|%4|%5;").arg(key, ping.status).arg(ping.players).arg(ping.max).arg(ping.shown);
    }

    const bool same = top == m_quickPlay && signature == m_signature;
    m_quickPlay = top;
    m_signature = signature;
    if (!same)
        emit quickPlayChanged();
}

void Feed::keepFirst(const QString& entryId, bool on)
{
    if (entryId.isEmpty() || (on && m_keptFirst.value(0) == entryId) || (!on && !m_keptFirst.contains(entryId)))
        return;
    m_keptFirst.removeAll(entryId);
    if (on)
        m_keptFirst.prepend(entryId);
    m_library->store()->setValue(keptFirstKey, QJsonArray::fromStringList(m_keptFirst));
    emit keptFirstChanged();
    publish();
}

// The folders of the worlds in one instance that are kept first.
QStringList Feed::keptWorlds(const QString& instanceId) const
{
    const QString start = QStringLiteral("w:%1:").arg(instanceId);
    QStringList out;
    for (const QString& id : m_keptFirst) {
        if (id.startsWith(start))
            out.append(id.mid(start.size()));
    }
    return out;
}

// ---- what Play has to download first

// Only for the instance played last, which is the one Home leads with. What its versions are made of is read here, as the
// instance's own page does; looking for the files is left to a worker.
void Feed::lookAtFiles()
{
    const QString id = m_recentIds.value(0);
    if (m_filesBusy || id.isEmpty() || !m_running.isEmpty())
        return;
    if (id == m_filesOf && nowMs() - m_filesAt < filesEvery)
        return;
    const InstanceItem* item = m_library->itemFor(id);
    // They are on their way already. followLead() comes back here once they are in.
    if (item && item->fetching())
        return;
    MinecraftInstance* instance = item ? item->instance() : nullptr;
    PackProfile* pack = instance ? instance->getPackProfile() : nullptr;
    if (!pack)
        return;
    if (!pack->isLoaded() && !pack->getCurrentTask()) {
        if (auto loaded = pack->reload(Net::Mode::Offline); !loaded) {
            filesLookedAt(id, 0);
            return;
        }
    }
    if (const Task::Ptr task = pack->getCurrentTask()) {
        connect(task.get(), &Task::finished, this, [this] { m_filesTimer.start(); }, Qt::SingleShotConnection);
        return;
    }
    for (int i = 0; i < pack->rowCount(); i++) {
        const ComponentPtr part = pack->getComponent(static_cast<size_t>(i));
        // Its description comes first, and nobody knows yet what it asks for.
        if (!part || (part->isEnabled() && !part->getVersionFile())) {
            filesLookedAt(id, 0);
            return;
        }
    }
    const auto profile = pack->getProfile();
    if (!profile || !profile->getMainJar()) {
        filesLookedAt(id, 0);
        return;
    }
    const auto assets = profile->getMinecraftAssets();
    const QString assetsId = assets ? assets->id : QString();
    const qint64 allAssets = assets && assets->known ? std::max(0, assets->totalSize) : 0;

    m_filesBusy = true;
    // What is found is about the instance as it is now.
    const QStringList state = m_leadState;
    QPointer<Feed> self(this);
    (void)QtConcurrent::run([self, id, state, files = LibrariesTask::wantedFiles(instance), assetsId, allAssets] {
        qint64 bytes = GameFiles::bytesOf(GameFiles::check(files, GameFiles::Depth::Quick));
        AssetsIndex index;
        const QString path = AssetUpdateTask::indexPath(assetsId);
        // Another version's are there: most are the same ones, and how many cannot be known yet, so they are left out.
        if (assetsId.isEmpty() || !QFileInfo::exists(path))
            bytes += QDir(QStringLiteral("assets/objects")).isEmpty() ? allAssets : 0;
        else if (AssetsUtils::loadAssetsIndexJson(assetsId, path, index))
            bytes += GameFiles::bytesOf(GameFiles::check(AssetUpdateTask::wantedFiles(index), GameFiles::Depth::Quick));
        QMetaObject::invokeMethod(
            qApp,
            [self, id, state, bytes] {
                if (!self)
                    return;
                if (self->m_leadState == state) {
                    self->filesLookedAt(id, bytes);
                    return;
                }
                // It changed while they were counted.
                self->m_filesBusy = false;
                self->m_filesTimer.start();
            },
            Qt::QueuedConnection);
    });
}

void Feed::filesLookedAt(const QString& id, qint64 bytes)
{
    m_filesBusy = false;
    m_filesOf = id;
    m_filesAt = nowMs();
    QVariantMap now;
    if (bytes >= downloadFelt)
        now.insert(id, QVariantMap{ { "kind", QStringLiteral("files") }, { "bytes", static_cast<double>(bytes) } });
    setPending(now);
    if (m_recentIds.value(0) != id)
        m_filesTimer.start();
}

void Feed::setPending(const QVariantMap& pending)
{
    if (pending == m_pending)
        return;
    m_pending = pending;
    emit pendingChanged();
}

// ---- what QML tells

void Feed::setShotsSeen(double when)
{
    if (when == m_shotsSeen)
        return;
    m_shotsSeen = when;
    m_library->store()->setValue(shotsSeenKey, when);
    emit shotsSeenChanged();
}

QColor Feed::colorOf(const QUrl& picture)
{
    const auto known = m_pictureColors.constFind(picture);
    if (known != m_pictureColors.cend())
        return *known;
    // One from the web that is still on its way is asked for again once it shows.
    const QString path = Home::pictureFile(picture, &DiscoverImageProvider::fileFor);
    if (path.isEmpty() || !QFileInfo::exists(path))
        return QColor(Qt::transparent);
    m_pictureColors.insert(picture, QColor(Qt::transparent));
    QPointer<Feed> self(this);
    (void)QtConcurrent::run([self, picture, path] {
        const QColor color = Home::colorBehindWords(path);
        QMetaObject::invokeMethod(
            qApp,
            [self, picture, color] {
                if (!self || color.alpha() == 0)
                    return;
                self->m_pictureColors.insert(picture, color);
                self->m_picturesRead++;
                emit self->picturesReadChanged();
            },
            Qt::QueuedConnection);
    });
    return QColor(Qt::transparent);
}

// A world was moved in or out of the instance by something other than its game.
void Feed::worldsMoved(const QString& instanceId)
{
    if (m_known.contains(instanceId))
        queueScan(instanceId);
}

void Feed::play(const QVariantMap& entry)
{
    InstanceItem* item = qobject_cast<InstanceItem*>(m_library->byId(entry.value(QStringLiteral("instanceId")).toString()));
    if (!item)
        return;
    if (item->running() || item->launching()) {
        m_app->toast(QStringLiteral("info"), tr("%1 is already running").arg(item->name()), tr("Switch to the game to change worlds."));
        return;
    }
    const QString name = entry.value(QStringLiteral("name")).toString();
    QVariantMap target;
    if (entry.value(QStringLiteral("kind")).toString() == QLatin1String("server")) {
        target.insert(QStringLiteral("server"), entry.value(QStringLiteral("address")));
        m_library->launch(item, target);
        m_app->toast(QStringLiteral("info"), tr("Joining %1").arg(name), tr("%1 will join the server once the game has loaded.").arg(item->name()));
    } else {
        target.insert(QStringLiteral("world"), entry.value(QStringLiteral("folder")));
        m_library->launch(item, target);
        m_app->toast(QStringLiteral("info"), tr("Opening %1").arg(name), tr("%1 will open this world when it starts.").arg(item->name()));
    }
}

// ---- pings

// Servers worth asking: the ones on the list, and the ones the top instance's button can offer.
QStringList Feed::pingTargets() const
{
    QStringList out;
    auto add = [this, &out](const Home::Jump& jump) {
        if (!jump.server)
            return;
        const auto scan = m_scans.constFind(jump.instanceId);
        if (scan == m_scans.cend())
            return;
        const QString key = scan->servers.at(jump.index).address.toLower();
        if (!out.contains(key))
            out.append(key);
    };
    for (const int at : listedJumps())
        add(m_jumps[at]);
    if (!m_recentIds.isEmpty()) {
        for (const Home::Jump& jump : m_jumps) {
            if (jump.instanceId == m_recentIds.first())
                add(jump);
        }
    }
    return out;
}

void Feed::ensurePings(bool stale)
{
    const qint64 now = nowMs();
    for (const QString& key : pingTargets()) {
        if (m_tasks.contains(key))
            continue;
        const auto known = m_pings.constFind(key);
        if (known == m_pings.cend() || (stale && now - known->asked >= pingEvery))
            ping(key);
    }
}

// The same status request the old server page makes, run without any widget. A
// row that already has an answer keeps showing it while the new one is on its way.
void Feed::ping(const QString& key)
{
    Ping& state = m_pings[key];
    state.attempt++;
    state.answered = false;
    state.asked = nowMs();
    const int attempt = state.attempt;

    const MinecraftTarget target = MinecraftTarget::parse(key, false);
    auto* task = new ServerPingTask(target.address, target.port);
    m_tasks.insert(key, Task::Ptr(task));

    connect(task, &Task::succeeded, this, [this, key, attempt, task] {
        Ping result;
        result.status = QStringLiteral("online");
        result.players = std::max(0, task->m_outputOnlinePlayers);
        result.max = std::max(0, task->m_outputMaxPlayers);
        result.ms = std::max(0, task->m_outputLatencyMs);
        answered(key, attempt, result);
    });
    connect(task, &Task::failed, this, [this, key, attempt](const QString&) {
        Ping result;
        result.status = QStringLiteral("unreachable");
        answered(key, attempt, result);
    });
    connect(task, &Task::finished, this, [this, key] { m_tasks.remove(key); });
    QTimer::singleShot(pingGiveUp, this, [this, key, attempt] {
        const auto it = m_pings.find(key);
        if (it == m_pings.end() || it->attempt != attempt || it->answered)
            return;
        it->status = QStringLiteral("unreachable");
        m_publishTimer.start();
    });
    task->start();
}

void Feed::answered(const QString& key, int attempt, const Ping& result)
{
    const auto it = m_pings.find(key);
    if (it == m_pings.end() || it->attempt != attempt)
        return;
    const bool steady = result.status == QLatin1String("online") && it->status == QLatin1String("online") && std::abs(result.ms - it->shown) < pingJitter;
    it->answered = true;
    it->status = result.status;
    it->players = result.players;
    it->max = result.max;
    it->ms = result.ms;
    if (!steady)
        it->shown = result.ms;
    m_publishTimer.start();
}

// ---- Home opened

void Feed::refresh()
{
    // With nothing running the order can change without anyone watching it move.
    if (m_running.isEmpty())
        rebuildRecent();
    rebuildWeek();
    armMidnight();

    const qint64 now = nowMs();
    if (now - m_lastFullScan >= rescanEvery) {
        m_lastFullScan = now;
        for (const InstanceItem* item : m_library->instances())
            queueScan(item->instanceId());
    }
    m_diskWanted = true;
    m_scanTimer.start();
    m_filesTimer.start();
    ensurePings(true);
}

// ---- what needs attention

void Feed::dismiss(const QString& itemId)
{
    m_dismissed.insert(itemId);
    rebuildAttention();
}

void Feed::rebuildAttention()
{
    struct Crash {
        QString id;
        qint64 when;
    };
    QList<Crash> crashes;
    QList<const InstanceItem*> updates;
    QSet<QString> crashed;

    for (const InstanceItem* item : m_library->instances()) {
        const BaseInstance* instance = item->instance();
        if (!instance)
            continue;
        if (instance->hasCrashed()) {
            const QString id = item->instanceId();
            crashed.insert(id);
            // The flag only lives while the launcher does, so the moment it is first
            // seen is close to when the game went down.
            if (!m_crashSeen.contains(id))
                m_crashSeen.insert(id, nowMs());
            crashes.append({ id, m_crashSeen.value(id) });
        }
        if (item->updateCount() > 0)
            updates.append(item);
    }
    // Starting the instance again clears the flag, and a new crash then shows up again.
    for (auto it = m_crashSeen.begin(); it != m_crashSeen.end();) {
        if (crashed.contains(it.key())) {
            ++it;
        } else {
            m_dismissed.remove(QStringLiteral("crash-") + it.key());
            it = m_crashSeen.erase(it);
        }
    }

    std::sort(crashes.begin(), crashes.end(), [](const Crash& a, const Crash& b) { return a.when != b.when ? a.when > b.when : a.id < b.id; });
    std::sort(updates.begin(), updates.end(), [](const InstanceItem* a, const InstanceItem* b) {
        return a->lastPlayed() != b->lastPlayed() ? a->lastPlayed() > b->lastPlayed() : a->instanceId() < b->instanceId();
    });

    QVariantList out;
    for (const Crash& crash : std::as_const(crashes)) {
        // The launcher keeps no account of why the game went down, so there is no summary.
        out.append(QVariantMap{ { "itemId", QStringLiteral("crash-") + crash.id },
                                { "kind", QStringLiteral("crash") },
                                { "instanceId", crash.id },
                                { "when", static_cast<double>(crash.when) },
                                { "summary", QString() } });
    }
    for (const InstanceItem* item : std::as_const(updates)) {
        out.append(QVariantMap{ { "itemId", QStringLiteral("update-") + item->instanceId() },
                                { "kind", QStringLiteral("update") },
                                { "instanceId", item->instanceId() },
                                { "version", item->instance()->updateAvailableVersion() } });
    }
    if (m_library->count() > 0 && m_disk.known && m_disk.free < lowDisk) {
        out.append(QVariantMap{ { "itemId", QStringLiteral("disk") },
                                { "kind", QStringLiteral("disk") },
                                { "drive", m_disk.drive },
                                { "freeBytes", static_cast<double>(m_disk.free) } });
    }

    QVariantList shown;
    for (const QVariant& item : std::as_const(out)) {
        if (!m_dismissed.contains(item.toMap().value(QStringLiteral("itemId")).toString()))
            shown.append(item);
    }
    if (shown == m_attention)
        return;
    m_attention = shown;
    emit attentionChanged();
}

// ---- your week

void Feed::rebuildWeek()
{
    const Home::Week week = Home::summarize(m_recorder->log().sessions(), nowMs(), QTimeZone::systemTimeZone(),
                                            [this](const QString& id) { return m_library->itemFor(id) != nullptr; });

    QVariantList days;
    for (const Home::Day& day : week.days) {
        QVariantList played;
        for (const Home::Played& entry : day.played)
            played.append(QVariantMap{ { "instanceId", entry.instanceId }, { "seconds", static_cast<double>(entry.seconds) } });
        days.append(QVariantMap{ { "day", static_cast<double>(day.day) },
                                 { "seconds", static_cast<double>(day.seconds) },
                                 { "top", day.top },
                                 { "played", played } });
    }
    // A null for the page (not undefined). Built from the type directly: fromValue(nullptr)
    // makes the compiler warn about unreachable code inside Qt, and warnings are errors here.
    const QVariant top = week.topId.isEmpty() ? QVariant::fromMetaType(QMetaType::fromType<std::nullptr_t>())
                                              : QVariant(QVariantMap{ { "instanceId", week.topId }, { "seconds", static_cast<double>(week.topSeconds) } });
    const int total = static_cast<int>(week.total);
    const int previous = static_cast<int>(week.previous);

    if (days == m_week && total == m_weekTotal && previous == m_lastWeekTotal && top == m_weekTop)
        return;
    m_week = days;
    m_weekTotal = total;
    m_lastWeekTotal = previous;
    m_weekTop = top;
    emit weekChanged();
}

// The seven days move on at local midnight even when nothing else happens.
void Feed::armMidnight()
{
    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime next = now.date().addDays(1).startOfDay();
    m_midnight.start(static_cast<int>(std::max<qint64>(1000, now.msecsTo(next) + 1000)));
}

}  // namespace Portal
