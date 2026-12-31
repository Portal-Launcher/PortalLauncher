// SPDX-License-Identifier: GPL-3.0-only
#include "Keeper.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QLoggingCategory>
#include <QRandomGenerator>
#include <QThread>
#include <QtConcurrent>

#include <algorithm>
#include <exception>
#include <utility>

#include "GoogleDrive.h"
#include "KeepLink.h"
#include "KeptFile.h"
#include "SafeNames.h"
#include "SetAside.h"
#include "worldkeep/KeepTalk.h"
#include "worldspace/Nbt.h"
#include "worldspace/WorldFiles.h"

Q_LOGGING_CATEGORY(keeperLog, "portal.keeper")

namespace PortalAccount {

using WorldKeep::KeptWorld;
using WorldKeep::SaveList;

namespace {

// What the other launcher is told when a save it asked for is here.
const QString kHere = QStringLiteral("here");
// While a game runs here, so that it keeps the line.
constexpr qint64 kGentle = 512 * 1024;
// How long the game may take from Play to the world. Then the world goes back, if nobody was in it.
constexpr qint64 kStartWait = 15 * 60 * 1000;
// So long somebody who pressed Play still waits for the game while the line is coming back.
constexpr qint64 kWishHolds = 10 * 1000;
constexpr int kMostGiving = 4;
// Whoever stops getting a world back after its thirty days still has it in Google Drive for so long.
constexpr qint64 kThinkAgain = 24 * 60 * 60 * 1000;
// So often the newest save may come to nothing before the one from before it is offered.
constexpr int kBadEnough = 3;
// What is here and can't be read may only be held by a virus scanner. It is laid aside when it is the same this often.
constexpr int kSpoiltEnough = 2;
const QString kBackHome = QStringLiteral("back-");
// Whoever played along is asked to open it again for this long after the host had to go.
constexpr qint64 kHandOnFor = 20 * 60 * 1000;
// A friend's PC is nearer than Google. This long it has to answer first.
constexpr qint64 kFriendsFirst = 6000;
// Whoever played it puts it up at once. When they can't, its owner does, and then anybody.
constexpr qint64 kOwnerAfter = 2 * 60 * 1000;
constexpr qint64 kOthersAfter = 10 * 60 * 1000;
constexpr qint64 kDay = 24LL * 60 * 60 * 1000;
// How long a world still lies in somebody's Google Drive after they left it or it ended. What lies there can be the only
// copy of the last evening, so it never goes at once.
constexpr qint64 kAfterLeaving = 30 * kDay;
// The key can be on a PC that is only off. After this long its owner makes another.
constexpr qint64 kKeyless = 7 * kDay;
constexpr int kReadAgain = 10 * 1000;

qint64 nowMs()
{
    return QDateTime::currentMSecsSinceEpoch();
}

QByteArray freshRandom()
{
    QByteArray out(16, Qt::Uninitialized);
    QRandomGenerator::system()->generate(reinterpret_cast<quint32*>(out.data()), reinterpret_cast<quint32*>(out.data() + out.size()));
    return out;
}
QString word(const QByteArray& bytes)
{
    return QString::fromLatin1(bytes.toHex());
}
QByteArray unword(const QJsonValue& value)
{
    return QByteArray::fromHex(value.toString().toLatin1());
}

// What Portal wrote down about the shared worlds on this PC, by world.
struct Notes {
    QHash<QString, QJsonObject> read;
    QHash<QString, QStringList> unreadable;  // there, but not to be read right now; what their folders were called is in another
};
// `only`: just these. Empty: all of them.
Notes notesIn(const QString& folder, const QSet<QString>& only)
{
    Notes out;
    const auto files = QDir(folder).entryInfoList({ QStringLiteral("*.place") }, QDir::Files);
    for (const QFileInfo& file : files) {
        const QString id = file.completeBaseName();
        if (!isWorldId(id) || (!only.isEmpty() && !only.contains(id)))
            continue;
        KeptFile::State state = KeptFile::State::NotRead;
        const auto bytes = KeptFile::bytesOf(file.filePath(), &state);
        if (state == KeptFile::State::Missing)
            continue;
        const QJsonObject json = bytes ? QJsonDocument::fromJson(*bytes).object() : QJsonObject();
        if (json.value(QStringLiteral("format")).toInt() == 1)
            out.read.insert(id, json);
        // One that makes no sense is kept beside the new one. Until that worked nothing is written over it.
        else if (!bytes || !SetAside::moveAside(file.filePath(), {}))
            out.unreadable.insert(id, KeptWorld(folder + QLatin1Char('/') + id + QStringLiteral(".json"), QString(), QString()).folders());
    }
    return out;
}

QString homeIn(const QString& root, const QString& world)
{
    return root + QStringLiteral("/shared-worlds/") + world;
}
QString keyIn(const QString& root, const QString& world)
{
    QFile file(homeIn(root, world) + QStringLiteral("/here"));
    return file.open(QIODevice::ReadOnly) ? QString::fromLatin1(file.read(100)) : QString();
}
// The instance this copy is in: the one it was in, else the one that has its key now.
std::optional<KeeperHost::Instance> locate(const QList<KeeperHost::Instance>& all, const QString& instanceId, const QString& key, const QString& world)
{
    if (key.isEmpty())
        return std::nullopt;
    std::optional<KeeperHost::Instance> other;
    for (const auto& one : all) {
        if (keyIn(one.root, world) != key)
            continue;
        if (one.id == instanceId)
            return one;
        other = one;
    }
    return other;
}

// Before 1.16 nothing on the drive says that a world is open.
bool showsLock(const QString& minecraft)
{
    const QStringList parts = minecraft.split(QLatin1Char('.'));
    return parts.size() < 2 || parts.at(0) != QLatin1String("1") || parts.at(1).section(QLatin1Char('-'), 0, 0).toInt() >= 16;
}

// Portal was not there when the game ended, but the game wrote down that it ended as it should.
bool endedWell(const QString& game, const QString& world)
{
    QFile log(game + QStringLiteral("/logs/latest.log"));
    const QFileInfo info(log.fileName());
    if (!info.exists() || info.lastModified().addSecs(10) < QFileInfo(world + QStringLiteral("/level.dat")).lastModified() || !log.open(QIODevice::ReadOnly))
        return false;
    log.seek(std::max<qint64>(0, log.size() - 8192));
    return log.readAll().contains("Stopping!");
}

// Everybody who may have the world on their PC, always in the same order.
QStringList carriersOf(const SharedWorld& world)
{
    QStringList out{ world.ownerId };
    for (const SharedWorld::Member& one : world.people) {
        if (one.carries && one.agreed)
            out.append(one.id);
    }
    out.sort();
    out.removeDuplicates();
    return out;
}

// Asked again later: nothing was decided.
bool passing(const Reply& reply)
{
    return reply.status == 0 || reply.error == QLatin1String("slow_down") || reply.error == QLatin1String("timeout") || reply.error == QLatin1String("offline")
           || reply.status == 429 || reply.status >= 500;
}

QString ownName(const QString& name, qint64 at)
{
    return Keeper::tr("%1, %2").arg(name, QLocale().toString(QDateTime::fromMSecsSinceEpoch(at).date(), Keeper::tr("d MMMM", "how a day and its month are written, in Qt's letters: 3 December")));
}

QString lockOfHome(const QString& home)
{
    return home + QStringLiteral(".lock");
}
// Says no when another launcher is at it right now.
std::shared_ptr<QLockFile> holdHome(const QString& home, bool* taken = nullptr)
{
    QDir().mkpath(QFileInfo(home).path());
    auto out = std::make_shared<QLockFile>(lockOfHome(home));
    // However long it takes. One whose program is gone doesn't count.
    out->setStaleLockTime(0);
    if (out->tryLock(0))
        return out;
    if (taken)
        *taken = out->error() == QLockFile::LockFailedError;
    return nullptr;
}
// Whose notes they belong to. Two Portals can share an instance.
QString tagOf(const QString& notes)
{
    return QString::fromLatin1(QCryptographicHash::hash(notes.toUtf8(), QCryptographicHash::Sha256).first(8).toHex());
}
// The saves in it that pieces can be taken from. With `careful`, only those of which nothing is damaged.
QList<WorldKeep::Kept> usable(const KeptWorld& kept, bool careful, const WorldKeep::Watch& look)
{
    auto out = kept.all();
    if (careful)
        out.removeIf([&look](const WorldKeep::Kept& one) { return !WorldKeep::verify(one, look).isEmpty(); });
    return out;
}
// Runs on a worker. `held` is the lock of one of them, when there is one.
void removeHomes(const QStringList& homes, const QString& mine, const std::shared_ptr<QLockFile>& held)
{
    for (const QString& home : homes) {
        const auto lock = held && home == mine ? held : QFileInfo::exists(home) ? holdHome(home) : nullptr;
        // Another launcher is at it.
        if (!lock && QFileInfo::exists(home))
            continue;
        if (QFileInfo::exists(home))
            WorldKeep::removeFolder(home);
        if (lock)
            lock->unlock();
        // Only when it is empty.
        QDir().rmdir(QFileInfo(home).path());
    }
}

}  // namespace

// ---------------------------------------------------------------------------
// Rooms

Keeper::Keeper(KeeperHost* host, QObject* parent) : QObject(parent), m_host(host), m_stop(std::make_shared<std::atomic_bool>(false))
{
    // One after the other: a drive is no faster with two worlds at once, and nothing here overtakes anything.
    m_pool.setMaxThreadCount(1);
    m_pool.setThreadPriority(QThread::LowPriority);
    m_soon.setSingleShot(true);
    connect(&m_soon, &QTimer::timeout, this, [this] {
        settleRest();
        const auto rooms = m_rooms.values();
        for (const RoomPtr& one : rooms)
            settle(one);
        adoptBacks();
        const auto backs = m_backs.values();
        for (const BackPtr& one : backs)
            settleBack(one);
        setPaces();
    });
    m_again.setSingleShot(true);
    connect(&m_again, &QTimer::timeout, this, &Keeper::settleSoon);
    connect(host, &KeeperHost::accountChanged, this, &Keeper::accountChanged);
    connect(host, &KeeperHost::lineChanged, this, &Keeper::lineChanged);
    connect(host, &KeeperHost::heard, this, &Keeper::heard);
    m_drive = host->drive();
    if (m_drive && m_drive->offered()) {
        m_shelf = new Shelf(m_drive, this);
        connect(m_drive, &GoogleDrive::changed, this, [this] {
            for (const RoomPtr& one : std::as_const(m_rooms)) {
                one->lookedForKey = false;
                one->placeFrom = one->fetchFrom = 0;
            }
            // The sign-in may open what the link didn't.
            for (const BackPtr& one : std::as_const(m_backs)) {
                one->notBefore = 0;
                if (m_drive->connected() && std::exchange(one->shut, false)) {
                    one->bad = 0;
                    one->poor.clear();
                }
            }
            m_restKnown = false;
            touched();
            settleSoon();
        });
        connect(m_shelf, &Shelf::changed, this, [this] {
            touched();
            settleSoon();
        });
        connect(m_shelf, &Shelf::placed, this, &Keeper::settleSoon);
        connect(m_shelf, &Shelf::moved, this, [this](const QString& world, qint64 done, qint64 total) {
            if (const BackPtr back = this->back(world); back && back->fetching) {
                if (done == 0)
                    back->since.start();
                back->progress = total > 0 ? static_cast<double>(done) / static_cast<double>(total) : 1.0;
                return touched();
            }
            const RoomPtr one = this->room(world);
            if (!one || !one->fetching)
                return;
            if (done == 0)
                one->since.start();
            one->progress = total > 0 ? static_cast<double>(done) / static_cast<double>(total) : 1.0;
            touched();
        });
        connect(m_shelf, &Shelf::got, this, [this](const QString& world, const QByteArray& mark, const QByteArray& list) {
            if (const BackPtr back = this->back(world); back && back->fetching && back->mark == mark)
                return putBack(back, back->home, list);
            if (const RoomPtr one = this->room(world); one && one->fetching) {
                one->fetching = false;
                one->fetchFailures = 0;
                one->progress = -1;
                got(one, list);
            }
        });
        connect(m_shelf, &Shelf::missed, this, [this](const QString& world, const QByteArray& mark, Shelf::Miss why, qint64 roomMissing) {
            if (const BackPtr back = this->back(world); back && back->fetching && back->mark == mark)
                return missedBack(back, why, roomMissing);
            if (const RoomPtr one = this->room(world); one && one->fetching)
                missed(one, mark, why, roomMissing);
        });
    }
    accountChanged();
}

Keeper::~Keeper()
{
    stop();
}

void Keeper::stop()
{
    if (m_stop->exchange(true))
        return;
    for (const RoomPtr& one : std::as_const(m_rooms))
        hangUp(one);
    for (const BackPtr& one : std::as_const(m_backs))
        one->stop->store(true);
    if (m_shelf)
        m_shelf->stop();
    m_pool.clear();
    m_pool.waitForDone();
    for (auto it = m_dropped.cbegin(); it != m_dropped.cend(); ++it) {
        if (!m_backs.contains(it.key()) && !it->done->load())
            removeHomes(it->homes, {}, nullptr);
    }
}

void Keeper::touched()
{
    // Several things change in one go, and the page needs to hear of it once.
    if (std::exchange(m_touched, true))
        return;
    QMetaObject::invokeMethod(
        this,
        [this] {
            m_touched = false;
            emit changed();
        },
        Qt::QueuedConnection);
}

void Keeper::settleSoon()
{
    if (!m_soon.isActive())
        m_soon.start(0);
}
void Keeper::settleIn(qint64 ms)
{
    if (!m_again.isActive() || m_again.remainingTime() > ms)
        m_again.start(static_cast<int>(std::clamp<qint64>(ms, 0, 60'000)) + 20);
}

template <typename Work, typename Then>
void Keeper::work(const RoomPtr& room, WorldHere::Doing doing, Work job, Then then)
{
    using Out = std::invoke_result_t<Work>;
    room->busy = true;
    room->doing = doing;
    room->progress = -1;
    room->since.start();
    touched();
    auto* watcher = new QFutureWatcher<Out>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, room, then] {
        watcher->deleteLater();
        room->busy = false;
        room->doing = WorldHere::Doing::Nothing;
        room->progress = -1;
        // Another account, or Portal is closing. What was done on the drive is found again by looking.
        if (m_stop->load() || m_rooms.value(room->id) != room || !watcher->future().isValid() || watcher->future().resultCount() == 0)
            return;
        then(watcher->future().takeResult());
        touched();
        settleSoon();
    });
    watcher->setFuture(QtConcurrent::run(&m_pool, std::move(job)));
}

WorldKeep::Watch Keeper::watch(const RoomPtr& room)
{
    auto last = std::make_shared<QElapsedTimer>();
    return { m_stop.get(), [this, room, last, stop = m_stop](qint64 done, qint64 total) {
                if (total <= 0 || (last->isValid() && last->elapsed() < 150 && done < total) || stop->load())
                    return;
                last->start();
                QMetaObject::invokeMethod(
                    this,
                    [this, room, done, total] {
                        if (!room->busy)
                            return;
                        room->progress = static_cast<double>(done) / static_cast<double>(total);
                        touched();
                    },
                    Qt::QueuedConnection);
            }, room->halt };
}

void Keeper::say(const QJsonObject& message, const Callback& then)
{
    if (then)
        m_host->ask(this, message, then);
    else
        m_host->ask(this, message, [](const Reply&) {});
}

QString Keeper::noteOf(const QString& id) const
{
    return m_host->notes() + QLatin1Char('/') + id + QStringLiteral(".json");
}
QString Keeper::placeOf(const QString& id) const
{
    return m_host->notes() + QLatin1Char('/') + id + QStringLiteral(".place");
}

Keeper::RoomPtr Keeper::room(const QString& id) const
{
    return m_rooms.value(id);
}

void Keeper::write(const RoomPtr& room)
{
    QJsonArray aside;
    for (const QByteArray& one : std::as_const(room->aside))
        aside.append(word(one));
    QJsonArray chosen;
    for (auto it = room->chosen.cbegin(); it != room->chosen.cend(); ++it)
        chosen.append(QJsonObject{ { QStringLiteral("id"), it.key() }, { QStringLiteral("carries"), it.value() } });
    const QJsonObject json{ { QStringLiteral("format"), 1 },
                            { QStringLiteral("world"), room->told },
                            { QStringLiteral("instance"), room->instanceId },
                            { QStringLiteral("key"), room->key },
                            { QStringLiteral("asking"), word(room->asking) },
                            { QStringLiteral("sharing"), room->sharing },
                            { QStringLiteral("calledOff"), room->calledOff },
                            { QStringLiteral("chosen"), chosen },
                            { QStringLiteral("question"), word(room->question) },
                            { QStringLiteral("damage"), QJsonArray::fromStringList(room->damage) },
                            { QStringLiteral("aside"), aside },
                            { QStringLiteral("keyless"), static_cast<double>(room->keyless) },
                            { QStringLiteral("made"), word(room->madeHere) },
                            { QStringLiteral("over"), room->over } };
    const QString path = placeOf(room->id);
    // In the same line as everything else, so what follows finds it written.
    m_pool.start([path, bytes = QJsonDocument(json).toJson(QJsonDocument::Compact)] {
        QDir().mkpath(QFileInfo(path).path());
        if (const QString problem = KeptFile::save(path, bytes); !problem.isEmpty())
            qCWarning(keeperLog) << "note:" << problem;
    });
}

// Everything here of a world that is over: its folder and what Portal wrote about it.
void Keeper::remove(const RoomPtr& room)
{
    hangUp(room);
    room->leaving = true;
    const auto all = m_host->instances();
    work(
        room, WorldHere::Doing::Saving,
        [all, id = room->id, instance = room->instanceId, key = room->key, note = noteOf(room->id), place = placeOf(room->id)] {
            if (const auto at = locate(all, instance, key, id)) {
                if (!WorldKeep::removeFolder(homeIn(at->root, id)))
                    return false;
                QDir(at->root).rmdir(QStringLiteral("shared-worlds"));
            }
            QFile::remove(note);
            QFile::remove(place);
            return true;
        },
        [this, room](bool gone) {
            if (!gone)
                return later(room, tr("The copy of this world can't be removed right now. Something has a file of it open."), 60);
            drop(room);
        });
}

void Keeper::drop(const RoomPtr& room)
{
    hangUp(room);
    m_rooms.remove(room->id);
    emit dropped(room->id);
    touched();
}

void Keeper::accountChanged()
{
    const QString account = m_host->account();
    if (account == m_account)
        return;
    m_account = account;
    for (const RoomPtr& one : std::as_const(m_rooms))
        hangUp(one);
    m_rooms.clear();
    for (const BackPtr& one : std::as_const(m_backs))
        one->stop->store(true);
    m_backs.clear();
    m_adopted = false;
    m_onlyThere.clear();
    m_heardAll = m_restKnown = false;
    m_unread.clear();
    m_listed = false;
    m_available = false;
    ++m_line;
    m_leavingDrive = false;
    if (m_shelf)
        m_shelf->open(account.isEmpty() ? QString() : m_host->notes(), m_host->device());
    touched();
    if (account.isEmpty())
        return;
    // What was here when Portal closed.
    auto* watcher = new QFutureWatcher<Notes>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, account] {
        watcher->deleteLater();
        if (m_account != account || m_stop->load())
            return;
        const Notes notes = watcher->result();
        for (auto it = notes.read.cbegin(); it != notes.read.cend(); ++it)
            enter(it.key(), it.value());
        m_unread = notes.unreadable;
        if (!m_unread.isEmpty())
            QTimer::singleShot(kReadAgain, this, &Keeper::readAgain);
        m_listed = true;
        touched();
        lineChanged();
        settleSoon();
        // Whatever was opened meanwhile is told apart now.
        const auto entered = m_entered.values();
        for (const QString& one : entered)
            worldEntered(one);
        emit openChanged({});
    });
    watcher->setFuture(QtConcurrent::run(&m_pool, [folder = m_host->notes()] { return notesIn(folder, {}); }));
}

// What was here of one world when Portal closed.
void Keeper::enter(const QString& id, const QJsonObject& note)
{
    const auto made = std::make_shared<Room>();
    made->id = id;
    made->told = note.value(QStringLiteral("world")).toObject();
    made->seen = SharedWorld::read(made->told);
    made->instanceId = note.value(QStringLiteral("instance")).toString();
    made->key = note.value(QStringLiteral("key")).toString();
    made->asking = unword(note.value(QStringLiteral("asking")));
    made->sharing = note.value(QStringLiteral("sharing")).toString();
    made->question = unword(note.value(QStringLiteral("question")));
    for (const auto& one : note.value(QStringLiteral("damage")).toArray())
        made->damage.append(one.toString());
    made->over = note.value(QStringLiteral("over")).toBool();
    made->calledOff = note.value(QStringLiteral("calledOff")).toBool() || (made->over && !made->sharing.isEmpty());
    for (const auto& one : note.value(QStringLiteral("aside")).toArray())
        made->aside.append(unword(one));
    for (const auto& one : note.value(QStringLiteral("chosen")).toArray())
        made->chosen.insert(one.toObject().value(QStringLiteral("id")).toString(), one.toObject().value(QStringLiteral("carries")).toBool());
    made->keyless = static_cast<qint64>(note.value(QStringLiteral("keyless")).toDouble());
    made->madeHere = unword(note.value(QStringLiteral("made")));
    m_rooms.insert(id, made);
}

// Another program had some of the notes open. Until they are read, nothing is said about those worlds, and nothing written.
void Keeper::readAgain()
{
    if (m_unread.isEmpty() || m_stop->load())
        return;
    auto* watcher = new QFutureWatcher<Notes>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, account = m_account, before = m_unread] {
        watcher->deleteLater();
        // Looked at twice at a time, the first one has them already.
        if (m_account != account || m_unread != before || m_stop->load())
            return;
        const Notes notes = watcher->result();
        m_unread = notes.unreadable;
        if (!m_unread.isEmpty())
            QTimer::singleShot(kReadAgain, this, &Keeper::readAgain);
        if (m_unread == before)
            return;
        for (auto it = notes.read.cbegin(); it != notes.read.cend(); ++it)
            enter(it.key(), it.value());
        touched();
        settleSoon();
        // What the service said about them was passed over.
        askList();
        const auto entered = m_entered.values();
        for (const QString& one : entered)
            tellApart(one, 0);
        emit openChanged({});
    });
    const QStringList ids = m_unread.keys();
    watcher->setFuture(QtConcurrent::run(&m_pool, [folder = m_host->notes(), only = QSet<QString>(ids.begin(), ids.end())] { return notesIn(folder, only); }));
}

void Keeper::lineChanged()
{
    // What this PC has comes first, so nothing the service says is taken for new.
    if (!m_listed)
        return;
    ++m_line;
    m_heardAll = m_restKnown = false;
    for (const RoomPtr& one : std::as_const(m_rooms)) {
        one->fresh = false;
        one->looking = true;
        one->saidHere = false;
        one->saidHave.clear();
        one->saidWant.clear();
        one->triedLines.clear();
        one->offers.clear();
        one->saidWantKey = false;
        one->keyTried.clear();
        one->fetchFrom = one->placeFrom = 0;
        one->letFrom = 0;
        one->notBefore = 0;
        one->failures = 0;
    }
    if (m_host->online() && !m_host->offered())
        m_available = false;
    touched();
    askList();
}

void Keeper::askList()
{
    if (!m_host->online() || !m_host->offered())
        return;
    // "rest": what lies in the Drive of a world that ended stays for a while here, so the service may say that it ended.
    // One that doesn't know the word says that it is missing, and that is taken the same way.
    say({ { QStringLiteral("t"), QStringLiteral("keep.list") }, { QStringLiteral("device"), m_host->device() }, { QStringLiteral("can"), QJsonArray{ QStringLiteral("rest") } } }, [this, line = m_line](const Reply& reply) {
        if (line == m_line)
            listed(reply);
    });
}

void Keeper::listed(const Reply& reply)
{
    if (!reply.ok) {
        // An older service doesn't know the question, and then there is none of this here.
        if (passing(reply))
            QTimer::singleShot(std::max(20, reply.retryAfter) * 1000, this, [this, line = m_line] {
                if (line == m_line)
                    lineChanged();
            });
        else
            qCDebug(keeperLog) << "list:" << reply.error;
        return;
    }
    m_available = true;
    if (const auto points = readMeetingPoints(reply.body.value(QStringLiteral("iceServers")).toArray()); !points.isEmpty())
        m_points = points;
    QSet<QString> there;
    for (const auto& value : reply.body.value(QStringLiteral("worlds")).toArray()) {
        there.insert(value.toObject().value(QStringLiteral("id")).toString());
        take(value.toObject());
    }
    const auto rooms = m_rooms.values();
    for (const RoomPtr& one : rooms) {
        // Shared before Portal closed, and the service never heard of it: it is told again.
        if (!there.contains(one->id) && (one->sharing.isEmpty() || one->seen) && !one->over)
            gone(one->id, QStringLiteral("missing"));
    }
    m_heardAll = true;
    touched();
    settleSoon();
}

void Keeper::take(const QJsonObject& json)
{
    const auto world = SharedWorld::read(json);
    // One whose note can't be read is here already, and Portal only can't say how much of it.
    if (!world || m_unread.contains(world->id))
        return;
    RoomPtr one = room(world->id);
    if (!one) {
        one = std::make_shared<Room>();
        one->id = world->id;
        m_rooms.insert(one->id, one);
    }
    const bool other = !one->seen || one->seen->save != world->save;
    // Everything about who may come in counts at once.
    const bool people = one->seen && one->seen->people != world->people;
    const bool news = one->told != json;
    one->told = json;
    one->seen = world;
    one->fresh = true;
    if (other) {
        one->saidWant.clear();
        one->triedLines.clear();
        one->looking = true;
        // Another one is the newest now. What came of the one before stays, most of it is in this one too.
        if (m_shelf && std::exchange(one->fetching, false)) {
            one->progress = -1;
            m_shelf->stopGetting(one->id);
        }
        one->lost.clear();
        one->fetchFrom = 0;
        one->fetchFailures = 0;
    }
    // A copy on its way to somebody who may not have it any more stops in the middle.
    if (people) {
        const QStringList may = carriersOf(*world);
        for (const Giving& giving : std::as_const(one->giving)) {
            if (giving.link && giving.who != m_account && !may.contains(giving.who))
                QMetaObject::invokeMethod(giving.link.data(), &KeepLink::hangUp, Qt::QueuedConnection);
        }
    }
    // Shared again before it was cleared away here.
    if (one->over)
        one->leaving = false;
    if (std::exchange(one->over, false) || news)
        write(one);
    if (people && one->open)
        emit openChanged(one->instanceId);
    touched();
    settleSoon();
}

void Keeper::gone(const QString& id, const QString& why)
{
    const RoomPtr one = room(id);
    if (!one || one->over)
        return;
    hangUp(one);
    if (m_shelf)
        m_shelf->leave(id, nowMs() + kAfterLeaving, { one->seen ? one->seen->name : QString(), one->seen ? one->seen->game.json() : QJsonObject(), one->instanceId });
    // Ended while it was only about to be shared: it isn't told to the service once more.
    if (one->calledOff || !one->sharing.isEmpty()) {
        one->calledOff = true;
        one->toldService = false;
        write(one);
        touched();
        settleSoon();
        return;
    }
    const QString name = one->seen ? one->seen->name : QString();
    const bool mine = one->seen && one->seen->mine();
    const bool nothing = one->instanceId.isEmpty();
    if (one->open)
        emit openChanged(one->instanceId);
    if (nothing) {
        QFile::remove(placeOf(id));
        drop(one);
    } else {
        one->over = true;
        one->wish = Wish::None;
        one->fresh = false;
        write(one);
    }
    // Whoever ended it or left it did so just now.
    if (!mine && why != QLatin1String("left"))
        emit this->news(why == QLatin1String("removed") ? QStringLiteral("gone") : QStringLiteral("ended"), id, name);
    touched();
    settleSoon();
}

void Keeper::heard(const QJsonObject& message)
{
    const QString kind = message.value(QStringLiteral("t")).toString();
    if (!kind.startsWith(QLatin1String("keep")) || !m_listed)
        return;
    if (kind == QLatin1String("keep"))
        return take(message.value(QStringLiteral("world")).toObject());
    const QString id = message.value(QStringLiteral("world")).toString();
    const RoomPtr one = room(id);
    if (!one)
        return;
    const QString who = message.value(QStringLiteral("who")).toString();
    const QString line = message.value(QStringLiteral("line")).toString();
    if (kind == QLatin1String("keep.gone"))
        gone(id, message.value(QStringLiteral("why")).toString());
    else if (kind == QLatin1String("keep.have"))
        call(one, who, line);
    else if (kind == QLatin1String("keep.wanted")) {
        // Only what counts. An evening the service doesn't have yet is nobody's business.
        const bool newest = one->drive && one->drive->newest && one->seen && one->seen->save && one->drive->newest->mark == one->seen->save->mark;
        if ((newest || (message.value(QStringLiteral("key")).toBool() && rightKey(*one))) && one->giving.size() < kMostGiving)
            signalTo(one, who, line, word(freshRandom()), kHere);
    } else if (kind == QLatin1String("keep.signal"))
        answer(one, who, line, message.value(QStringLiteral("link")).toString(), message.value(QStringLiteral("data")).toString());
}

void Keeper::later(const RoomPtr& room, const QString& problem, int seconds)
{
    room->problem = problem;
    // Longer each time, and at most five minutes.
    const int step = std::min(300, 5 << std::min(room->failures++, 8));
    room->notBefore = nowMs() + std::max(seconds, step) * 1000LL;
    room->looking = true;
    touched();
    settleSoon();
}

// ---------------------------------------------------------------------------
// One step

void Keeper::settle(const RoomPtr& room)
{
    if (m_stop->load() || m_rooms.value(room->id) != room)
        return;
    letIn(room);
    if (room->busy)
        return;
    if (const qint64 wait = room->notBefore - nowMs(); wait > 0) {
        if (!m_again.isActive() || m_again.remainingTime() > wait)
            m_again.start(static_cast<int>(std::min<qint64>(wait, 60'000)) + 20);
        return;
    }
    if (room->leaving)
        return remove(room);
    if (room->calledOff)
        return callOff(room);
    if (room->instanceId.isEmpty())
        return;
    if (std::exchange(room->looking, false) || !room->drive)
        return look(room);
    if (!room->drive->found)
        return;
    if (!room->sharing.isEmpty())
        return settleSharing(room);
    // Nothing lies among Minecraft's worlds any more, so nobody plays it. What was put away goes where it belongs.
    if (room->drive->lost && !m_unknownOpen.contains(room->instanceId)) {
        if (room->open || room->starting)
            return;
        if (room->over)
            return ownEvening(room, {});
        if (!room->drive->waiting.isEmpty()) {
            if (room->question.isEmpty())
                sendEvening(room);
            return;
        }
    }
    if (!room->drive->readable || room->drive->where == KeptWorld::Where::Unclear) {
        // Another program may have the note open. Nothing is done until it can be read.
        room->looking = true;
        room->notBefore = nowMs() + 60'000;
        return settleSoon();
    }
    if (room->drive->taken) {
        settleTaken(room);
        return;
    }
    settleFree(room);
}

// A world of the player's own on its way to being a shared one: copied already, and the service has to hear of it.
void Keeper::settleSharing(const RoomPtr& room)
{
    using Source = KeptWorld::Source;
    const Drive& drive = *room->drive;
    if (drive.source == Source::Unclear)
        return later(room, QCoreApplication::translate("WorldKeep", "The folder of this world isn't where Portal left it."), 60);
    // Put away already, and the service has it: only the note about it is behind.
    if (drive.source == Source::Begun && room->seen)
        return beginShared(room, drive.evening ? drive.evening->mark : QByteArray());
    // Whatever gets that name later is another world, so nothing waits for it.
    if (drive.source == Source::Gone || drive.source == Source::Other) {
        room->calledOff = true;
        room->why = tr("The world isn't where it was any more, so it wasn't shared.");
        write(room);
        return callOff(room);
    }
    if (!drive.evening)
        return later(room, QCoreApplication::translate("WorldKeep", "The first copy of the world isn't complete."), 60);
    if (!m_host->online() || !m_available) {
        // Also instead of what was in the way before.
        if (const QString waits = tr("Portal can't be reached right now. This world is shared as soon as it can."); room->problem != waits) {
            room->problem = waits;
            touched();
        }
        return;
    }
    const auto first = drive.evening;
    room->busy = true;
    room->toldService = true;
    say({ { QStringLiteral("t"), QStringLiteral("keep.start") },
          { QStringLiteral("world"), room->id },
          { QStringLiteral("name"), room->told.value(QStringLiteral("name")) },
          { QStringLiteral("game"), m_host->gameOf(room->instanceId).json() },
          { QStringLiteral("mark"), word(first->mark) },
          { QStringLiteral("bytes"), static_cast<double>(first->list.bytes()) } },
        [this, room, mark = first->mark](const Reply& reply) {
            room->busy = false;
            if (m_rooms.value(room->id) != room)
                return;
            settleSoon();
            // Not wanted any more: if the service has it now, it hears that next.
            if (room->calledOff)
                return;
            if (!reply.ok) {
                if (passing(reply))
                    return later(room, tr("Portal can't be reached right now. This world is shared as soon as it can."), reply.retryAfter);
                // Nothing happened to the world: it is where it always was.
                room->calledOff = true;
                room->toldService = false;
                room->why = reply.message.isEmpty() ? tr("Portal can't be reached right now.") : reply.message;
                write(room);
                return;
            }
            take(reply.body.value(QStringLiteral("world")).toObject());
            room->madeHere = mark;
            beginShared(room, mark);
        });
}

void Keeper::beginShared(const RoomPtr& room, const QByteArray& mark)
{
    work(
        room, WorldHere::Doing::Saving,
        [open = opener(room), folder = room->sharing, mark] {
            const auto kept = open();
            return kept ? kept->begin(kept->worlds() + QLatin1Char('/') + folder, mark).problem : tr("The instance isn't there any more.");
        },
        [this, room](const QString& problem) {
            if (!problem.isEmpty())
                return later(room, problem);
            room->problem.clear();
            room->failures = 0;
            room->looking = true;
            // Called off too late to stop it: the world itself goes back to where it was.
            if (room->calledOff)
                return;
            room->sharing.clear();
            write(room);
            tellShared(room, {});
        });
}

// First the service forgets it, so that nobody waits for it. Then what is here of it goes, unless it is all there is.
void Keeper::callOff(const RoomPtr& room)
{
    if (!room->over && room->toldService) {
        if (!m_host->online() || !m_available)
            return;
        room->busy = true;
        say({ { QStringLiteral("t"), QStringLiteral("keep.end") }, { QStringLiteral("world"), room->id } }, [this, room](const Reply& reply) {
            room->busy = false;
            if (m_rooms.value(room->id) != room)
                return;
            settleSoon();
            // It may never have heard of the world, which is as good.
            if (!reply.ok && reply.error != QLatin1String("no_world"))
                return later(room, passing(reply) ? QString() : reply.message, reply.retryAfter);
            room->toldService = false;
        });
        return;
    }
    room->over = true;
    // What is cleared away now isn't called off as well.
    room->halt = std::make_shared<std::atomic_bool>(false);
    if (room->sharing.isEmpty()) {
        room->calledOff = false;
        write(room);
        return keepAsOwn(room->id);
    }
    const QString name = room->told.value(QStringLiteral("name")).toString();
    work(
        room, WorldHere::Doing::Saving,
        [open = opener(room), note = noteOf(room->id), folder = room->sharing, name = name.isEmpty() ? tr("World") : name, look = watch(room)] {
            const auto kept = open();
            if (kept)
                return kept->callOff(folder, name, look);
            // With that note the world itself was put away in there, and nothing else says where it is.
            return QFileInfo::exists(note) ? KeptWorld::CalledOff{ tr("The instance isn't there any more.") } : KeptWorld::CalledOff{};
        },
        [this, room](const KeptWorld::CalledOff& done) {
            if (!done.problem.isEmpty())
                return later(room, done.problem);
            const QString why = done.kept ? tr("The world isn't where it was any more, so it wasn't shared. The copy Portal had made of it is among your worlds now.") : room->why;
            room->calledOff = false;
            room->sharing.clear();
            room->problem.clear();
            write(room);
            if (!why.isEmpty())
                tellShared(room, why);
            remove(room);
        });
}

void Keeper::tellShared(const RoomPtr& room, const QString& problem)
{
    if (const Told told = std::exchange(room->sharedTold, {}))
        told(problem);
    else
        emit news(problem.isEmpty() ? QStringLiteral("shared") : QStringLiteral("notShared"), room->id, problem);
}

// Those who were chosen when it was shared are asked now, one after the other. Portal may have been closed since.
void Keeper::letIn(const RoomPtr& room)
{
    if (room->chosen.isEmpty() || room->letting || !room->sharing.isEmpty() || room->calledOff || room->leaving || room->over || !m_host->online() || !room->fresh)
        return;
    if (const qint64 wait = room->letFrom - nowMs(); wait > 0)
        return settleIn(wait);
    const QString who = room->chosen.firstKey();
    room->letting = true;
    say({ { QStringLiteral("t"), QStringLiteral("keep.let") },
          { QStringLiteral("world"), room->id },
          { QStringLiteral("who"), who },
          { QStringLiteral("may"), room->chosen.first() ? QStringLiteral("carry") : QStringLiteral("play") } },
        [this, room, who](const Reply& reply) {
            room->letting = false;
            if (m_rooms.value(room->id) != room)
                return;
            settleSoon();
            if (!reply.ok && passing(reply)) {
                room->letFrom = nowMs() + std::max(5, reply.retryAfter) * 1000LL;
                return;
            }
            // Only now: whoever wasn't answered for is asked again after a restart.
            if (room->chosen.remove(who) > 0)
                write(room);
            if (!reply.ok)
                emit news(QStringLiteral("notLet"), room->id, reply.message);
        });
}

std::function<std::unique_ptr<KeptWorld>()> Keeper::opener(const RoomPtr& room) const
{
    return [all = m_host->instances(), id = room->id, instance = room->instanceId, key = room->key, note = noteOf(room->id)]() -> std::unique_ptr<KeptWorld> {
        const auto at = locate(all, instance, key, id);
        return at ? std::make_unique<KeptWorld>(note, homeIn(at->root, id), at->game + QStringLiteral("/saves")) : nullptr;
    };
}

void Keeper::look(const RoomPtr& room)
{
    const QByteArray wanted = room->seen && room->seen->save ? room->seen->save->mark : QByteArray();
    const int number = room->seen && room->seen->save ? room->seen->save->number : 1 << 30;
    // Looking is no news for the card.
    const auto doing = room->doing;
    work(
        room, doing,
        [all = m_host->instances(), id = room->id, instance = room->instanceId, key = room->key, open = opener(room), wanted, number, aside = room->aside, folder = room->sharing] {
            const bool sharing = !folder.isEmpty();
            Drive out;
            const auto at = locate(all, instance, key, id);
            const auto kept = open();
            if (!at || !kept)
                return out;
            out.found = true;
            out.instanceId = at->id;
            out.readable = kept->readable();
            out.where = kept->where();
            out.taken = kept->taken();
            out.folder = kept->playing();
            out.folders = kept->folders();
            out.waiting = kept->waiting();
            if (out.taken)
                out.untouched = kept->untouched();
            out.lost = kept->lost();
            if (sharing)
                out.source = kept->source(folder);
            QList<int> closed;
            const auto saves = kept->all(&closed);
            for (const int one : std::as_const(closed))
                out.closed = std::max(out.closed, one);
            for (const WorldKeep::Kept& one : saves) {
                out.marks.append(one.mark);
                out.numbers.insert(one.mark, one.list.number);
                if (sharing ? !out.evening : !out.waiting.isEmpty() && one.mark == out.waiting.constLast())
                    out.evening = std::make_shared<WorldKeep::Kept>(one);
                // The one the service means; until it is here, the newest before it.
                if (!out.waiting.contains(one.mark) && !sharing && (one.mark == wanted || (one.list.number <= number && !out.newest && !aside.contains(one.mark))))
                    out.newest = std::make_shared<WorldKeep::Kept>(one);
            }
            out.unread = out.marks.isEmpty() && kept->unread();
            if (const auto& has = out.newest ? out.newest : out.evening) {
                const QString picture = has->world() + QStringLiteral("/icon.png");
                if (QFileInfo::exists(picture))
                    out.picture = picture;
            }
            return out;
        },
        [this, room](const Drive& drive) {
            room->drive = drive;
            // The game is gone, and nothing of this one is out: that was all there was to know about it.
            if (!room->looking && !drive.taken)
                room->stopped = false;
            if (drive.found)
                room->instanceId = drive.instanceId;
            // Whether friends may come in can hang on what was found.
            if (room->open)
                emit openChanged(room->instanceId);
        });
}

bool Keeper::settleTaken(const RoomPtr& room)
{
    const Drive& drive = *room->drive;
    const KeptWorld::Taken taken = *drive.taken;
    if (room->open || room->starting) {
        if (!m_host->online() || !room->fresh || room->saidHere || room->over)
            return true;
        if (taken.alone) {
            takeAfterAll(room);
            return true;
        }
        // The line is new: the service hears that this PC still has it, before friends are let in.
        room->busy = true;
        say({ { QStringLiteral("t"), QStringLiteral("keep.here") }, { QStringLiteral("world"), room->id }, { QStringLiteral("random"), word(taken.random) } },
            [this, room](const Reply& reply) {
                room->busy = false;
                if (!reply.ok && passing(reply))
                    return later(room, {}, reply.retryAfter);
                // Not theirs any more: they play on, nobody comes in, and it becomes a world of their own at the end.
                if (!reply.ok)
                    room->problem = tr("Your friends continued without this session. When you leave, it's saved as a separate world.");
                room->saidHere = true;
                emit openChanged(room->instanceId);
                touched();
                settleSoon();
            });
        return true;
    }
    if (!room->question.isEmpty() && !room->over)
        return true;
    // A world is open there, and it may be this one: nothing of it is moved before that is known.
    if (m_unknownOpen.contains(room->instanceId))
        return true;
    if (room->over) {
        // Never opened: there is no evening in it, so it goes back beside the others.
        if (drive.untouched)
            putAway(room);
        else
            // Also when the game never had it: then nobody played in it, and only the note about it goes.
            ownEvening(room, {});
        return true;
    }
    if (drive.where == KeptWorld::Where::Home && drive.waiting.isEmpty()) {
        // Interrupted before the game had it.
        if (!taken.alone)
            room->asking = taken.random;
        write(room);
        work(
            room, WorldHere::Doing::Checking,
            [open = opener(room)] {
                const auto kept = open();
                return kept && kept->forgetTaking();
            },
            [this, room](bool ok) {
                if (!ok)
                    return later(room, tr("Portal can't save its data about this world."));
                room->looking = true;
            });
        return true;
    }
    if (drive.where == KeptWorld::Where::WithGame && (drive.waiting.isEmpty() || room->clean || room->stopped)) {
        putAway(room);
        return true;
    }
    sendEvening(room);
    return true;
}

// The game has closed it: this evening is kept beside the others.
void Keeper::putAway(const RoomPtr& room)
{
    const auto all = m_host->instances();
    const auto at = std::find_if(all.cbegin(), all.cend(), [&](const KeeperHost::Instance& one) { return one.id == room->instanceId; });
    if (at == all.cend())
        return;
    // Of an old Minecraft it can't be seen when it is done with a world, only when it is gone.
    if (at->running && room->seen && !showsLock(room->seen->game.minecraft))
        return;
    const bool watched = room->clean || room->stopped;
    struct Out {
        QString problem;
        bool nothing = false;
        bool unwell = false;
        QByteArray mark;
        QStringList damage;
    };
    SaveList about;
    about.world = room->id;
    room->crashed = room->crashed && !room->clean;
    work(
        room, WorldHere::Doing::Saving,
        [open = opener(room), about, needs = m_host->needsOf(room->instanceId), look = watch(room), watched, crashed = room->crashed, game = at->game,
         folder = room->drive->folder, shows = !room->seen || showsLock(room->seen->game.minecraft)]() mutable {
            Out out;
            const auto kept = open();
            if (!kept) {
                out.problem = tr("The instance isn't there any more.");
                return out;
            }
            // Minecraft is still writing when it says that the world was left.
            for (int i = 0; i < 240 && WorldSpace::lockOf(folder) == WorldSpace::Lock::Held && !look.stopped(); i++)
                QThread::msleep(250);
            if (kept->untouched()) {
                out.nothing = true;
                out.problem = kept->putBack();
                return out;
            }
            const bool well = watched || endedWell(game, folder);
            // Portal was closed meanwhile, and this Minecraft shows nobody that it has a world open. It writes every few seconds.
            const QFileInfo written(folder + QStringLiteral("/level.dat"));
            if (!shows && !well && written.exists() && written.lastModified().secsTo(QDateTime::currentDateTime()) < 120) {
                out.problem = tr("Minecraft may still have this world open. Portal looks again in a moment.");
                return out;
            }
            out.unwell = crashed || !well;
            about.game = writeNeeds(needs());
            const auto made = kept->close(about, out.unwell || !watched, look);
            if (!made) {
                out.problem = made.error();
                return out;
            }
            out.mark = made->save.mark;
            out.damage = made->damage;
            return out;
        },
        [this, room, random = room->drive->taken->random, alone = room->drive->taken->alone](const Out& out) {
            if (!out.problem.isEmpty() || (!out.nothing && out.mark.isEmpty())) {
                room->looking = true;
                if (!room->open)
                    later(room, out.problem);
                return;
            }
            room->clean = room->stopped = false;
            room->problem.clear();
            room->failures = 0;
            room->looking = true;
            if (out.nothing) {
                if (!alone)
                    room->asking = random;
                write(room);
                return;
            }
            // Also when the game died while this was going on.
            if (out.unwell || !out.damage.isEmpty() || std::exchange(room->crashed, false)) {
                room->question = out.mark;
                room->damage = out.damage;
                write(room);
                emit news(QStringLiteral("question"), room->id, {});
            }
        });
}

// The evening is complete here. The service says whether it is the next one.
void Keeper::sendEvening(const RoomPtr& room)
{
    if (!m_host->online() || !room->fresh || !room->drive->evening)
        return;
    const KeptWorld::Taken taken = *room->drive->taken;
    if (taken.alone)
        return takeAfterAll(room);
    const auto evening = room->drive->evening;
    room->busy = true;
    room->doing = WorldHere::Doing::Saving;
    say({ { QStringLiteral("t"), QStringLiteral("keep.back") },
          { QStringLiteral("world"), room->id },
          { QStringLiteral("random"), word(taken.random) },
          { QStringLiteral("mark"), word(evening->mark) },
          { QStringLiteral("before"), word(evening->list.before) },
          { QStringLiteral("number"), evening->list.number },
          { QStringLiteral("bytes"), static_cast<double>(evening->list.bytes()) },
          { QStringLiteral("game"), m_host->gameOf(room->instanceId).json() } },
        [this, room, mark = evening->mark](const Reply& reply) {
            room->busy = false;
            room->doing = WorldHere::Doing::Nothing;
            if (m_rooms.value(room->id) != room)
                return;
            settleSoon();
            if (!reply.ok) {
                if (passing(reply))
                    return later(room, {}, reply.retryAfter);
                if (reply.error == QLatin1String("over") || reply.error == QLatin1String("not_next"))
                    return ownEvening(room, tr("Your friends continued without this session."));
                if (reply.error == QLatin1String("no_world"))
                    return gone(room->id, QStringLiteral("removed"));
                return later(room, reply.message);
            }
            work(
                room, WorldHere::Doing::Saving,
                [open = opener(room), mark] {
                    const auto kept = open();
                    return kept ? kept->accepted(mark) : KeptWorld::PutAway{ tr("The instance isn't there any more."), false };
                },
                [this, room, mark](const KeptWorld::PutAway& done) {
                    room->looking = true;
                    if (!done.problem.isEmpty())
                        return later(room, done.problem);
                    // The others asked for it the moment the service had it, when it was still being put away here and nobody
                    // could be given it. So they hear that it can be had now.
                    room->saidHave.clear();
                    room->madeHere = mark;
                    write(room);
                    room->problem.clear();
                    room->failures = 0;
                    // Opened again meanwhile: the service hears that it is out once more.
                    room->saidHere = false;
                });
        });
}

// It can't be part of the shared world any more, or shall not be. It stays, as a world of the player's own.
void Keeper::ownEvening(const RoomPtr& room, const QString& why)
{
    const QString name = ownName(room->seen ? room->seen->name : tr("World"), nowMs());
    work(
        room, WorldHere::Doing::Saving,
        [open = opener(room), name] {
            const auto kept = open();
            return kept ? kept->giveUp(name) : KeptWorld::GivenUp{ tr("The instance isn't there any more.") };
        },
        [this, room, name, why](const KeptWorld::GivenUp& done) {
            room->looking = true;
            if (!done.problem.isEmpty())
                return later(room, done.problem);
            room->question.clear();
            room->damage.clear();
            room->problem = done.unreadable ? tr("This session couldn't be saved. Its folder is gone, and Portal's copy of it can't be read.") : why;
            room->failures = 0;
            write(room);
            if (done.unreadable)
                emit news(QStringLiteral("problem"), room->id, room->problem);
            else if (done.own)
                emit news(QStringLiteral("own"), room->id, name);
        });
}

// The owner began without the service. If nobody was faster, it is this PC's turn after all.
void Keeper::takeAfterAll(const RoomPtr& room)
{
    const KeptWorld::Taken taken = *room->drive->taken;
    const auto late = [this, room] {
        room->saidHere = true;
        if (room->open || room->starting)
            room->problem = tr("Someone else played this world too. When you leave, this session is saved as a separate world.");
        else
            ownEvening(room, tr("Someone else played this world while Portal couldn't be reached."));
        touched();
    };
    // Out to this very PC, the service heard it the last time and only its answer got lost.
    const std::optional<SharedWorld::Out> out = room->seen ? room->seen->out : std::nullopt;
    const bool here = out && out->id == m_account && out->device == m_host->device();
    if (!room->seen || !room->seen->save || (out && !here) || room->seen->save->mark != taken.from)
        return late();
    // It gives the turn once more only to who asks with the same number.
    if (room->asking.isEmpty()) {
        room->asking = freshRandom();
        write(room);
    }
    const QByteArray random = room->asking;
    room->busy = true;
    say({ { QStringLiteral("t"), QStringLiteral("keep.take") },
          { QStringLiteral("world"), room->id },
          { QStringLiteral("random"), word(random) },
          { QStringLiteral("turn"), room->seen->turn },
          { QStringLiteral("mark"), word(taken.from) } },
        [this, room, random, late](const Reply& reply) {
            room->busy = false;
            if (m_rooms.value(room->id) != room)
                return;
            settleSoon();
            if (!reply.ok && passing(reply))
                return later(room, {}, reply.retryAfter);
            if (!reply.ok) {
                room->asking.clear();
                write(room);
                return late();
            }
            work(
                room, WorldHere::Doing::Checking,
                [open = opener(room), random, turn = reply.body.value(QStringLiteral("turn")).toInt()] {
                    const auto kept = open();
                    return kept && kept->nowTaken(turn, random);
                },
                [this, room](bool ok) {
                    room->looking = true;
                    if (!ok)
                        return later(room, tr("Portal can't save its data about this world."));
                    room->asking.clear();
                    room->problem.clear();
                    room->saidHere = true;
                    write(room);
                    emit openChanged(room->instanceId);
                });
        });
}

void Keeper::settleFree(const RoomPtr& room)
{
    if (room->over || !room->seen)
        return;
    // Nothing was played, or it was put back as it was: the turn is given back.
    if (!room->asking.isEmpty()) {
        if (m_host->online() && room->fresh)
            giveBack(room, room->asking);
        return;
    }
    if (!room->question.isEmpty()) {
        room->question.clear();
        room->damage.clear();
        write(room);
    }
    const SharedWorld& world = *room->seen;
    const auto newest = room->drive->newest;
    const bool complete = newest && world.save && newest->mark == world.save->mark;
    const bool online = m_host->online() && room->fresh;

    if (room->wish == Wish::Unseen && !online && newest && world.mine()) {
        room->wish = Wish::None;
        return openIt(room, { 0, freshRandom(), newest->mark, newest->list.number, true });
    }
    if (room->wish != Wish::None && online) {
        if (hereOf(*room).driveless && !world.mine()) {
            room->wish = Wish::None;
            emit news(QStringLiteral("connect"), room->id, {});
            touched();
        } else if (world.out) {
            room->wish = Wish::None;
            emit news(QStringLiteral("taken"), room->id, world.out->name);
        } else if (complete && world.carries()) {
            return takeOut(room);
        } else {
            room->wish = Wish::None;
            room->problem = tr("The latest save of this world isn't on this PC yet.");
            touched();
        }
    } else if (room->wish != Wish::None) {
        // The line is new, and what the service says is on its way. After a while nobody expects a game to open any more.
        if (const qint64 left = room->wishedAt + kWishHolds - nowMs(); m_host->online() && m_available && left > 0)
            return settleIn(left);
        if (m_host->online() && m_available)
            room->problem = tr("Portal didn't answer in time. Try again in a moment.");
        room->wish = Wish::None;
        touched();
    }
    if (!online || !world.carries() || !world.save)
        return;
    if (complete && room->sinceMark != newest->mark) {
        room->sinceMark = newest->mark;
        room->completeSince = nowMs();
    }
    settleKey(room, complete);
    if (!complete)
        return want(room);
    if (!room->arrivedFrom.isEmpty() && room->arrivedFrom == newest->mark) {
        room->arrivedFrom.clear();
        emit news(QStringLiteral("arrived"), room->id, world.save->byName);
    }
    // The friend they were with had to go, and what they built together is here.
    if (!world.out && room->offered != newest->mark && room->wasWith > nowMs() - kHandOnFor && world.save->by != m_account) {
        room->offered = newest->mark;
        emit news(QStringLiteral("handOn"), room->id, room->wasWithName);
    }
    if (room->saidHave != newest->mark)
        return sayHave(room);
    settleShelf(room);
    if (room->tidied != newest->mark && room->giving.isEmpty() && !room->getting)
        tidy(room);
}

void Keeper::giveBack(const RoomPtr& room, const QByteArray& random)
{
    room->busy = true;
    say({ { QStringLiteral("t"), QStringLiteral("keep.leave") }, { QStringLiteral("world"), room->id }, { QStringLiteral("random"), word(random) } },
        [this, room, random](const Reply& reply) {
            room->busy = false;
            if (m_rooms.value(room->id) != room)
                return;
            settleSoon();
            if (!reply.ok && passing(reply))
                return later(room, room->problem, reply.retryAfter);
            if (room->asking == random)
                room->asking.clear();
            write(room);
            touched();
        });
}

// Compared, taken out, opened: in this order, and each only when the one before went well.
void Keeper::takeOut(const RoomPtr& room)
{
    const auto newest = room->drive->newest;
    const Wish wish = std::exchange(room->wish, Wish::None);
    const auto ask = [this, room, newest, wish] {
        const QByteArray random = freshRandom();
        room->asking = random;
        room->problem.clear();
        room->busy = true;
        room->doing = WorldHere::Doing::Starting;
        write(room);
        touched();
        say({ { QStringLiteral("t"), QStringLiteral("keep.take") },
              { QStringLiteral("world"), room->id },
              { QStringLiteral("random"), word(random) },
              { QStringLiteral("turn"), room->seen->turn },
              { QStringLiteral("mark"), word(newest->mark) } },
            [this, room, random, newest, wish](const Reply& reply) {
                room->busy = false;
                room->doing = WorldHere::Doing::Nothing;
                if (m_rooms.value(room->id) != room)
                    return;
                settleSoon();
                touched();
                if (reply.ok) {
                    const KeptWorld::Taken taken{ reply.body.value(QStringLiteral("turn")).toInt(), random, newest->mark, newest->list.number, false };
                    return wish == Wish::Back ? doGoBack(room, taken) : openIt(room, taken);
                }
                if (passing(reply)) {
                    // It may have been heard. The next thing said is that it was for nothing.
                    room->problem = tr("Portal didn't answer in time. Try again in a moment.");
                    emit news(QStringLiteral("problem"), room->id, room->problem);
                    return;
                }
                room->asking.clear();
                write(room);
                if (reply.error == QLatin1String("out"))
                    emit news(QStringLiteral("taken"), room->id, reply.body.value(QStringLiteral("name")).toString());
                else if (reply.error == QLatin1String("no_world"))
                    gone(room->id, QStringLiteral("removed"));
                else
                    room->problem = reply.message;
            });
    };
    if (wish == Wish::Back || std::exchange(room->other, false))
        return ask();
    struct Compared {
        std::optional<WorldNeeds> needs;
        bool same = false;
        bool rulesOnly = false;
    };
    work(
        room, WorldHere::Doing::Starting,
        [needs = m_host->needsOf(room->instanceId), game = newest->list.game] {
            Compared out;
            out.needs = readNeeds(game);
            // A world from before Portal wrote it down, or with more mods than it can: its owner knows.
            if (!out.needs)
                return out;
            const WorldNeeds here = needs();
            const ModsApart apart = compareMods(out.needs->mods.mods, here.mods.mods);
            const bool mods = out.needs->mods.minecraft == here.mods.minecraft && out.needs->mods.loader == here.mods.loader
                              && out.needs->mods.loaderVersion == here.mods.loaderVersion && apart.same();
            out.same = mods && out.needs->rules == here.rules;
            out.rulesOnly = mods && !out.same;
            return out;
        },
        [this, room, ask](const Compared& compared) {
            if (compared.same)
                return ask();
            emit differs(room->id, compared.needs.value_or(WorldNeeds{}), compared.rulesOnly);
        });
}

void Keeper::openIt(const RoomPtr& room, const KeptWorld::Taken& taken)
{
    room->starting = true;
    room->open = room->crashed = room->clean = room->stopped = false;
    work(
        room, WorldHere::Doing::Starting,
        [open = opener(room), taken, account = m_account, name = room->seen->name, look = watch(room)] {
            const auto kept = open();
            if (!kept) {
                KeptWorld::Opened out;
                out.problem = tr("The instance isn't there any more.");
                return out;
            }
            return kept->open(taken, account, name, look);
        },
        [this, room, taken](const KeptWorld::Opened& opened) {
            room->looking = true;
            if (!opened.ok()) {
                // Looked at again, it goes back as if nobody had pressed Play.
                room->starting = false;
                switch (opened.host) {
                    case WorldKeep::HostTrouble::OtherVersion:
                        room->problem = tr("Your inventory in this world is from another Minecraft version. Join once while someone else hosts it to update it.");
                        break;
                    case WorldKeep::HostTrouble::Unreadable:
                        room->problem = tr("Portal can't read who hosted this world last, so it wasn't opened. Opening it could have given players each other's items.");
                        break;
                    case WorldKeep::HostTrouble::CannotWrite:
                        room->problem = tr("Portal can't write into the folder of this world.");
                        break;
                    case WorldKeep::HostTrouble::None:
                        room->problem = opened.problem;
                }
                emit news(QStringLiteral("problem"), room->id, room->problem);
                return;
            }
            // Its number is in the note on the drive now.
            room->asking.clear();
            room->saidHere = !taken.alone;
            write(room);
            // The folder is looked up again, as it can have another name than the world.
            work(
                room, WorldHere::Doing::Starting,
                [open = opener(room)] {
                    const auto kept = open();
                    return kept ? kept->playing() : QString();
                },
                [this, room, random = taken.random](const QString& folder) {
                    const auto all = m_host->instances();
                    const auto at = std::find_if(all.cbegin(), all.cend(), [&](const KeeperHost::Instance& one) { return one.id == room->instanceId; });
                    emit start(room->id, room->instanceId, QFileInfo(folder).fileName(), at != all.cend() && at->running);
                    QTimer::singleShot(kStartWait, this, [this, room, random] {
                        // While it isn't seen which world is open, it may be this one.
                        if (room->starting && !room->open && !m_unknownOpen.contains(room->instanceId) && room->drive && room->drive->taken && room->drive->taken->random == random) {
                            room->starting = false;
                            settleSoon();
                        }
                    });
                });
        });
}

void Keeper::doGoBack(const RoomPtr& room, const KeptWorld::Taken& taken)
{
    SaveList about;
    about.world = room->id;
    work(
        room, WorldHere::Doing::Saving,
        [open = opener(room), taken, to = room->back, about, look = watch(room)]() mutable {
            const auto kept = open();
            const auto save = kept ? kept->save(to) : std::nullopt;
            if (!save)
                return tr("That save of the world isn't on this PC.");
            about.game = save->list.game;
            const auto made = kept->goBack(taken, *save, about, look);
            return made ? QString() : made.error();
        },
        [this, room](const QString& problem) {
            room->looking = true;
            if (problem.isEmpty())
                room->asking.clear();
            else
                room->problem = problem;
            write(room);
        });
}

// What is not needed any more goes, and what left the line becomes a world of its own.
void Keeper::tidy(const RoomPtr& room)
{
    const QByteArray newest = room->drive->newest->mark;
    room->tidied = newest;
    if (room->drive->marks.size() < 2)
        return;
    room->busy = true;
    say({ { QStringLiteral("t"), QStringLiteral("keep.line") }, { QStringLiteral("world"), room->id } }, [this, room](const Reply& reply) {
        room->busy = false;
        if (m_rooms.value(room->id) != room || !reply.ok)
            return settleSoon();
        QSet<QByteArray> line;
        int first = 1 << 30;
        for (const auto& value : reply.body.value(QStringLiteral("line")).toArray()) {
            const QByteArray mark = unword(value.toObject().value(QStringLiteral("mark")));
            if (mark.size() == WorldKeep::kMark)
                line.insert(mark);
            first = std::min(first, value.toObject().value(QStringLiteral("number")).toInt());
        }
        QSet<QByteArray> aside;
        for (const auto& value : reply.body.value(QStringLiteral("aside")).toArray())
            aside.insert(unword(value.toObject().value(QStringLiteral("mark"))));
        struct Out {
            QStringList own;
            QList<QByteArray> aside;
        };
        work(
            room, WorldHere::Doing::Nothing,
            [open = opener(room), line, first, aside, was = room->aside, name = room->seen ? room->seen->name : tr("World")] {
                Out out;
                out.aside = was;
                const auto kept = open();
                if (!kept)
                    return out;
                out.aside.clear();
                const KeptWorld::Tidied tidied = kept->tidy(line);
                for (const WorldKeep::Kept& one : tidied.strangers) {
                    // Older than the service remembers: it can't be told, so it stays.
                    if (one.list.number < first && !aside.contains(one.mark) && !was.contains(one.mark))
                        continue;
                    if (was.contains(one.mark)) {
                        // They have a world of their own from it. The save stays for as long as it can be put back.
                        if (aside.contains(one.mark))
                            out.aside.append(one.mark);
                        else
                            kept->drop(one);
                        continue;
                    }
                    const QString title = ownName(name, QFileInfo(one.folder).lastModified().toMSecsSinceEpoch());
                    if (kept->asOwnWorld(one, title)) {
                        if (aside.contains(one.mark))
                            out.aside.append(one.mark);
                        else
                            kept->drop(one);
                        out.own.append(title);
                    }
                }
                return out;
            },
            [this, room](const Out& out) {
                room->looking = true;
                if (std::exchange(room->aside, out.aside) != out.aside)
                    write(room);
                for (const QString& name : out.own)
                    emit news(QStringLiteral("own"), room->id, name);
            });
    });
}

// ---------------------------------------------------------------------------
// From PC to PC

void Keeper::sayHave(const RoomPtr& room)
{
    const QByteArray mark = room->drive->newest->mark;
    room->saidHave = mark;
    say({ { QStringLiteral("t"), QStringLiteral("keep.have") }, { QStringLiteral("world"), room->id }, { QStringLiteral("mark"), word(mark) } }, [this, room](const Reply& reply) {
        if (!reply.ok && passing(reply))
            room->saidHave.clear();
        settleSoon();
    });
}

void Keeper::want(const RoomPtr& room)
{
    while (!room->getting && !room->busy && !room->offers.isEmpty()) {
        const auto [who, line] = room->offers.takeFirst();
        call(room, who, line);
    }
    if (room->getting || room->busy || room->fetching)
        return;
    const QByteArray mark = room->seen->save->mark;
    if (room->saidWant != mark) {
        room->saidWant = mark;
        room->wantedAt = nowMs();
        say({ { QStringLiteral("t"), QStringLiteral("keep.want") }, { QStringLiteral("world"), room->id } }, [this, room, mark](const Reply& reply) {
            // Their PCs would see who asks. So nobody was asked.
            if (reply.ok && room->saidWant == mark) {
                room->unasked = reply.body.value(QStringLiteral("hidden")).toBool();
                touched();
            }
            settleSoon();
        });
    }
    if (!m_shelf || !room->seen->placed || room->lost == mark || !rightKey(*room))
        return;
    const qint64 from = std::max(room->fetchFrom, room->unasked ? 0 : room->wantedAt + kFriendsFirst);
    if (from > nowMs())
        return settleIn(from - nowMs());
    fetch(room);
}

// ---------------------------------------------------------------------------
// By way of Google Drive

bool Keeper::rightKey(const Room& room) const
{
    if (!m_shelf || !room.seen || room.seen->print.isEmpty())
        return false;
    const QByteArray key = m_shelf->key(room.id);
    return !key.isEmpty() && WorldKeep::printOf(key) == room.seen->print;
}

void Keeper::sayKey(const RoomPtr& room, const QByteArray& instead)
{
    QByteArray key = instead.isEmpty() ? m_shelf->key(room->id) : QByteArray();
    if (key.isEmpty())
        key = WorldKeep::freshKey();
    // Written down before anybody hears of it: a world sealed with a key nobody has is no use.
    m_shelf->setKey(room->id, key);
    room->keying = true;
    QJsonObject message{ { QStringLiteral("t"), QStringLiteral("keep.key") }, { QStringLiteral("world"), room->id }, { QStringLiteral("print"), word(WorldKeep::printOf(key)) } };
    if (!instead.isEmpty())
        message.insert(QStringLiteral("instead"), word(instead));
    say(message, [this, room](const Reply& reply) {
        room->keying = false;
        // Which one counts comes with the world itself. When another PC of theirs was first, this one is replaced by it.
        if (reply.ok) {
            const QByteArray print = unword(reply.body.value(QStringLiteral("print")));
            if (room->seen && print.size() == WorldKeep::kMark)
                room->seen->print = print;
            room->keyless = 0;
            room->saidHave.clear();
            write(room);
            settleSoon();
        } else {
            QTimer::singleShot(std::max(60, reply.retryAfter) * 1000, this, &Keeper::settleSoon);
        }
    });
}

// Everybody who carries the world on has its key, so that they can read what lies in a friend's Drive.
void Keeper::settleKey(const RoomPtr& room, bool complete)
{
    if (!m_shelf || !m_shelf->ready() || room->keying || rightKey(*room))
        return;
    const QByteArray print = room->seen->print;
    const bool mine = room->seen->mine();
    if (print.isEmpty()) {
        if (mine && m_drive->connected() && !m_leavingDrive)
            sayKey(room, {});
        return;
    }
    if (m_drive->connected() && !room->lookedForKey) {
        // Another PC of theirs may have put it there.
        room->keying = room->lookedForKey = true;
        m_shelf->lookForKey(room->id, print, [this, room, mine](Shelf::Found found) {
            room->keying = false;
            if (m_rooms.value(room->id) != room)
                return;
            if (found == Shelf::Found::Later) {
                QTimer::singleShot(60'000, this, [this, room] {
                    room->lookedForKey = false;
                    settleSoon();
                });
            } else if (found == Shelf::Found::No && mine && room->keyless == 0) {
                room->keyless = nowMs();
                write(room);
            }
            settleSoon();
        });
        return;
    }
    if (mine && m_drive->connected() && room->keyless > 0 && nowMs() - room->keyless > kKeyless)
        return sayKey(room, print);
    // With the save comes the key. When that is here already, it is asked for alone.
    if (complete && !std::exchange(room->saidWantKey, true))
        say({ { QStringLiteral("t"), QStringLiteral("keep.want") }, { QStringLiteral("world"), room->id }, { QStringLiteral("key"), true } });
}

// The newest save, complete here, also lies where the others can have it without this PC.
void Keeper::settleShelf(const RoomPtr& room)
{
    if (!m_shelf || m_leavingDrive || !m_shelf->ready() || !m_drive->connected() || !rightKey(*room))
        return;
    const SharedWorld& world = *room->seen;
    const auto newest = room->drive->newest;
    const QStringList people = carriersOf(world);
    const Shelf::Job job{ room->id, world.name, *newest, people };
    if (m_shelf->holds(room->id, newest->mark, people)) {
        m_shelf->put(job);
        if (m_shelf->knows(room->id, newest->mark) || room->placing)
            return;
        if (room->placeFrom > nowMs())
            return settleIn(room->placeFrom - nowMs());
        room->placing = true;
        say({ { QStringLiteral("t"), QStringLiteral("keep.put") },
              { QStringLiteral("world"), room->id },
              { QStringLiteral("mark"), word(newest->mark) },
              { QStringLiteral("place"), m_shelf->placeOf(room->id, newest->mark) },
              { QStringLiteral("print"), word(world.print) } },
            [this, room, mark = newest->mark](const Reply& reply) {
                room->placing = false;
                if (reply.ok)
                    m_shelf->told(room->id, mark);
                else
                    room->placeFrom = nowMs() + std::max(60, reply.retryAfter) * 1000LL;
                touched();
                settleSoon();
            });
        return;
    }
    // One of this save is there, and somebody who knows where isn't in the world any more: that can't wait.
    if (!m_shelf->covers(room->id, newest->mark) && room->madeHere != newest->mark) {
        if (!world.mine() && world.placed)
            return;
        const qint64 wait = room->completeSince + (world.mine() ? kOwnerAfter : kOthersAfter) - nowMs();
        if (wait > 0)
            return settleIn(wait);
    }
    m_shelf->put(job);
}

void Keeper::fetch(const RoomPtr& room)
{
    room->fetching = true;
    room->progress = -1;
    touched();
    const QByteArray mark = room->seen->save->mark;
    const auto later = [this, room](int seconds) {
        room->fetching = false;
        room->fetchFrom = nowMs() + seconds * 1000LL;
        touched();
        settleSoon();
    };
    say({ { QStringLiteral("t"), QStringLiteral("keep.places") }, { QStringLiteral("world"), room->id } }, [this, room, mark, later](const Reply& reply) {
        if (m_rooms.value(room->id) != room || !room->fetching || !room->seen || !room->seen->save || room->seen->save->mark != mark)
            return;
        Shelf::Fetch what;
        for (const auto& value : reply.body.value(QStringLiteral("places")).toArray()) {
            if (unword(value.toObject().value(QStringLiteral("mark"))) == mark)
                what.places.append(value.toObject().value(QStringLiteral("place")).toString());
        }
        if (!reply.ok || what.places.isEmpty())
            return later(std::max(60, reply.retryAfter));
        if (room->busy)
            return later(1);
        what.world = room->id;
        what.number = room->seen->save->number;
        what.mark = mark;
        work(
            room, WorldHere::Doing::Checking,
            [open = opener(room), what]() mutable -> std::optional<Shelf::Fetch> {
                const auto kept = open();
                if (!kept)
                    return std::nullopt;
                what.have = kept->all();
                what.incoming = kept->incoming();
                return what;
            },
            [this, room, mark, later](const std::optional<Shelf::Fetch>& what) {
                if (!room->fetching || !room->seen || !room->seen->save || room->seen->save->mark != mark)
                    return;
                if (!what)
                    return later(60);
                // It is on its way as a world of the player's own.
                if (m_shelf->getting(room->id))
                    return later(30);
                m_shelf->get(*what);
                if (!m_shelf->getting(room->id))
                    later(60);
            });
    });
}

void Keeper::missed(const RoomPtr& room, const QByteArray& mark, Shelf::Miss why, qint64 roomMissing)
{
    room->fetching = false;
    room->progress = -1;
    // What has come stays, whatever it was.
    const int step = std::min(600, 30 << std::min(room->fetchFailures++, 5));
    room->fetchFrom = nowMs() + step * 1000LL;
    switch (why) {
        case Shelf::Miss::Later:
            room->problem = tr("Google Drive doesn't answer right now. Portal keeps trying.");
            break;
        case Shelf::Miss::Lost:
        case Shelf::Miss::Gone:
        case Shelf::Miss::Shut:
        case Shelf::Miss::Broken:
        case Shelf::Miss::Refused:
            // Also a friend's PC can have it, so that is still waited for.
            room->lost = mark;
            room->problem = tr("The latest save isn't in Google Drive any more. Portal gets it as soon as someone who has it is online.");
            break;
        case Shelf::Miss::NoRoom:
            room->problem = tr("There isn't enough space on this drive for the latest save. Free up %1 more.").arg(QLocale().formattedDataSize(roomMissing));
            break;
        case Shelf::Miss::NotKept:
            room->problem = tr("The latest save of this world couldn't be written to the drive.");
            break;
    }
    touched();
    settleSoon();
}

Keeper::Shelved Keeper::shelved() const
{
    Shelved out;
    if (!m_shelf)
        return out;
    const QStringList all = m_shelf->worlds();
    out.worlds = static_cast<int>(all.size());
    for (const QString& one : all)
        out.bytes += m_shelf->bytes(one);
    return out;
}

void Keeper::leaveDrive(bool files, const std::function<void(bool)>& then)
{
    if (!m_shelf)
        return then(true);
    const auto leave = [this, then] {
        m_leavingDrive = false;
        m_drive->disconnectHere();
        then(true);
    };
    if (!files)
        return leave();
    m_leavingDrive = true;
    m_onlyThere.clear();
    const auto held = m_shelf->held();
    compare(held, [this, leave, then, held, account = m_account, drive = m_drive->accountId()](const QList<OnlyThere>& only) {
        // What was looked at lies in that one, and the player said yes to that one.
        if (account != m_account || !m_drive->connected() || m_drive->accountId() != drive) {
            m_leavingDrive = false;
            return then(false);
        }
        if (!only.isEmpty()) {
            m_onlyThere = only;
            m_leavingDrive = false;
            settleSoon();
            return then(false);
        }
        // Something went up meanwhile, and nobody looked at that yet.
        if (m_shelf->held() != held)
            return leaveDrive(true, then);
        // First nobody is sent there any more, then it goes.
        const QStringList all = m_shelf->worlds();
        for (const QString& one : all) {
            if (const RoomPtr room = this->room(one); room && !room->over)
                say({ { QStringLiteral("t"), QStringLiteral("keep.put") }, { QStringLiteral("world"), one } });
            // What is only in Portal's folder on this PC stays, also when nobody has looked there yet.
            else if (const BackPtr back = this->back(one); back && (back->here || (back->number == 0 && !back->over)))
                continue;
            // It goes on from the other account it lies in.
            else if (!m_shelf->wantedElsewhere(one))
                stopBack(one);
        }
        m_shelf->clear([this, leave, then](bool gone) {
            if (gone)
                return leave();
            m_leavingDrive = false;
            then(false);
        });
    });
}

QStringList Keeper::instances() const
{
    QStringList out;
    const auto all = m_host->instances();
    for (const KeeperHost::Instance& one : all)
        out.append(one.id);
    return out;
}

void Keeper::forgetOnlyInDrive()
{
    m_onlyThere.clear();
}

// What is here and not whole is laid aside, so that it is fetched like one that was never here.
void Keeper::getWhole(const QString& world)
{
    const RoomPtr one = room(world);
    if (!one || one->busy || one->open || one->starting || one->over || !one->seen || !one->seen->save || !m_shelf || !m_shelf->covers(world, one->seen->save->mark))
        return again(world);
    work(
        one, WorldHere::Doing::Checking,
        [open = opener(one), look = watch(one)] {
            const auto kept = open();
            if (!kept)
                return false;
            const auto all = kept->all();
            for (const WorldKeep::Kept& save : all) {
                if (WorldKeep::verify(save, look).isEmpty() || look.stopped())
                    continue;
                const QString aside = QFileInfo(kept->saves()).path() + QStringLiteral("/damaged");
                if (!QDir().mkpath(aside) || !QDir().rename(save.folder, aside + QLatin1Char('/') + QFileInfo(save.folder).fileName() + QLatin1Char('-') + QString::number(nowMs())))
                    qCWarning(keeperLog) << "A damaged save can't be laid aside";
            }
            return true;
        },
        [this, world](bool) { again(world); });
}

// Reads everything back that would be the only one once the Drive is empty. A world that goes on counts as here when the
// save the service calls the newest and the one in the Drive are both complete on this PC. One that ended does when that
// save is complete here, or when a world of the player's own was made from it and nothing of that is missing.
void Keeper::compare(const QList<Shelf::Held>& held, const std::function<void(const QList<OnlyThere>&)>& then)
{
    struct Look {
        OnlyThere world;
        QByteArray mark;
        QList<QByteArray> wanted;
        QString own;
        QByteArray ownMark;
        std::function<std::unique_ptr<KeptWorld>()> open;
    };
    QList<Look> all;
    // Should looking itself break off, nothing is known to be here.
    QList<OnlyThere> none;
    for (const Shelf::Held& one : held) {
        const RoomPtr room = this->room(one.world);
        Look look{ { one.world, room && room->seen ? room->seen->name : one.about.name, one.bytes, one.ended }, one.mark, { one.mark }, one.own, one.ownMark, {} };
        if (look.world.name.isEmpty())
            look.world.name = tr("World");
        if (room && !room->instanceId.isEmpty())
            look.open = opener(room);
        if (room && !room->over && room->seen && room->seen->save && room->seen->save->mark != one.mark)
            look.wanted.append(room->seen->save->mark);
        else if (room && room->over && room->drive && room->drive->newest && room->drive->newest->list.number > one.number)
            look.wanted = { room->drive->newest->mark };
        none.append(look.world);
        all.append(look);
    }
    QStringList folders;
    const auto instances = m_host->instances();
    for (const KeeperHost::Instance& one : instances)
        folders.append(one.game + QStringLiteral("/saves"));
    auto* watcher = new QFutureWatcher<QList<OnlyThere>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, then, none] {
        watcher->deleteLater();
        if (m_stop->load())
            return;
        then(watcher->future().isValid() && watcher->future().resultCount() > 0 ? watcher->future().takeResult() : none);
    });
    watcher->setFuture(QtConcurrent::run(&m_pool, [all, folders, stop = m_stop] {
        QList<OnlyThere> out;
        for (const Look& one : all) {
            const WorldKeep::Watch watch{ stop.get(), {} };
            const auto whole = [&watch](const KeptWorld& kept, const QByteArray& mark) {
                const auto save = kept.save(mark);
                return save && WorldKeep::verify(*save, watch).isEmpty();
            };
            // The folder may have another name by now, and a world of the same name can be another one.
            const auto ownIn = [&one, &watch](const QString& folder) {
                const auto names = QDir(folder).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
                return std::any_of(names.cbegin(), names.cend(), [&](const QString& name) { return WorldKeep::isWholeOwn(folder + QLatin1Char('/') + name, one.world.id, one.mark, watch); });
            };
            bool here = false;
            try {
                if (const auto kept = one.open ? one.open() : nullptr)
                    here = std::all_of(one.wanted.cbegin(), one.wanted.cend(), [&](const QByteArray& mark) { return whole(*kept, mark); });
                if (!here && one.world.ended)
                    here = (!one.own.isEmpty() && WorldKeep::isWholeOwn(one.own, one.world.id, one.ownMark, watch)) || std::any_of(folders.cbegin(), folders.cend(), ownIn);
            } catch (const std::exception& why) {
                qCWarning(keeperLog) << "A world can't be compared:" << why.what();
                here = false;
            }
            if (!here || watch.stopped())
                out.append(one.world);
        }
        return out;
    }));
}

// ---------------------------------------------------------------------------
// What is left of a world that ended

// What still lies in the player's Google Drive of a world they were taken out of while this PC was off, and what goes on
// after all. Only once the service has said which there are, and what lies there is known.
void Keeper::settleRest()
{
    if (!m_shelf || !m_shelf->ready() || !m_heardAll)
        return;
    for (const RoomPtr& one : std::as_const(m_rooms)) {
        if (one->fresh && !one->over)
            m_shelf->stay(one->id);
    }
    if (std::exchange(m_restKnown, true))
        return;
    const QStringList shelved = m_shelf->worlds();
    for (const QString& one : shelved) {
        if (m_unread.contains(one))
            continue;
        if (const RoomPtr room = this->room(one); !room || room->over)
            m_shelf->leave(one, nowMs() + kAfterLeaving);
    }
}

QList<Keeper::Rest> Keeper::resting() const
{
    QList<Rest> out;
    if (!m_shelf)
        return out;
    auto lying = m_shelf->lying();
    // Somebody waits for these, also when nothing is left there or it is shared again.
    for (const BackPtr& one : std::as_const(m_backs)) {
        if (std::any_of(lying.cbegin(), lying.cend(), [&](const Shelf::Lying& it) { return it.world == one->id; }))
            continue;
        Shelf::Lying still = m_shelf->lyingOf(one->id);
        still.world = one->id;
        if (still.about.name.isEmpty())
            still.about = { one->name, one->game, one->instanceId };
        lying.append(still);
    }
    if (lying.isEmpty())
        return out;
    const auto instances = m_host->instances();
    for (const Shelf::Lying& one : lying) {
        Rest rest;
        rest.id = one.world;
        rest.name = one.about.name.isEmpty() ? tr("World") : one.about.name;
        rest.game = one.about.game;
        rest.until = one.until;
        rest.bytes = one.bytes;
        rest.address = one.address;
        rest.connected = one.connected;
        rest.wanted = !one.wish.isEmpty();
        // One they have deleted since is no longer what they have.
        if (one.ownNumber > 0 && one.ownNumber < one.newest && QFileInfo::exists(one.own)) {
            if (one.saves.isEmpty() || one.saves.constFirst().number <= one.ownNumber)
                rest.olderAt = one.ownAt;
            else
                rest.have = one.ownAt > 0 ? one.ownAt : -1;
        }
        if (std::any_of(instances.cbegin(), instances.cend(), [&](const KeeperHost::Instance& it) { return it.id == one.about.instance; }))
            rest.instanceId = one.about.instance;
        if (const BackPtr back = this->back(one.world)) {
            rest.getting = !back->over;
            rest.wanted = !back->kept;
            rest.empty = back->nothing && one.saves.isEmpty();
            rest.here = back->here;
            if (rest.here && rest.bytes == 0)
                rest.bytes = back->bytes;
            const auto offered = beforeOf(*back, one);
            rest.offered = offered && !back->over;
            // Also while it is on its way, and once the newest failed: whoever stops then should know of it.
            const auto older = std::find_if(one.saves.cbegin(), one.saves.cend(), [&](const Shelf::Lying::Save& it) {
                return rest.offered ? it.number == offered->number : back->only > 0 ? it.number == back->only : back->bad > 0 && it.number < back->number && it.number > back->have;
            });
            if (older != one.saves.cend())
                rest.before = older->at > 0 ? older->at : -1;
            else if (rest.here && !one.saves.isEmpty())
                rest.before = one.saves.constFirst().at > 0 ? one.saves.constFirst().at : -1;
            rest.progress = back->progress;
            rest.problem = back->problem;
            if (back->progress > 0.01 && back->since.isValid() && back->since.elapsed() > 2000)
                rest.secondsLeft = static_cast<qint64>(static_cast<double>(back->since.elapsed()) * (1.0 - back->progress) / back->progress / 1000.0);
        }
        out.append(rest);
    }
    return out;
}

QStringList Keeper::backHomes(const QString& id) const
{
    QStringList out;
    const auto all = m_host->instances();
    // Beside the folder a shared world has, never in it.
    for (const KeeperHost::Instance& one : all)
        out.append(homeIn(one.root, kBackHome + id));
    return out;
}

void Keeper::getBack(const QString& world, const QString& instanceId, const Told& then)
{
    const BackPtr was = back(world);
    const Shelf::Lying there = m_shelf ? m_shelf->lyingOf(world) : Shelf::Lying();
    if (!was && there.saves.isEmpty())
        return then(tr("This world isn't in Google Drive any more."));
    const auto all = m_host->instances();
    if (std::none_of(all.cbegin(), all.cend(), [&](const KeeperHost::Instance& one) { return one.id == instanceId; }))
        return then(tr("The instance isn't there any more."));
    if (was && !was->over && was->problem.isEmpty())
        return then({});
    const auto made = std::make_shared<Back>();
    made->id = world;
    made->instanceId = instanceId;
    made->asked = word(freshRandom());
    made->name = there.about.name;
    made->game = there.about.game;
    made->newest = there.newest;
    if (was) {
        // Asked for once more. What has come of it stays, and it is still the same wish.
        was->stop->store(true);
        if (std::exchange(was->fetching, false))
            m_shelf->stopGetting(world);
        made->asked = was->asked;
        made->newest = std::max(made->newest, was->newest);
        made->lock = std::exchange(was->lock, nullptr);
        made->home = was->home;
        made->number = was->number;
        made->have = was->have;
        made->bad = was->bad;
        made->spoilt = was->spoilt;
        made->poor = was->poor;
        made->shut = was->shut;
        made->here = was->here;
        made->bytes = was->bytes;
        if (made->name.isEmpty()) {
            made->name = was->name;
            made->game = was->game;
        }
    }
    m_backs.insert(world, made);
    // Written down first of all: from here on its day takes nothing away, and a restart goes on with it.
    m_shelf->want(world, { instanceId, made->asked });
    touched();
    settleSoon();
    then({});
}

void Keeper::adoptBacks()
{
    if (!m_shelf || !m_shelf->ready() || std::exchange(m_adopted, true))
        return;
    const auto wanted = m_shelf->wanted();
    for (const Shelf::Lying& one : wanted) {
        if (m_backs.contains(one.world))
            continue;
        const auto made = std::make_shared<Back>();
        made->id = one.world;
        made->instanceId = one.wish.instance;
        made->asked = one.wish.asked;
        made->name = one.about.name;
        made->game = one.about.game;
        made->newest = one.newest;
        m_backs.insert(made->id, made);
        touched();
    }
    sweepHomes();
}

// What was stopped or finished may not have been removed any more. It goes when every world in it is somewhere else, too.
// One that is only there is put into the list, and one that can't be read stays where it is: next time it may be.
void Keeper::sweepHomes()
{
    struct Left {
        QString id;
        QString home;
        QString instanceId;
        QString name;
        QJsonObject game;
        int number = 0;
        qint64 bytes = 0;
    };
    QSet<QString> busy;
    for (auto it = m_backs.cbegin(); it != m_backs.cend(); ++it)
        busy.insert(it.key());
    for (auto it = m_dropped.cbegin(); it != m_dropped.cend(); ++it)
        busy.insert(it.key());
    // The newest save of each that lies in a Google Drive.
    QHash<QString, int> shelved;
    const auto lying = m_shelf->lying();
    for (const Shelf::Lying& one : lying)
        shelved.insert(one.world, one.saves.constFirst().number);
    for (const RoomPtr& one : std::as_const(m_rooms)) {
        if (one->seen && one->seen->save && m_shelf->covers(one->id, one->seen->save->mark))
            shelved.insert(one->id, std::max(shelved.value(one->id), one->seen->save->number));
    }
    auto* watcher = new QFutureWatcher<QList<Left>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, account = m_account] {
        watcher->deleteLater();
        if (m_stop->load() || account != m_account || !watcher->future().isValid() || watcher->future().resultCount() == 0)
            return;
        const auto all = watcher->future().takeResult();
        for (const Left& one : all) {
            if (m_backs.contains(one.id) || m_dropped.contains(one.id))
                continue;
            const auto made = std::make_shared<Back>();
            made->id = one.id;
            made->instanceId = one.instanceId;
            made->asked = word(freshRandom());
            made->name = one.name;
            made->game = one.game;
            made->newest = one.number;
            made->home = one.home;
            made->bytes = one.bytes;
            made->here = made->kept = made->over = true;
            m_backs.insert(made->id, made);
        }
        if (!all.isEmpty())
            touched();
    });
    watcher->setFuture(QtConcurrent::run(&m_pool, [all = m_host->instances(), busy, shelved, tag = tagOf(m_host->notes()), wanted = m_shelf->askNotes(), stop = m_stop] {
        QList<Left> out;
        const WorldKeep::Watch watch{ stop.get(), {} };
        // This save or a later one is complete somewhere else on this PC.
        const auto elsewhere = [&all, &watch](const QString& id, int number) {
            for (const KeeperHost::Instance& one : all) {
                const auto shared = WorldKeep::savesIn(homeIn(one.root, id) + QStringLiteral("/saves"));
                if (std::any_of(shared.cbegin(), shared.cend(), [&](const WorldKeep::Kept& it) { return it.list.number >= number && WorldKeep::verify(it, watch).isEmpty(); }))
                    return true;
                const QString worlds = one.game + QStringLiteral("/saves/");
                const auto names = QDir(worlds).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
                for (const QString& name : names) {
                    const auto note = WorldKeep::readOwnNote(worlds + name);
                    if (note && note->world == id && note->number >= number && WorldKeep::isWholeOwn(worlds + name, id, note->mark, watch))
                        return true;
                }
            }
            return false;
        };
        for (const KeeperHost::Instance& one : all) {
            const QString root = one.root + QStringLiteral("/shared-worlds/");
            const auto names = QDir(root).entryList({ kBackHome + QLatin1Char('*') }, QDir::Dirs | QDir::NoDotAndDotDot);
            for (const QString& name : names) {
                const QString id = name.mid(kBackHome.size());
                const QString home = root + name;
                KeptFile::State state = KeptFile::State::NotRead;
                const auto bytes = KeptFile::bytesOf(home + QStringLiteral("/for"), &state);
                const QJsonObject label = bytes ? QJsonDocument::fromJson(*bytes).object() : QJsonObject();
                if (!isWorldId(id) || busy.contains(id) || label.value(QStringLiteral("for")).toString() != tag)
                    continue;
                const auto lock = holdHome(home);
                if (!lock || wanted(id))
                    continue;
                bool keep = false;
                QList<int> closed;
                const auto saves = WorldKeep::savesIn(home + QStringLiteral("/saves"), &closed);
                bool unread = !closed.isEmpty();
                for (const WorldKeep::Kept& save : saves) {
                    if (shelved.value(id) >= save.list.number || elsewhere(id, save.list.number))
                        break;
                    if (WorldKeep::verify(save, watch).isEmpty()) {
                        out.append(Left{ id, home, one.id, label.value(QStringLiteral("name")).toString(), label.value(QStringLiteral("game")).toObject(), save.list.number, save.list.bytes() });
                        keep = true;
                        break;
                    }
                    unread = true;
                }
                if (watch.stopped())
                    return out;
                if (!keep && !unread)
                    removeHomes({ home }, home, lock);
            }
        }
        return out;
    }));
}

std::optional<Shelf::Lying::Save> Keeper::beforeOf(const Back& back, const Shelf::Lying& there) const
{
    if (back.bad < kBadEnough || back.only > 0)
        return std::nullopt;
    for (const Shelf::Lying::Save& one : there.saves) {
        if (one.number < back.number && one.number > back.have && !back.poor.contains(one.number))
            return one;
    }
    return std::nullopt;
}

void Keeper::getBefore(const QString& world)
{
    const BackPtr one = back(world);
    if (!one || one->over || !m_shelf)
        return;
    const auto before = beforeOf(*one, m_shelf->lyingOf(world));
    if (!before)
        return;
    if (std::exchange(one->fetching, false))
        m_shelf->stopGetting(world);
    one->why = one->shut ? one->problem : QString();
    one->only = before->number;
    one->bad = one->failures = 0;
    one->notBefore = 0;
    one->progress = -1;
    one->problem.clear();
    touched();
    settleSoon();
}

void Keeper::badBack(const BackPtr& back, bool atOnce)
{
    back->bad = atOnce ? std::max(kBadEnough, back->bad + 1) : back->bad + 1;
    if (back->only == 0 || back->number != back->only || back->bad < kBadEnough)
        return;
    // That one is no better. The newest is tried again, and if there is one from before this one, it is offered.
    back->poor.insert(std::exchange(back->only, 0));
}

void Keeper::stopBack(const QString& world)
{
    if (const BackPtr one = back(world))
        dropBack(one, kThinkAgain);
    else if (m_shelf)
        m_shelf->want(world, {}, kThinkAgain);
}

void Keeper::dropRest(const QString& world)
{
    if (!m_shelf)
        return;
    stopBack(world);
    // Shared again meanwhile: what lies there is what friends get.
    if (const RoomPtr one = room(world); !one || one->over)
        m_shelf->leave(world, 0);
    touched();
}

// Nothing of it stays but what is in the Drive. Only when the player says so, or when the world is safely here without it.
void Keeper::dropBack(const BackPtr& back, qint64 atLeast)
{
    back->stop->store(true);
    m_backs.remove(back->id);
    if (m_shelf && std::exchange(back->fetching, false))
        m_shelf->stopGetting(back->id);
    if (m_shelf)
        m_shelf->want(back->id, {}, atLeast);
    const Dropped gone{ backHomes(back->id) };
    m_dropped.insert(back->id, gone);
    m_pool.start([gone, mine = back->home, lock = std::exchange(back->lock, nullptr)] {
        removeHomes(gone.homes, mine, lock);
        gone.done->store(true);
    });
    touched();
}

void Keeper::laterBack(const BackPtr& back, const QString& problem, int seconds)
{
    // Nothing is done until then, so another launcher can have it, and the instance can be deleted.
    back->lock.reset();
    back->problem = problem;
    back->progress = -1;
    const int step = std::min(600, 15 << std::min(back->failures++, 6));
    back->notBefore = nowMs() + std::max(seconds, step) * 1000LL;
    touched();
    settleSoon();
}

void Keeper::failBack(const BackPtr& back, const QString& problem)
{
    back->lock.reset();
    back->over = true;
    back->progress = -1;
    back->problem = problem;
    touched();
}

template <typename Work, typename Then>
void Keeper::workBack(const BackPtr& back, Work job, Then then)
{
    using Out = std::invoke_result_t<Work>;
    back->busy = true;
    auto* watcher = new QFutureWatcher<Out>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, back, then] {
        watcher->deleteLater();
        back->busy = false;
        if (m_stop->load())
            return;
        if (watcher->future().isValid() && watcher->future().resultCount() > 0)
            then(watcher->future().takeResult());
        else if (m_backs.value(back->id) == back)
            laterBack(back, tr("The world couldn't be written to the drive."), 60);
        touched();
        settleSoon();
    });
    watcher->setFuture(QtConcurrent::run(&m_pool, std::move(job)));
}

WorldKeep::Watch Keeper::watch(const BackPtr& back)
{
    return { back->stop.get(), {} };
}

// One step, by what is on the drive. The pieces that came stay, so whatever breaks off goes on from there.
void Keeper::settleBack(const BackPtr& back)
{
    if (back->busy || back->over || m_stop->load() || !m_shelf || !m_shelf->ready() || m_backs.value(back->id) != back)
        return;
    if (m_shelf->getting(back->id)) {
        // By this one, or as a shared world again.
        if (!back->fetching)
            settleIn(5000);
        return;
    }
    // Something else ended it, and nobody said so.
    back->fetching = false;
    if (const qint64 wait = back->notBefore - nowMs(); wait > 0)
        return settleIn(wait);
    // What was stopped just now is still being removed.
    if (const auto gone = m_dropped.constFind(back->id); gone != m_dropped.cend() && !gone->done->load())
        return settleIn(100);
    const Shelf::Lying there = m_shelf->lyingOf(back->id);
    back->newest = std::max(back->newest, there.newest);
    // It is shared again, and that save or a later one of it is here.
    if (const RoomPtr room = this->room(back->id); room && room->fresh && !room->over && !room->looking && room->drive && room->drive->newest
                                                  && room->drive->newest->list.number >= back->newest && room->drive->newest->mark != back->unwhole) {
        // Its number alone doesn't say that nothing of it is missing.
        return workBack(
            back, [save = *room->drive->newest, look = watch(back)] { return WorldKeep::verify(save, look).isEmpty(); },
            [this, back, mark = room->drive->newest->mark](bool whole) {
                if (m_backs.value(back->id) != back)
                    return;
                if (whole)
                    return dropBack(back);
                back->unwhole = mark;
            });
    }
    const auto all = m_host->instances();
    const auto to = std::find_if(all.cbegin(), all.cend(), [&](const KeeperHost::Instance& one) { return one.id == back->instanceId; });
    if (to == all.cend())
        return failBack(back, tr("The instance isn't there any more."));
    const QString home = homeIn(to->root, kBackHome + back->id);
    if (!back->lock || back->home != home) {
        bool taken = false;
        back->lock.reset();
        back->lock = holdHome(home, &taken);
        if (!back->lock)
            return laterBack(back, taken ? tr("Another Portal on this PC is already getting this world.") : tr("Portal can't write into this instance's folder."), taken ? 15 : 60);
    }
    back->home = home;
    struct Out {
        bool room = false;
        // It got there, and the power went before that was written down.
        QString there;
        std::optional<WorldKeep::OwnNote> note;
        bool newer = false;  // than that one there is another, here or in the Drive
        QString whole;  // where a complete save lies already
        QByteArray mark;
        int number = 0;
        qint64 bytes = 0;
        int closed = 0;  // a later one than all that can be had is here, and its list can't be read right now
        std::optional<Shelf::Fetch> fetch;
    };
    workBack(
        back,
        [home, homes = backHomes(back->id), worlds = to->game + QStringLiteral("/saves"), saves = there.saves, id = back->id, asked = back->asked, only = back->only, careful = back->bad > 0 || back->only > 0, look = watch(back),
         label = QJsonObject{ { QStringLiteral("for"), tagOf(m_host->notes()) }, { QStringLiteral("name"), back->name }, { QStringLiteral("game"), back->game } }] {
            Out out;
            const auto names = QDir(worlds).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
            for (const QString& name : names) {
                const auto note = WorldKeep::readOwnNote(worlds + QLatin1Char('/') + name);
                if (note && note->world == id && note->asked == asked && !asked.isEmpty() && (!out.note || note->number > out.note->number)) {
                    out.there = worlds + QLatin1Char('/') + name;
                    out.note = note;
                }
            }
            const int mine = out.note ? out.note->number : 0;
            const auto fits = [only, mine](int number) { return only > 0 ? number == only : number > mine; };
            // What is complete here comes first: it may be the last there is.
            int newest = saves.isEmpty() ? 0 : saves.constFirst().number;
            QList<int> closed;
            for (const QString& one : homes) {
                const auto kept = WorldKeep::savesIn(one + QStringLiteral("/saves"), &closed);
                for (const WorldKeep::Kept& save : kept) {
                    newest = std::max(newest, save.list.number);
                    if (!fits(save.list.number) || save.list.number <= out.number)
                        continue;
                    out.number = save.list.number;
                    out.whole = one;
                    out.mark = save.mark;
                    out.bytes = save.list.bytes();
                }
            }
            const int shut = closed.isEmpty() ? 0 : *std::max_element(closed.cbegin(), closed.cend());
            newest = std::max(newest, shut);
            out.newer = newest > mine;
            if (out.note && !out.newer)
                return out;
            const auto from = std::find_if(saves.cbegin(), saves.cend(), [&fits](const Shelf::Lying::Save& one) { return fits(one.number); });
            // An older one isn't taken for it. When the player asked for that one, everything stays anyway.
            if (only == 0 && shut > std::max({ mine, out.number, from == saves.cend() ? 0 : from->number })) {
                out.closed = shut;
                return out;
            }
            if (from == saves.cend() || (out.number > 0 && out.number >= from->number))
                return out;
            out.whole.clear();
            out.number = from->number;
            out.mark = from->mark;
            out.room = QDir().mkpath(home);
            // So that it is known whose it is, should nobody want it any more when Portal starts.
            if (out.room && !QFileInfo::exists(home + QStringLiteral("/for")))
                KeptFile::save(home + QStringLiteral("/for"), QJsonDocument(label).toJson(QJsonDocument::Compact));
            const KeptWorld kept(home + QStringLiteral("/note"), home, QString());
            out.fetch = Shelf::Fetch{ id, from->number, from->mark, { from->place }, usable(kept, careful, look), kept.incoming(), true, from->connected };
            return out;
        },
        [this, back, only = back->only](const Out& out) {
            // Something else was asked for since this was looked at.
            if (m_backs.value(back->id) != back || back->only != only)
                return;
            if (out.note && !out.newer)
                return isBack(back, out.there, QFileInfo(out.there).fileName(), out.note->number, out.note->mark, out.note->at);
            const Shelf::Lying there = m_shelf->lyingOf(back->id);
            if (out.note && back->have < out.note->number) {
                back->have = out.note->number;
                // The power went before that was written down.
                if (there.own != out.there && (there.ownNumber < out.note->number || !QFileInfo::exists(there.own)))
                    return gotBefore(back, out.there, QFileInfo(out.there).fileName(), out.note->number, out.note->mark, out.note->at);
            }
            if (only > 0 && out.whole.isEmpty() && !out.fetch) {
                // Gone meanwhile.
                back->only = 0;
                return;
            }
            if (out.closed > 0) {
                back->newest = std::max(back->newest, out.closed);
                back->number = out.closed;
                back->here = std::none_of(there.saves.cbegin(), there.saves.cend(), [&](const Shelf::Lying::Save& one) { return one.number >= out.closed; });
                badBack(back);
                return laterBack(back, tr("The newest save couldn't be read. Portal keeps trying."));
            }
            back->mark = out.mark;
            back->number = out.number;
            back->here = !out.whole.isEmpty() && std::none_of(there.saves.cbegin(), there.saves.cend(), [&](const Shelf::Lying::Save& one) { return one.number >= out.number; });
            back->bytes = out.bytes;
            if (!out.whole.isEmpty())
                return putBack(back, out.whole, {});
            if (!out.fetch) {
                back->nothing = true;
                return failBack(back, tr("This world isn't in Google Drive any more."));
            }
            if (!out.room)
                return laterBack(back, tr("Portal can't write into this instance's folder."), 60);
            // As a shared world, since this was looked at.
            if (m_shelf->getting(back->id))
                return;
            back->fetching = true;
            back->progress = -1;
            m_shelf->get(*out.fetch);
            if (m_shelf->getting(back->id))
                return;
            back->fetching = false;
            laterBack(back, tr("Google Drive doesn't answer right now. Portal keeps trying."), 60);
        });
}

void Keeper::missedBack(const BackPtr& back, Shelf::Miss why, qint64 roomMissing)
{
    back->fetching = false;
    // Said of the newest, once there is another one to offer.
    const auto unread = [this, back] {
        return beforeOf(*back, m_shelf->lyingOf(back->id)) ? tr("The newest save couldn't be read. Portal keeps trying.") : tr("The copy in Google Drive couldn't be read. Portal keeps trying.");
    };
    switch (why) {
        case Shelf::Miss::Later:
            return laterBack(back, tr("Google Drive doesn't answer right now. Portal keeps trying."));
        case Shelf::Miss::Gone:
            // The Shelf has written that down, so the save before it is next, or nothing is left.
            back->progress = -1;
            back->spoilt = 0;
            back->bad = back->only > 0 ? kBadEnough : 0;
            back->only = 0;
            return settleSoon();
        case Shelf::Miss::Shut: {
            back->shut = true;
            badBack(back, true);
            const QString address = m_shelf->lyingOf(back->id).address;
            return laterBack(back, tr("Google Drive doesn't give this world out by its link any more. Connect %1 so that Portal can look for it there.").arg(address), 60);
        }
        case Shelf::Miss::Lost:
        case Shelf::Miss::Broken:
        case Shelf::Miss::Refused:
            badBack(back);
            return laterBack(back, unread(), 60);
        case Shelf::Miss::NoRoom:
            return laterBack(back, tr("There isn't enough space on this drive for it. Free up %1 more.").arg(QLocale().formattedDataSize(roomMissing)), 60);
        case Shelf::Miss::NotKept:
            return laterBack(back, tr("The world couldn't be written to the drive."), 60);
    }
}

// Everything of it is in `home`. Without a list it was put together before, and only its place is missing.
void Keeper::putBack(const BackPtr& back, const QString& home, const QByteArray& list)
{
    const int only = back->only;
    back->fetching = false;
    back->progress = -1;
    const auto all = m_host->instances();
    const auto to = std::find_if(all.cbegin(), all.cend(), [&](const KeeperHost::Instance& one) { return one.id == back->instanceId; });
    if (to == all.cend())
        return settleSoon();
    const Shelf::Lying there = m_shelf->lyingOf(back->id);
    const QString name = !there.about.name.isEmpty() ? there.about.name : !back->name.isEmpty() ? back->name : tr("World");
    struct Out {
        QString problem;
        QString folder;
        QString title;
        int number = 0;
        qint64 at = 0;
        bool spoilt = false;
    };
    QList<QByteArray> again;
    for (const Shelf::Lying::Save& one : there.saves)
        again.append(one.mark);
    workBack(
        back,
        [list, home, name, mark = back->mark, worlds = to->game + QStringLiteral("/saves"), asked = back->asked, again, enough = back->spoilt + 1 >= kSpoiltEnough, careful = back->bad > 0 || only > 0, look = watch(back)] {
            Out out;
            KeptWorld kept(home + QStringLiteral("/note"), home, worlds);
            // What can't be read more than once and lies in the Drive exactly like this is laid aside, so that it is fetched
            // anew. It goes when the world is back.
            const auto lookAt = [&](const WorldKeep::Kept& save) {
                if (look.stopped() || WorldKeep::verify(save, look).isEmpty() || look.stopped())
                    return;
                out.spoilt = true;
                const QString aside = home + QStringLiteral("/damaged");
                if (enough && again.contains(save.mark) && (!QDir().mkpath(aside) || !QDir().rename(save.folder, aside + QLatin1Char('/') + QFileInfo(save.folder).fileName() + QLatin1Char('-') + QString::number(nowMs()))))
                    qCWarning(keeperLog) << "A damaged save can't be laid aside";
            };
            if (!list.isEmpty()) {
                const auto have = usable(kept, careful, look);
                if (const auto made = WorldKeep::putTogether(list, have, kept.incoming(), kept.saves(), look); !made) {
                    out.problem = made.error();
                    // It was made from what is here as well.
                    for (const WorldKeep::Kept& one : have)
                        lookAt(one);
                    return out;
                }
            }
            const auto save = kept.save(mark);
            if (!save) {
                out.problem = tr("That save of the world isn't on this PC.");
                return out;
            }
            // One with this name stays as it is, and this one gets the day it is from.
            out.title = name;
            out.at = WorldKeep::playedAt(*save);
            if (QFileInfo::exists(worlds + QLatin1Char('/') + SafeNames::plain(name.trimmed().left(80))))
                out.title = ownName(name, out.at > 0 ? out.at : nowMs());
            const auto made = kept.asOwnWorld(*save, out.title, look, asked);
            if (!made) {
                out.problem = made.error();
                lookAt(*save);
                return out;
            }
            out.folder = *made;
            out.number = save->list.number;
            return out;
        },
        [this, back, only](const Out& out) {
            if (!out.folder.isEmpty())
                return only > 0 ? gotBefore(back, out.folder, out.title, out.number, back->mark, out.at) : isBack(back, out.folder, out.title, out.number, back->mark, out.at);
            if (m_backs.value(back->id) != back)
                return;
            back->spoilt = out.spoilt ? (back->spoilt + 1) % kSpoiltEnough : 0;
            if (out.spoilt)
                badBack(back);
            laterBack(back, out.spoilt && beforeOf(*back, m_shelf->lyingOf(back->id)) ? tr("The newest save couldn't be read. Portal keeps trying.") : out.problem, 30);
        });
}

// They have the one from before now. The newest is still wanted, so nothing in Google Drive goes and what came of it stays.
void Keeper::gotBefore(const BackPtr& back, const QString& folder, const QString& title, int number, const QByteArray& mark, qint64 at)
{
    if (m_shelf)
        m_shelf->isOwn(back->id, folder, number, mark, at);
    // Stopped in the last moment, it is there all the same.
    if (const BackPtr now = this->back(back->id)) {
        now->have = std::max(now->have, number);
        now->only = 0;
        now->bad = kBadEnough;
        now->spoilt = 0;
        laterBack(now, now->why.isEmpty() ? tr("The newest save couldn't be read. Portal keeps trying.") : now->why, 600);
    }
    m_olderFrom.insert(back->id, at);
    emit news(QStringLiteral("before"), back->id, title);
}

void Keeper::isBack(const BackPtr& back, const QString& folder, const QString& title, int number, const QByteArray& mark, qint64 at)
{
    if (m_shelf)
        m_shelf->isOwn(back->id, folder, number, mark, at);
    m_onlyThere.removeIf([&](const OnlyThere& one) { return one.id == back->id; });
    const bool older = number < back->newest;
    // Stopped or asked for once more in the last moment, it is there all the same.
    if (const BackPtr now = this->back(back->id))
        dropBack(now);
    m_olderFrom.insert(back->id, at);
    emit news(older ? QStringLiteral("older") : QStringLiteral("back"), back->id, title);
}

QStringList Keeper::uploading() const
{
    QStringList out;
    if (!m_shelf || !m_shelf->ready() || m_leavingDrive || !m_host->online() || !m_drive->connected())
        return out;
    for (const RoomPtr& one : std::as_const(m_rooms)) {
        if (one->over || !one->sharing.isEmpty() || !one->seen || !one->seen->carries() || !rightKey(*one))
            continue;
        const Shelf::Status shelf = m_shelf->status(one->id);
        if (shelf.failing)
            continue;
        // Being kept, on its way up, or there and the service doesn't know yet.
        const bool keeping = one->doing == WorldHere::Doing::Saving;
        const bool made = one->seen->save && !one->seen->placed && one->madeHere == one->seen->save->mark;
        const bool going = made && (shelf.is == Shelf::Is::Going || shelf.is == Shelf::Is::Waiting || (m_shelf->covers(one->id, one->madeHere) && one->placeFrom <= nowMs()));
        if (keeping || going)
            out.append(one->seen->name);
    }
    out.sort();
    return out;
}

void Keeper::signalTo(const RoomPtr& room, const QString& who, const QString& line, const QString& link, const QString& data)
{
    say({ { QStringLiteral("t"), QStringLiteral("keep.signal") },
          { QStringLiteral("world"), room->id },
          { QStringLiteral("to"), who },
          { QStringLiteral("line"), line },
          { QStringLiteral("link"), link },
          { QStringLiteral("data"), data } });
}

// Somebody has the newest save, and it isn't here.
void Keeper::call(const RoomPtr& room, const QString& who, const QString& line)
{
    if (room->busy || !room->drive) {
        if (room->offers.size() < 8)
            room->offers.append({ who, line });
        return;
    }
    if (room->getting || room->fetching || !room->seen || !room->seen->save || !room->seen->carries() || !room->drive->found || !room->drive->readable)
        return;
    const bool keyless = m_shelf && m_shelf->ready() && !room->seen->print.isEmpty() && !rightKey(*room);
    const bool here = room->drive->marks.contains(room->seen->save->mark);
    if (here) {
        // Only the key is missing. They may get it themselves in a while, so they are asked again, only not all the time.
        if (!keyless || nowMs() - room->keyTried.value(line, 0) < 60'000)
            return;
        room->keyTried.insert(line, nowMs());
    } else {
        if (room->triedLines.contains(line))
            return;
        room->triedLines.append(line);
    }
    WorldKeep::KeepTaker::Ask ask;
    ask.keyOnly = here;
    if (keyless)
        ask.print = room->seen->print;
    ask.world = room->id;
    ask.number = room->seen->save->number;
    ask.mark = room->seen->save->mark;
    work(
        room, WorldHere::Doing::Checking,
        [open = opener(room), ask]() mutable -> std::optional<WorldKeep::KeepTaker::Ask> {
            const auto kept = open();
            if (!kept)
                return std::nullopt;
            ask.have = kept->all();
            ask.incoming = kept->incoming();
            ask.saves = kept->saves();
            return ask;
        },
        [this, room, who, line](const std::optional<WorldKeep::KeepTaker::Ask>& ask) {
            if (!ask || room->getting)
                return;
            const QString id = word(freshRandom());
            KeepLink* link = KeepLink::make(KeepLink::Side::Caller, m_points, std::make_unique<WorldKeep::KeepTaker>(*ask));
            room->getting = link;
            room->gettingLink = id;
            room->gettingFrom = who;
            room->gettingPace = 0;
            room->since.start();
            connect(link, &KeepLink::say, this, [this, room, who, line, id](const QString& note) { signalTo(room, who, line, id, note); });
            connect(link, &KeepLink::moved, this, [this, room, link](qint64 done, qint64 total) {
                if (room->getting != link)
                    return;
                room->progress = total > 0 ? static_cast<double>(done) / static_cast<double>(total) : 1.0;
                touched();
            });
            connect(link, &KeepLink::ended, this, [this, room, link, mark = ask->mark](const QString& reason) {
                if (room->getting != link)
                    return;
                room->getting = nullptr;
                room->progress = -1;
                using State = WorldKeep::KeepTaker::State;
                // Read before it is given back to its own thread, which may delete it at once.
                const auto* taker = static_cast<const WorldKeep::KeepTaker*>(link->talk());
                const State state = taker->state();
                const QByteArray list = taker->list();
                const qint64 roomMissing = taker->roomMissing();
                const QByteArray key = taker->key();
                const bool keyOnly = taker->keyOnly();
                link->deleteLater();
                touched();
                if (!key.isEmpty() && m_shelf) {
                    m_shelf->setKey(room->id, key);
                    room->keyless = 0;
                    // Whoever is still without it hears that it is here now.
                    room->saidHave.clear();
                    settleSoon();
                }
                if (keyOnly)
                    return;
                if (state == State::Whole)
                    return got(room, list);
                if (state == State::NoRoom) {
                    room->problem = tr("There isn't enough space on this drive for the latest save. Free up %1 more.").arg(QLocale().formattedDataSize(roomMissing));
                    return;
                }
                if (state == State::NotKept) {
                    room->problem = tr("The latest save of this world couldn't be written to the drive.");
                } else if (reason == QLatin1String("unreachable")) {
                    room->problem = tr("This PC and %1 could not reach each other. A phone's hotspot or another network often works.")
                                        .arg(room->seen ? room->seen->nameOf(room->gettingFrom) : QString());
                }
                // Somebody else may have it, and what has come stays.
                const int step = std::min(600, 15 << std::min(room->failures++, 6));
                QTimer::singleShot(step * 1000, this, [this, room, mark] {
                    if (m_rooms.value(room->id) == room && !room->getting && room->saidWant == mark) {
                        room->saidWant.clear();
                        room->triedLines.clear();
                        settleSoon();
                    }
                });
            });
            QMetaObject::invokeMethod(link, &KeepLink::start, Qt::QueuedConnection);
            setPaces();
            touched();
        });
}

void Keeper::got(const RoomPtr& room, const QByteArray& list)
{
    work(
        room, WorldHere::Doing::Checking,
        [open = opener(room), list, look = watch(room)] {
            const auto kept = open();
            if (!kept)
                return tr("The instance isn't there any more.");
            const auto made = WorldKeep::putTogether(list, kept->all(), kept->incoming(), kept->saves(), look);
            return made ? QString() : made.error();
        },
        [this, room](const QString& problem) {
            room->looking = true;
            if (!problem.isEmpty()) {
                room->saidWant.clear();
                room->triedLines.clear();
                return later(room, problem, 30);
            }
            room->problem.clear();
            room->failures = 0;
            if (room->seen && room->seen->save)
                room->arrivedFrom = room->seen->save->mark;
        });
}

void Keeper::answer(const RoomPtr& room, const QString& who, const QString& line, const QString& link, const QString& note)
{
    if (room->getting && link == room->gettingLink) {
        QMetaObject::invokeMethod(room->getting.data(), [to = room->getting.data(), note] { to->hear(note); }, Qt::QueuedConnection);
        return;
    }
    if (note == kHere)
        return call(room, who, line);
    if (const auto it = room->giving.constFind(link); it != room->giving.cend()) {
        if (it->link && it->who == who)
            QMetaObject::invokeMethod(it->link.data(), [to = it->link.data(), note] { to->hear(note); }, Qt::QueuedConnection);
        return;
    }
    // Somebody wants it. The service passes this on only between friends who both have copies; it is looked at here too.
    if (!room->seen || !room->seen->save || !room->drive)
        return;
    const bool newest = room->drive->newest && room->drive->newest->mark == room->seen->save->mark;
    const QByteArray key = rightKey(*room) ? m_shelf->key(room->id) : QByteArray();
    if ((!newest && key.isEmpty()) || room->giving.size() >= kMostGiving || nowMs() < room->givesFrom
        || !note.contains(QLatin1String("\"offer\"")))
        return;
    const bool may = who == m_account || who == room->seen->ownerId
                     || std::any_of(room->seen->people.cbegin(), room->seen->people.cend(), [&](const SharedWorld::Member& one) { return one.id == who && one.carries && one.agreed; });
    if (!may)
        return;
    KeepLink* made = KeepLink::make(KeepLink::Side::Called, m_points, std::make_unique<WorldKeep::KeepGiver>(newest ? QList<WorldKeep::Kept>{ *room->drive->newest } : QList<WorldKeep::Kept>(), key));
    Giving giving;
    giving.link = made;
    giving.who = who;
    room->giving.insert(link, giving);
    connect(made, &KeepLink::say, this, [this, room, who, line, link](const QString& text) { signalTo(room, who, line, link, text); });
    connect(made, &KeepLink::moved, this, [this, room, link](qint64 done, qint64 total) {
        if (const auto it = room->giving.find(link); it != room->giving.end()) {
            if (!it->since.isValid()) {
                it->since.start();
                it->before = done;
            }
            it->done = done;
            it->total = total;
            touched();
        }
    });
    connect(made, &KeepLink::ended, this, [this, room, link, made] {
        made->deleteLater();
        room->giving.remove(link);
        touched();
        settleSoon();
    });
    QMetaObject::invokeMethod(
        made,
        [made, note] {
            made->start();
            made->hear(note);
        },
        Qt::QueuedConnection);
    setPaces();
    touched();
}

void Keeper::hangUp(const RoomPtr& room)
{
    const auto end = [this](KeepLink* link) {
        if (!link)
            return;
        link->disconnect(this);
        QMetaObject::invokeMethod(link, &KeepLink::hangUp, Qt::QueuedConnection);
        link->deleteLater();
    };
    end(room->getting);
    room->getting = nullptr;
    if (m_shelf && std::exchange(room->fetching, false))
        m_shelf->stopGetting(room->id);
    for (const Giving& one : std::as_const(room->giving))
        end(one.link);
    room->giving.clear();
}

void Keeper::setPaces()
{
    const qint64 pace = m_host->playing() ? kGentle : 0;
    if (m_shelf)
        m_shelf->setGently(m_host->playing());
    const auto set = [pace](KeepLink* link, qint64& was) {
        // Only when it is another: setting it starts the counting again.
        if (link && std::exchange(was, pace) != pace) {
            QMetaObject::invokeMethod(link, [link, pace] { link->setPace(pace); }, Qt::QueuedConnection);
        }
    };
    for (const RoomPtr& one : std::as_const(m_rooms)) {
        set(one->getting, one->gettingPace);
        for (Giving& giving : one->giving)
            set(giving.link, giving.pace);
    }
}

// ---------------------------------------------------------------------------
// What the game does

std::function<bool(const QString& world)> KeeperHost::opened() const
{
    return [](const QString& world) { return !WorldSpace::heldByPortal(world) && WorldSpace::lockOf(world) == WorldSpace::Lock::Held; };
}

namespace {

// What a look at the game's worlds says: which shared one is open, or that it is another (known, and no name).
struct Sight {
    bool known = false;
    QString world;
    // of another: its folder
    QString folder;
};
struct GivenWorld {
    QString folder;
    QDateTime given;  // to the game
    QString save;     // the newest state of it that was put away
};
// A note about a world that may lie among these and isn't this player's to open: of another account on this PC, or of
// a copy that can't be told for sure.
struct Doubt {
    QString note;
    QString home;
};
struct Scene {
    QHash<QString, GivenWorld> shared;
    QList<Doubt> doubts;
    QString worlds;
    bool shows = true;  // this Minecraft holds what it has open
};

QString plainPath(const QString& folder)
{
    const QString real = QFileInfo(folder).canonicalFilePath();
    return real.isEmpty() ? QDir::cleanPath(folder) : real;
}

QDateTime lockTime(const QString& world)
{
    const QFileInfo lock(world + QStringLiteral("/session.lock"));
    return lock.exists() ? lock.lastModified() : QDateTime();
}

// Everybody's friends may come into an ordinary world, and only those its owner chose into a shared one. So "ordinary"
// needs a sight of the other world that is open; not seeing a shared one open is no answer.
Sight lookOnce(const Scene& scene, const std::function<bool(const QString& world)>& opened)
{
    const auto& shared = scene.shared;
    for (auto it = shared.cbegin(); it != shared.cend(); ++it) {
        if (scene.shows && opened(it->folder))
            return { true, it.key(), {} };
    }
    if (scene.worlds.isEmpty())
        return {};
    QSet<QString> notPlain;
    for (const Doubt& one : scene.doubts) {
        const KeptWorld kept(one.note, one.home, scene.worlds);
        if (!kept.readable())
            return {};
        if (kept.taken() && !kept.playing().isEmpty())
            notPlain.insert(plainPath(kept.playing()));
    }
    QSet<QString> ours;
    // One that isn't where it was put was deleted, or has another name now and may be the one that is open. The land
    // tells: two worlds from different seeds are not the same.
    QList<qint64> away;
    for (const GivenWorld& one : shared) {
        ours.insert(plainPath(one.folder));
        if (!QFileInfo::exists(one.folder + QStringLiteral("/level.dat"))) {
            const WorldSpace::LevelFacts facts = one.save.isEmpty() ? WorldSpace::LevelFacts() : WorldSpace::readLevel(one.save);
            away.append(facts.valid ? facts.seed : 0);
        }
    }
    const auto isPlain = [&](const QString& world) {
        if (notPlain.contains(plainPath(world)))
            return false;
        if (away.isEmpty())
            return true;
        const WorldSpace::LevelFacts facts = WorldSpace::readLevel(world);
        return facts.valid && facts.seed != 0 && std::none_of(away.cbegin(), away.cend(), [&](qint64 seed) { return seed == 0 || seed == facts.seed; });
    };
    QStringList others;
    const auto folders = QDir(scene.worlds).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden);
    for (const QFileInfo& one : folders) {
        if (!ours.contains(plainPath(one.filePath())))
            others.append(one.filePath());
    }
    if (scene.shows) {
        const auto at = std::find_if(others.cbegin(), others.cend(), opened);
        return { at != others.cend() && isPlain(*at), {}, at != others.cend() ? *at : QString() };
    }
    // Older games hold nothing. They write the lock when they begin to open a world, which a big pack takes minutes for:
    // the world with the newest one is the one that is open.
    QString mine;
    QDateTime newest;
    QDateTime given;
    bool allGiven = true;
    for (auto it = shared.cbegin(); it != shared.cend(); ++it) {
        if (const QDateTime at = lockTime(it->folder); at.isValid() && (!newest.isValid() || at > newest)) {
            newest = at;
            mine = it.key();
        }
        allGiven = allGiven && it->given.isValid();
        if (!given.isValid() || it->given > given)
            given = it->given;
    }
    QString other;
    QDateTime another;
    for (const QString& one : std::as_const(others)) {
        if (const QDateTime at = lockTime(one); at.isValid() && (!another.isValid() || at > another)) {
            another = at;
            other = one;
        }
    }
    if (newest.isValid() && (!another.isValid() || newest >= another))
        return { true, mine, {} };
    // A time that is still to come was not written by this game.
    const bool since = another.isValid() && (!given.isValid() || another > given) && another <= QDateTime::currentDateTime().addSecs(60);
    return { allGiven && since && isPlain(other), {}, other };
}

qint64 bornAt(const QString& folder)
{
    const QDateTime born = QFileInfo(folder).birthTime();
    return born.isValid() ? born.toMSecsSinceEpoch() : 0;
}

}  // namespace

void Keeper::worldEntered(const QString& instanceId)
{
    m_entered.insert(instanceId);
    tellApart(instanceId, 0);
    // Whoever plays hears why nobody comes in when it takes longer than anybody would wait for.
    QTimer::singleShot(12'000, this, [this, instanceId] {
        if (m_entered.contains(instanceId) && m_unknownOpen.contains(instanceId))
            emit cannotTell(instanceId);
    });
}

// `pause`: how long it waited since it looked the last time, 0 for the first.
void Keeper::tellApart(const QString& instanceId, int pause)
{
    const auto all = m_host->instances();
    const auto at = std::find_if(all.cbegin(), all.cend(), [&](const KeeperHost::Instance& one) { return one.id == instanceId; });
    const QString worlds = at == all.cend() ? QString() : at->game + QStringLiteral("/saves");
    QString minecraft = m_host->gameOf(instanceId).minecraft;
    QHash<QString, GivenWorld> shared;
    QList<Doubt> doubts;
    bool looking = false;
    for (const RoomPtr& one : std::as_const(m_rooms)) {
        const bool withGame = one->drive && one->drive->taken && !one->drive->folder.isEmpty() && one->drive->where != KeptWorld::Where::Home;
        const bool here = one->instanceId == instanceId || (withGame && !worlds.isEmpty() && plainPath(one->drive->folder).startsWith(plainPath(worlds) + QLatin1Char('/')));
        // Its instance has another name now, and may be this one.
        const bool lost = !here && !one->instanceId.isEmpty() && std::none_of(all.cbegin(), all.cend(), [&](const KeeperHost::Instance& any) { return any.id == one->instanceId; });
        if (!here && !lost)
            continue;
        if (lost && withGame && !QFileInfo::exists(one->drive->folder)) {
            one->looking = true;
            looking = true;
        } else if (withGame) {
            const auto& save = one->drive->newest ? one->drive->newest : one->drive->evening;
            shared.insert(one->id, { one->drive->folder, QFileInfo(noteOf(one->id)).lastModified(), save ? save->world() : QString() });
            if (minecraft.isEmpty() && one->seen)
                minecraft = one->seen->game.minecraft;
        } else if (!one->drive || (one->drive->found && (one->starting || !one->drive->readable))) {
            looking = true;
        } else if (here && !one->drive->found && at != all.cend()) {
            // Its instance is there and its copy wasn't found in it, which may be so for a moment only.
            one->looking = true;
            doubts.append({ noteOf(one->id), homeIn(at->root, one->id) });
        }
    }
    // Somebody else on this PC may have left an evening here that isn't put away yet.
    if (const QString notes = m_host->notes(); !m_account.isEmpty() && at != all.cend()) {
        const auto accounts = QFileInfo(notes).dir().entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QFileInfo& account : accounts) {
            const bool own = account.fileName() == QFileInfo(notes).fileName();
            const auto files = QDir(account.filePath()).entryInfoList({ QStringLiteral("*.json") }, QDir::Files);
            for (const QFileInfo& file : files) {
                const QString id = file.completeBaseName();
                // One of this account that has no card, because what Portal keeps about it couldn't be read, counts as well.
                if (isWorldId(id) && !(own && m_rooms.contains(id)) && QFileInfo::exists(homeIn(at->root, id)))
                    doubts.append({ file.filePath(), homeIn(at->root, id) });
            }
        }
    }
    if (shared.isEmpty() && doubts.isEmpty() && !looking) {
        // It was asked before what is here, and now it is known: a world that isn't shared.
        ++m_openRound[instanceId];
        if (m_unknownOpen.remove(instanceId))
            emit openChanged(instanceId);
        if (!worlds.isEmpty() && !m_plainOpen.contains(instanceId))
            findFolder(instanceId, worlds, showsLock(minecraft), 0);
        return;
    }
    m_plainOpen.remove(instanceId);
    const int round = ++m_openRound[instanceId];
    const bool asked = m_unknownOpen.contains(instanceId);
    m_unknownOpen.insert(instanceId);
    if (!asked)
        emit openChanged(instanceId);
    if (looking) {
        // What is on the drive isn't known yet; it is in a moment.
        settleSoon();
        QTimer::singleShot(500, this, [this, instanceId, round, pause] {
            if (m_openRound.value(instanceId) == round)
                tellApart(instanceId, pause);
        });
        return;
    }
    auto* watcher = new QFutureWatcher<Sight>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, instanceId, round, pause, ids = shared.keys()] {
        watcher->deleteLater();
        if (m_openRound.value(instanceId) != round || m_stop->load())
            return;
        const Sight seen = watcher->future().resultCount() > 0 ? watcher->result() : Sight();
        if (!seen.known) {
            const int next = std::clamp(pause * 2, 2000, 15'000);
            QTimer::singleShot(next, this, [this, instanceId, round, next] {
                if (m_openRound.value(instanceId) == round)
                    tellApart(instanceId, next);
            });
            return;
        }
        for (const RoomPtr& one : std::as_const(m_rooms)) {
            if (one->instanceId != instanceId && !ids.contains(one->id))
                continue;
            // Another world is open, so this one isn't about to be: it goes back when it was never opened.
            one->starting = false;
            if (one->id != seen.world)
                continue;
            one->instanceId = instanceId;
            one->open = true;
            one->clean = one->stopped = one->crashed = false;
            one->problem.clear();
        }
        m_unknownOpen.remove(instanceId);
        if (seen.world.isEmpty() && !seen.folder.isEmpty())
            m_plainOpen.insert(instanceId, { QFileInfo(seen.folder).fileName(), bornAt(seen.folder), WorldSpace::readLevel(seen.folder).name });
        touched();
        settleSoon();
        emit openChanged(instanceId);
    });
    // Beside the queue: friends wait at the door, and another world may be being saved.
    watcher->setFuture(QtConcurrent::run([scene = Scene{ shared, doubts, worlds, showsLock(minecraft) }, opened = m_host->opened(), stop = m_stop, tries = pause == 0 ? 40 : 1] {
        Sight seen;
        for (int i = 0; i < tries && !stop->load(); i++) {
            seen = lookOnce(scene, opened);
            if (seen.known)
                break;
            if (i + 1 < tries)
                QThread::msleep(i < 5 ? 100 : 250);
        }
        return seen;
    }));
}

void Keeper::findFolder(const QString& instanceId, const QString& worlds, bool shows, int pause)
{
    const int round = m_openRound.value(instanceId);
    auto* watcher = new QFutureWatcher<Plain>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, instanceId, worlds, shows, round, pause] {
        watcher->deleteLater();
        if (m_openRound.value(instanceId) != round || !m_entered.contains(instanceId) || m_stop->load())
            return;
        const Plain seen = watcher->future().resultCount() > 0 ? watcher->result() : Plain();
        if (seen.folder.isEmpty()) {
            const int next = std::clamp(pause * 2, 2000, 15'000);
            QTimer::singleShot(next, this, [this, instanceId, worlds, shows, round, next] {
                if (m_openRound.value(instanceId) == round && m_entered.contains(instanceId))
                    findFolder(instanceId, worlds, shows, next);
            });
            return;
        }
        m_plainOpen.insert(instanceId, seen);
        emit openChanged(instanceId);
    });
    watcher->setFuture(QtConcurrent::run([scene = Scene{ {}, {}, worlds, shows }, opened = m_host->opened(), stop = m_stop, tries = pause == 0 ? 20 : 1] {
        for (int i = 0; i < tries && !stop->load(); i++) {
            if (const Sight seen = lookOnce(scene, opened); seen.known && !seen.folder.isEmpty())
                return Plain{ QFileInfo(seen.folder).fileName(), bornAt(seen.folder), WorldSpace::readLevel(seen.folder).name };
            if (i + 1 < tries)
                QThread::msleep(i < 5 ? 100 : 250);
        }
        return Plain();
    }));
}

void Keeper::worldLeft(const QString& instanceId)
{
    m_entered.remove(instanceId);
    ++m_openRound[instanceId];
    m_plainOpen.remove(instanceId);
    m_unknownOpen.remove(instanceId);
    for (const RoomPtr& one : std::as_const(m_rooms)) {
        if (one->instanceId != instanceId || !std::exchange(one->open, false))
            continue;
        one->clean = true;
        // A game that dies says the same first, and a moment later it is gone.
        one->notBefore = nowMs() + 2500;
        one->looking = true;
    }
    touched();
    settleSoon();
    emit openChanged(instanceId);
}

void Keeper::gameStopped(const QString& instanceId, bool crashed)
{
    m_entered.remove(instanceId);
    ++m_openRound[instanceId];
    m_plainOpen.remove(instanceId);
    m_unknownOpen.remove(instanceId);
    for (const RoomPtr& one : std::as_const(m_rooms)) {
        if (one->instanceId != instanceId)
            continue;
        const bool was = std::exchange(one->open, false) || one->clean || one->busy;
        one->starting = false;
        one->stopped = true;
        if (crashed && was) {
            one->crashed = true;
            one->clean = false;
        }
        one->looking = true;
    }
    touched();
    settleSoon();
    emit openChanged(instanceId);
}

void Keeper::startFailed(const QString& world, const QString& why)
{
    if (const RoomPtr one = room(world); one && one->starting) {
        one->starting = false;
        one->stopped = true;
        one->problem = why;
        one->looking = true;
        touched();
        settleSoon();
    }
}

void Keeper::visiting(const QString& hostId)
{
    for (const RoomPtr& one : std::as_const(m_rooms)) {
        if (one->seen && one->seen->out && one->seen->out->id == hostId && hostId != m_account) {
            one->wasWith = nowMs();
            one->wasWithName = one->seen->out->name;
        }
    }
}

Keeper::Open Keeper::openIn(const QString& instanceId) const
{
    Open out;
    if (m_unknownOpen.contains(instanceId) || (!m_listed && !m_account.isEmpty())) {
        out.known = false;
        return out;
    }
    for (const RoomPtr& one : std::as_const(m_rooms)) {
        if (one->instanceId != instanceId || !one->open)
            continue;
        // Shared, and not theirs to open to anybody: begun without the service, or it doesn't know yet that it is still here.
        const bool ours = !one->over && one->saidHere && one->drive && one->drive->taken && !one->drive->taken->alone;
        out.known = ours;
        out.world = one->id;
        return out;
    }
    const Plain plain = m_plainOpen.value(instanceId);
    out.folder = plain.folder;
    out.born = plain.born;
    out.name = plain.name;
    return out;
}

bool Keeper::lets(const QString& world, const QString& account) const
{
    const RoomPtr one = room(world);
    return one && !one->over && one->seen && one->seen->lets(account);
}

// ---------------------------------------------------------------------------
// What the player does

QString Keeper::share(const QString& instanceId, const QString& folder, const QString& name, const Told& then, const QMap<QString, bool>& people)
{
    const auto all = m_host->instances();
    const auto at = std::find_if(all.cbegin(), all.cend(), [&](const KeeperHost::Instance& one) { return one.id == instanceId; });
    if (at == all.cend() || !m_available || !m_host->online()) {
        then(tr("Portal can't be reached right now. Sharing a world needs it once, at the beginning."));
        return {};
    }
    // Two of one folder would both wait for it, and one of them for ever.
    if (std::any_of(m_rooms.cbegin(), m_rooms.cend(), [&](const RoomPtr& other) {
            return other->instanceId == instanceId && !other->calledOff && !other->leaving && other->sharing.compare(folder, Qt::CaseInsensitive) == 0;
        })) {
        then(tr("This world is being shared already."));
        return {};
    }
    const auto one = std::make_shared<Room>();
    one->id = word(freshRandom());
    one->instanceId = instanceId;
    one->key = word(freshRandom());
    one->sharing = folder;
    one->told = QJsonObject{ { QStringLiteral("name"), name } };
    one->toldService = false;
    one->sharedTold = then;
    one->chosen = people;
    m_rooms.insert(one->id, one);
    SaveList about;
    about.world = one->id;
    const QString home = homeIn(at->root, one->id);
    work(
        one, WorldHere::Doing::Saving,
        [about, home, key = one->key, note = noteOf(one->id), worlds = at->game + QStringLiteral("/saves"), world = at->game + QStringLiteral("/saves/") + folder, needs = m_host->needsOf(instanceId),
         look = watch(one)]() mutable -> QString {
            if (WorldSpace::lockOf(world) == WorldSpace::Lock::Held)
                return tr("The world is open in Minecraft. Leave it first.");
            if (!QDir().mkpath(home) || !KeptFile::save(home + QStringLiteral("/here"), key.toLatin1()).isEmpty())
                return tr("Portal can't write into this instance's folder.");
            about.game = writeNeeds(needs());
            KeptWorld kept(note, home, worlds);
            const auto made = kept.first(world, about, look);
            if (!made)
                return made.error();
            if (!made->damage.isEmpty())
                return tr("Something is wrong with this world, so it can't be shared yet: %1").arg(made->damage.first());
            return {};
        },
        [this, one](const QString& problem) {
            // Called off in the middle, there is only something to clear away.
            if (one->calledOff)
                return;
            if (problem.isEmpty()) {
                write(one);
                return;
            }
            const Told told = std::exchange(one->sharedTold, {});
            one->over = true;
            remove(one);
            if (told)
                told(problem);
        });
    return one->id;
}

void Keeper::unshare(const QString& world)
{
    const RoomPtr one = room(world);
    if (!one || one->sharing.isEmpty() || one->calledOff || one->leaving)
        return;
    one->calledOff = true;
    one->sharedTold = {};
    one->chosen.clear();
    one->halt->store(true);
    one->notBefore = 0;
    one->problem.clear();
    write(one);
    touched();
    settleSoon();
}

namespace {
Account::Callback plainly(const Keeper::Told& then)
{
    return [then](const Reply& reply) {
        if (then)
            then(reply.ok ? QString() : reply.message.isEmpty() ? Keeper::tr("Portal can't be reached right now.") : reply.message);
    };
}
}  // namespace

void Keeper::let(const QString& world, const QString& who, bool carries, const Told& then)
{
    if (const RoomPtr one = room(world); one && one->chosen.remove(who) > 0)
        write(one);
    say({ { QStringLiteral("t"), QStringLiteral("keep.let") },
          { QStringLiteral("world"), world },
          { QStringLiteral("who"), who },
          { QStringLiteral("may"), carries ? QStringLiteral("carry") : QStringLiteral("play") } },
        plainly(then));
}

void Keeper::unlet(const QString& world, const QString& who, const Told& then)
{
    if (const RoomPtr one = room(world); one && one->chosen.remove(who) > 0)
        write(one);
    // Here at once, whatever the service says and when: nobody stays in a world they were taken off.
    if (const RoomPtr one = room(world); one && one->seen) {
        one->seen->people.removeIf([&](const SharedWorld::Member& member) { return member.id == who; });
        const auto links = one->giving;
        for (auto it = links.cbegin(); it != links.cend(); ++it) {
            if (it->who == who && it->link)
                QMetaObject::invokeMethod(it->link.data(), &KeepLink::hangUp, Qt::QueuedConnection);
        }
        if (one->open)
            emit openChanged(one->instanceId);
        touched();
    }
    say({ { QStringLiteral("t"), QStringLiteral("keep.unlet") }, { QStringLiteral("world"), world }, { QStringLiteral("who"), who } }, plainly(then));
}

void Keeper::agree(const QString& world, bool yes, bool carries, const Told& then)
{
    say({ { QStringLiteral("t"), QStringLiteral("keep.agree") },
          { QStringLiteral("world"), world },
          { QStringLiteral("yes"), yes },
          { QStringLiteral("may"), carries ? QStringLiteral("carry") : QStringLiteral("play") } },
        plainly(then));
}

void Keeper::rename(const QString& world, const QString& name, const Told& then)
{
    say({ { QStringLiteral("t"), QStringLiteral("keep.name") }, { QStringLiteral("world"), world }, { QStringLiteral("name"), name } }, plainly(then));
}

void Keeper::end(const QString& world, const Told& then)
{
    if (const RoomPtr one = room(world); one && !one->sharing.isEmpty()) {
        unshare(world);
        if (then)
            then({});
        return;
    }
    // It becomes the owner's own world from what is on this PC, so the newest save has to be here first. Only when it lies in
    // no Google Drive, nobody can be reached who has it and this PC has none of it at all, waiting would be for nothing.
    if (const auto now = this->world(world); now && now->world.save && now->here.mark != now->world.save->mark
                                             && (now->card.is != WorldCard::Is::Missing || now->card.sealed || now->here.number > 0))
        return then(tr("The latest save of this world isn't on this PC yet."));
    say({ { QStringLiteral("t"), QStringLiteral("keep.end") }, { QStringLiteral("world"), world } }, [this, world, then](const Reply& reply) {
        plainly(then)(reply);
        if (!reply.ok)
            return;
        gone(world, QStringLiteral("ended"));
        // The owner's own world is simply a world again.
        keepAsOwn(world);
    });
}

void Keeper::setPlace(const QString& world, const QString& instanceId, const Told& then)
{
    const RoomPtr one = room(world);
    const auto all = m_host->instances();
    const auto to = std::find_if(all.cbegin(), all.cend(), [&](const KeeperHost::Instance& it) { return it.id == instanceId; });
    if (!one || one->busy || one->getting || to == all.cend() || one->open || one->starting)
        return then(tr("This world is busy. Try again in a moment."));
    if (one->instanceId == instanceId && one->drive && one->drive->found)
        return then({});
    struct Out {
        QString problem;
        QByteArray left;
    };
    const QString key = one->key.isEmpty() ? word(freshRandom()) : one->key;
    work(
        one, WorldHere::Doing::Checking,
        [all, id = one->id, was = one->instanceId, key, to = *to, note = noteOf(one->id)] {
            Out out;
            const QString home = homeIn(to.root, id);
            if (const auto from = locate(all, was, key, id)) {
                KeptWorld kept(note, homeIn(from->root, id), from->game + QStringLiteral("/saves"));
                if (!kept.readable() || kept.taken() || !kept.waiting().isEmpty() || kept.where() != KeptWorld::Where::Home) {
                    out.problem = tr("The last session in this world isn't saved yet.");
                    return out;
                }
                if (QFileInfo::exists(home) || !QDir().mkpath(QFileInfo(home).path()) || !QDir().rename(homeIn(from->root, id), home))
                    out.problem = tr("The world can't be moved to that instance. It is on another drive, or something has a file of it open.");
                return out;
            }
            // Its instance is gone, and the evening that was in it.
            {
                const KeptWorld kept(note, home, to.game + QStringLiteral("/saves"));
                if (kept.taken() && !kept.taken()->alone)
                    out.left = kept.taken()->random;
            }
            if (QFileInfo::exists(note) && !QFile::remove(note))
                out.problem = tr("Portal can't save its data about this world.");
            else if (!QDir().mkpath(home) || !KeptFile::save(home + QStringLiteral("/here"), key.toLatin1()).isEmpty())
                out.problem = tr("Portal can't write into this instance's folder.");
            return out;
        },
        [this, one, key, instanceId, then](const Out& out) {
            if (out.problem.isEmpty()) {
                one->key = key;
                one->instanceId = instanceId;
                one->looking = true;
                one->saidWant.clear();
                one->saidHave.clear();
                one->question.clear();
                one->damage.clear();
                one->problem.clear();
                if (!out.left.isEmpty())
                    one->asking = out.left;
                write(one);
            }
            then(out.problem);
        });
}

void Keeper::play(const QString& world, bool other)
{
    const RoomPtr one = room(world);
    if (!one || one->starting || one->open)
        return;
    one->wish = Wish::Play;
    one->wishedAt = nowMs();
    one->other = other && one->seen && one->seen->mine();
    one->notBefore = 0;
    one->problem.clear();
    settleSoon();
}

void Keeper::playUnseen(const QString& world)
{
    const RoomPtr one = room(world);
    if (!one || one->starting || one->open || !one->seen || !one->seen->mine())
        return;
    one->wish = m_host->online() ? Wish::Play : Wish::Unseen;
    one->wishedAt = nowMs();
    one->notBefore = 0;
    one->problem.clear();
    settleSoon();
}

void Keeper::goOnWithout(const QString& world, const Told& then)
{
    const RoomPtr one = room(world);
    if (!one || !one->seen || !one->drive || !one->drive->newest)
        return then(tr("The latest save of this world isn't on this PC yet."));
    say({ { QStringLiteral("t"), QStringLiteral("keep.without") },
          { QStringLiteral("world"), world },
          { QStringLiteral("mark"), word(one->drive->newest->mark) },
          { QStringLiteral("turn"), one->seen->turn },
          { QStringLiteral("lost"), one->seen->save && one->lost == one->seen->save->mark } },
        [then](const Reply& reply) {
            if (!reply.ok)
                return plainly(then)(reply);
            if (reply.body.value(QStringLiteral("done")).toBool())
                return then({});
            if (!reply.body.contains(QStringLiteral("until")))
                return then(tr("Someone has the latest save, or had it recently. You can't continue without it yet."));
            const auto until = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(reply.body.value(QStringLiteral("until")).toDouble()));
            then(tr("You can continue without it from %1.").arg(QLocale().toString(until, QLocale::ShortFormat)));
        });
}

void Keeper::bringBack(const QString& world, int batch, const Told& then)
{
    const RoomPtr one = room(world);
    if (!one || !one->seen || !one->seen->mine() || std::ranges::none_of(one->seen->aside, [&](const auto& aside) { return aside.batch == batch; }))
        return then(tr("That can't be put back any more."));
    say({ { QStringLiteral("t"), QStringLiteral("keep.undo") }, { QStringLiteral("world"), world }, { QStringLiteral("batch"), batch }, { QStringLiteral("turn"), one->seen->turn } }, plainly(then));
}

void Keeper::useEvening(const QString& world)
{
    if (const RoomPtr one = room(world); one && !one->question.isEmpty()) {
        one->question.clear();
        one->damage.clear();
        write(one);
        touched();
        settleSoon();
    }
}

void Keeper::leaveEvening(const QString& world)
{
    const RoomPtr one = room(world);
    if (!one || one->question.isEmpty() || one->busy || one->looking || !one->drive || !one->drive->taken)
        return;
    // Given back once the evening is safe as a world of its own.
    if (!one->drive->taken->alone)
        one->asking = one->drive->taken->random;
    ownEvening(one, {});
}

void Keeper::goBack(const QString& world, const QByteArray& mark)
{
    const RoomPtr one = room(world);
    if (!one || !one->seen || !one->seen->mine())
        return;
    one->wish = Wish::Back;
    one->wishedAt = nowMs();
    one->back = mark;
    one->notBefore = 0;
    settleSoon();
}

void Keeper::past(const QString& world, QObject* ctx, const std::function<void(const QList<Past>&)>& then)
{
    const RoomPtr one = room(world);
    if (!one || !one->drive)
        return then({});
    say({ { QStringLiteral("t"), QStringLiteral("keep.line") }, { QStringLiteral("world"), world } }, [one, then, guard = QPointer<QObject>(ctx)](const Reply& reply) {
        if (!guard || !one->drive)
            return;
        QList<Past> out;
        for (const auto& value : reply.body.value(QStringLiteral("line")).toArray()) {
            const QJsonObject row = value.toObject();
            const QByteArray mark = unword(row.value(QStringLiteral("mark")));
            if (one->drive->marks.contains(mark) && !one->drive->waiting.contains(mark)) {
                const QString who = row.value(QStringLiteral("who")).toString();
                out.append({ row.value(QStringLiteral("number")).toInt(), mark, one->seen ? one->seen->nameOf(who) : QString(), static_cast<qint64>(row.value(QStringLiteral("at")).toDouble()) });
            }
        }
        then(out);
    });
}

void Keeper::keepAsOwn(const QString& world)
{
    const RoomPtr one = room(world);
    if (!one || !one->over)
        return;
    // A sharing that was called off sees to that itself, and tries it now.
    if (one->calledOff) {
        one->notBefore = 0;
        return settleSoon();
    }
    if (one->busy || one->looking || !one->drive || one->drive->taken) {
        // What is under way is finished first; then this is asked again.
        QTimer::singleShot(one->open ? 5000 : 400, this, [this, world] { keepAsOwn(world); });
        settleSoon();
        return;
    }
    // Not to be seen right now is not the same as nothing.
    if (!one->drive->found || (!one->drive->newest && one->drive->unread)) {
        one->problem = one->drive->found ? QCoreApplication::translate("WorldKeep", "That state of the world isn't on this PC.") : tr("The instance isn't there any more.");
        one->looking = true;
        touched();
        return settleSoon();
    }
    // Without the newest one nothing is made of it and nothing goes: it may only be held for a moment.
    if (one->drive->closed > (one->drive->newest ? one->drive->newest->list.number : 0)) {
        later(one, tr("The newest save couldn't be read. Portal keeps trying."));
        QTimer::singleShot(static_cast<int>(std::max<qint64>(0, one->notBefore - nowMs())) + 400, this, [this, world] { keepAsOwn(world); });
        return;
    }
    if (!one->drive->newest)
        return remove(one);
    const QString name = one->seen ? one->seen->name : tr("World");
    struct Out {
        QString problem;
        QString folder;
        qint64 at = 0;
    };
    work(
        one, WorldHere::Doing::Saving,
        [open = opener(one), mark = one->drive->newest->mark, name, look = watch(one)] {
            const auto kept = open();
            const auto save = kept ? kept->save(mark) : std::nullopt;
            Out out;
            if (!save) {
                out.problem = tr("The instance isn't there any more.");
                return out;
            }
            out.at = WorldKeep::playedAt(*save);
            if (const auto made = kept->asOwnWorld(*save, name, look))
                out.folder = *made;
            else
                out.problem = made.error();
            return out;
        },
        [this, one, name, number = one->drive->newest->list.number, mark = one->drive->newest->mark](const Out& out) {
            if (!out.problem.isEmpty()) {
                one->problem = out.problem;
                return;
            }
            if (m_shelf)
                m_shelf->isOwn(one->id, out.folder, number, mark, out.at);
            emit news(QStringLiteral("kept"), one->id, name);
            remove(one);
        });
}

void Keeper::forget(const QString& world)
{
    const RoomPtr one = room(world);
    if (!one || !one->over)
        return;
    // Nothing looks at it any more, so there is nothing to wait for.
    if (one->calledOff && !one->busy)
        return remove(one);
    if (one->busy || one->looking || one->open || (one->drive && one->drive->taken)) {
        // What is under way is finished first; then this is asked again.
        QTimer::singleShot(one->open ? 5000 : 400, this, [this, world] { forget(world); });
        settleSoon();
        return;
    }
    remove(one);
}

void Keeper::letGo(const QString& world)
{
    const RoomPtr one = room(world);
    if (!one || one->busy || one->open || one->starting || one->over || !one->drive || !one->drive->taken || !one->drive->lost || !one->drive->waiting.isEmpty()
        || m_unknownOpen.contains(one->instanceId))
        return;
    // Whoever waits for it hears that it was for nothing.
    if (!one->drive->taken->alone)
        one->asking = one->drive->taken->random;
    write(one);
    work(
        one, WorldHere::Doing::Checking,
        [open = opener(one)] {
            const auto kept = open();
            return kept && kept->lost() && kept->forgetTaking();
        },
        [this, one](bool ok) {
            one->looking = true;
            one->notBefore = 0;
            if (ok) {
                one->problem.clear();
                return;
            }
            // It is there again, so it is out after all.
            one->asking.clear();
            write(one);
        });
}

void Keeper::again(const QString& world)
{
    if (const RoomPtr one = room(world)) {
        one->notBefore = 0;
        one->failures = 0;
        one->problem.clear();
        one->saidWant.clear();
        one->triedLines.clear();
        one->looking = true;
        one->lost.clear();
        one->fetchFrom = one->placeFrom = 0;
        one->saidWantKey = false;
        if (m_shelf)
            m_shelf->again();
        touched();
        settleSoon();
    }
}

// ---------------------------------------------------------------------------
// What is shown

WorldHere Keeper::hereOf(const Room& room) const
{
    WorldHere here;
    here.over = room.over;
    here.open = room.open;
    here.question = !room.question.isEmpty();
    here.driveless = m_shelf && m_drive->state() == GoogleDrive::State::None;
    here.lost = room.seen && room.seen->save && !room.lost.isEmpty() && room.lost == room.seen->save->mark;
    here.fetches = !here.lost && rightKey(room);
    here.doing = room.getting || room.fetching ? WorldHere::Doing::Getting : room.starting ? WorldHere::Doing::Starting : room.sharing.isEmpty() ? room.doing : WorldHere::Doing::Saving;
    if (room.instanceId.isEmpty())
        return here;
    here.place = room.drive && !room.drive->found ? WorldHere::Place::Gone : WorldHere::Place::There;
    if (!room.drive || !room.drive->found)
        return here;
    const Drive& drive = *room.drive;
    // Without its folder, what was put away of the evening still goes where it belongs.
    here.unclear = !drive.readable || (drive.where == KeptWorld::Where::Unclear && !(drive.lost && !drive.waiting.isEmpty()));
    here.gone = drive.lost && drive.waiting.isEmpty();
    if (drive.newest) {
        here.number = drive.newest->list.number;
        here.mark = drive.newest->mark;
    }
    here.taken = drive.taken.has_value();
    here.alone = drive.taken && drive.taken->alone;
    here.waiting = !drive.waiting.isEmpty() && !here.question;
    // Closed, and its evening isn't kept yet.
    if (here.taken && !here.open && !room.starting && !here.waiting && !here.question && !here.unclear && here.doing == WorldHere::Doing::Nothing)
        here.doing = WorldHere::Doing::Saving;
    return here;
}

Keeper::Shown Keeper::shown(const Room& room) const
{
    Shown out;
    if (room.seen)
        out.world = *room.seen;
    else {
        out.world.id = room.id;
        out.world.name = room.told.value(QStringLiteral("name")).toString();
        out.world.ownerId = m_account;
        out.world.may = SharedWorld::May::Owner;
    }
    out.here = hereOf(room);
    out.card = cardOf(out.world, out.here, m_account, m_host->device(), m_host->online() && m_available, nowMs());
    out.instanceId = out.here.place == WorldHere::Place::There ? room.instanceId : QString();
    out.progress = room.progress;
    out.problem = room.problem;
    out.damage = room.damage;
    if (room.progress > 0.01 && room.since.isValid() && room.since.elapsed() > 2000)
        out.secondsLeft = static_cast<qint64>(static_cast<double>(room.since.elapsed()) * (1.0 - room.progress) / room.progress / 1000.0);
    for (const Giving& one : std::as_const(room.giving)) {
        if (one.total <= 0 || !room.seen)
            continue;
        out.givingTo.append(one.who == m_account ? tr("your other PC") : room.seen->nameOf(one.who));
        const double part = static_cast<double>(one.done) / static_cast<double>(one.total);
        out.givingProgress = out.givingProgress < 0 ? part : std::min(out.givingProgress, part);
        // A moment has to pass before the speed says anything.
        const qint64 took = one.since.isValid() ? one.since.elapsed() : 0;
        if (took > 2000 && one.done > one.before)
            out.givingLeft = std::max(out.givingLeft, static_cast<qint64>(static_cast<double>(one.total - one.done) * static_cast<double>(took) / static_cast<double>(one.done - one.before) / 1000.0));
    }
    if (room.drive) {
        if (room.drive->where == KeptWorld::Where::WithGame && !room.drive->folder.isEmpty())
            out.folder = QFileInfo(room.drive->folder).fileName();
        out.folders = room.drive->folders;
        out.picture = room.drive->picture;
    }
    if (m_shelf && room.seen && room.seen->carries() && !room.over) {
        out.shelf = m_shelf->status(room.id);
        out.shelved = room.seen->placed;
        out.inDrive = m_drive->connected() && room.seen->save && m_shelf->covers(room.id, room.seen->save->mark);
        out.shelfless = room.seen->print.isEmpty();
    }
    out.unasked = room.unasked;
    out.sharing = !room.sharing.isEmpty();
    out.unsure = !room.instanceId.isEmpty() && (!room.drive || !room.drive->found || room.drive->unread || (room.over && out.sharing));
    return out;
}

QList<Keeper::Shown> Keeper::worlds() const
{
    QList<Shown> out;
    for (const RoomPtr& one : std::as_const(m_rooms)) {
        // On its way out, and only there still to be cleared away.
        if (!(one->calledOff || one->leaving) || !one->problem.isEmpty())
            out.append(shown(*one));
    }
    // The one played last first, and the same order every time.
    std::sort(out.begin(), out.end(), [](const Shown& a, const Shown& b) {
        const qint64 left = a.world.save ? a.world.save->at : 0;
        const qint64 right = b.world.save ? b.world.save->at : 0;
        return left != right ? left > right : a.world.id < b.world.id;
    });
    return out;
}

std::optional<Keeper::Shown> Keeper::world(const QString& id) const
{
    const RoomPtr one = room(id);
    return one ? std::optional(shown(*one)) : std::nullopt;
}

QList<Keeper::Shown> Keeper::in(const QString& instanceId) const
{
    QList<Shown> out;
    for (const RoomPtr& one : std::as_const(m_rooms)) {
        if (one->instanceId == instanceId)
            out.append(shown(*one));
    }
    return out;
}

QList<QStringList> Keeper::unreadIn(const QString& instanceId) const
{
    QList<QStringList> out;
    if (m_unread.isEmpty())
        return out;
    const auto all = m_host->instances();
    const auto at = std::find_if(all.cbegin(), all.cend(), [&](const KeeperHost::Instance& one) { return one.id == instanceId; });
    if (at == all.cend())
        return out;
    // Which instance it is in stands in the note as well, so its folder is looked for.
    for (auto it = m_unread.cbegin(); it != m_unread.cend(); ++it) {
        if (QFileInfo::exists(homeIn(at->root, it.key())))
            out.append(it.value());
    }
    return out;
}

bool Keeper::working() const
{
    return std::any_of(m_rooms.cbegin(), m_rooms.cend(), [this](const RoomPtr& one) {
        // While only this PC has the evening, closing Portal keeps it from the others.
        if (m_shelf && one->seen && one->seen->save && !one->seen->placed && one->madeHere == one->seen->save->mark && m_shelf->status(one->id).is == Shelf::Is::Going)
            return true;
        return one->doing == WorldHere::Doing::Saving || std::any_of(one->giving.cbegin(), one->giving.cend(), [](const Giving& giving) { return giving.total > 0; });
    });
}

bool Keeper::settled() const
{
    if (working())
        return false;
    return std::none_of(m_rooms.cbegin(), m_rooms.cend(), [this](const RoomPtr& one) {
        // Nothing of it is on this PC, or it is only about to be shared, and still the player's own where it always was.
        if (one->instanceId.isEmpty() || !one->sharing.isEmpty())
            return one->busy;
        if (one->busy || one->open || one->starting || one->stopped || one->looking || !one->drive)
            return true;
        // What waits for the player or for the line is kept, and that is all that can be done now.
        const bool stuck = !one->question.isEmpty() || !one->problem.isEmpty() || !m_host->online();
        return !stuck && (one->drive->taken || !one->drive->waiting.isEmpty());
    });
}

void Keeper::stopGiving(const QString& world)
{
    const RoomPtr one = room(world);
    if (!one || one->giving.isEmpty())
        return;
    // Their Portal asks again by itself; not in the same moment.
    one->givesFrom = nowMs() + 10 * 60 * 1000;
    for (const Giving& giving : std::as_const(one->giving)) {
        if (!giving.link)
            continue;
        giving.link->disconnect(this);
        QMetaObject::invokeMethod(giving.link.data(), &KeepLink::hangUp, Qt::QueuedConnection);
        giving.link->deleteLater();
    }
    one->giving.clear();
    setPaces();
    touched();
}

}  // namespace PortalAccount
