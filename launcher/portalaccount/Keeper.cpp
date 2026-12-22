// SPDX-License-Identifier: GPL-3.0-only
#include "Keeper.h"

#include <QCoreApplication>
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
#include <utility>

#include "KeepLink.h"
#include "KeptFile.h"
#include "worldkeep/KeepTalk.h"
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
constexpr int kMostGiving = 4;
// Whoever played along is asked to open it again for this long after the host had to go.
constexpr qint64 kHandOnFor = 20 * 60 * 1000;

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

// Asked again later: nothing was decided.
bool passing(const Reply& reply)
{
    return reply.status == 0 || reply.error == QLatin1String("slow_down") || reply.error == QLatin1String("timeout") || reply.error == QLatin1String("offline")
           || reply.status == 429 || reply.status >= 500;
}

QString ownName(const QString& name, qint64 at)
{
    return Keeper::tr("%1, evening of %2").arg(name, QLocale().toString(QDateTime::fromMSecsSinceEpoch(at).date(), QStringLiteral("d MMMM")));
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
        const auto rooms = m_rooms.values();
        for (const RoomPtr& one : rooms)
            settle(one);
        setPaces();
    });
    m_again.setSingleShot(true);
    connect(&m_again, &QTimer::timeout, this, &Keeper::settleSoon);
    connect(host, &KeeperHost::accountChanged, this, &Keeper::accountChanged);
    connect(host, &KeeperHost::lineChanged, this, &Keeper::lineChanged);
    connect(host, &KeeperHost::heard, this, &Keeper::heard);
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
    m_pool.clear();
    m_pool.waitForDone();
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
            } };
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
    const QJsonObject json{ { QStringLiteral("format"), 1 },
                            { QStringLiteral("world"), room->told },
                            { QStringLiteral("instance"), room->instanceId },
                            { QStringLiteral("key"), room->key },
                            { QStringLiteral("asking"), word(room->asking) },
                            { QStringLiteral("sharing"), room->sharing },
                            { QStringLiteral("question"), word(room->question) },
                            { QStringLiteral("damage"), QJsonArray::fromStringList(room->damage) },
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
    m_listed = false;
    m_available = false;
    ++m_line;
    touched();
    if (account.isEmpty())
        return;
    // What was here when Portal closed.
    auto* watcher = new QFutureWatcher<QHash<QString, QJsonObject>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, account] {
        watcher->deleteLater();
        if (m_account != account || m_stop->load())
            return;
        const auto notes = watcher->result();
        for (auto it = notes.cbegin(); it != notes.cend(); ++it) {
            const auto made = std::make_shared<Room>();
            made->id = it.key();
            made->told = it->value(QStringLiteral("world")).toObject();
            made->seen = SharedWorld::read(made->told);
            made->instanceId = it->value(QStringLiteral("instance")).toString();
            made->key = it->value(QStringLiteral("key")).toString();
            made->asking = unword(it->value(QStringLiteral("asking")));
            made->sharing = it->value(QStringLiteral("sharing")).toString();
            made->question = unword(it->value(QStringLiteral("question")));
            for (const auto& one : it->value(QStringLiteral("damage")).toArray())
                made->damage.append(one.toString());
            made->over = it->value(QStringLiteral("over")).toBool();
            m_rooms.insert(made->id, made);
        }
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
    watcher->setFuture(QtConcurrent::run(&m_pool, [folder = m_host->notes()] {
        QHash<QString, QJsonObject> out;
        const auto files = QDir(folder).entryInfoList({ QStringLiteral("*.place") }, QDir::Files);
        for (const QFileInfo& file : files) {
            const QString id = file.completeBaseName();
            KeptFile::State state = KeptFile::State::NotRead;
            const auto bytes = KeptFile::bytesOf(file.filePath(), &state);
            const QJsonObject json = bytes ? QJsonDocument::fromJson(*bytes).object() : QJsonObject();
            if (isWorldId(id) && json.value(QStringLiteral("format")).toInt() == 1)
                out.insert(id, json);
        }
        return out;
    }));
}

void Keeper::lineChanged()
{
    // What this PC has comes first, so nothing the service says is taken for new.
    if (!m_listed)
        return;
    const int line = ++m_line;
    for (const RoomPtr& one : std::as_const(m_rooms)) {
        one->fresh = false;
        one->looking = true;
        one->saidHere = false;
        one->saidHave.clear();
        one->saidWant.clear();
        one->triedLines.clear();
        one->offers.clear();
        one->notBefore = 0;
        one->failures = 0;
    }
    touched();
    if (!m_host->online())
        return;
    say({ { QStringLiteral("t"), QStringLiteral("keep.list") }, { QStringLiteral("device"), m_host->device() } }, [this, line](const Reply& reply) {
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
        if (!there.contains(one->id) && one->sharing.isEmpty() && !one->over)
            gone(one->id, QStringLiteral("ended"));
        // Shared before Portal closed, and the service never heard of it: it is told again.
    }
    touched();
    settleSoon();
}

void Keeper::take(const QJsonObject& json)
{
    const auto world = SharedWorld::read(json);
    if (!world)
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
    }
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
        if (one->drive && one->drive->newest && one->seen && one->seen->save && one->drive->newest->mark == one->seen->save->mark && one->giving.size() < kMostGiving)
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
    if (room->busy || m_stop->load() || m_rooms.value(room->id) != room)
        return;
    if (const qint64 wait = room->notBefore - nowMs(); wait > 0) {
        if (!m_again.isActive() || m_again.remainingTime() > wait)
            m_again.start(static_cast<int>(std::min<qint64>(wait, 60'000)) + 20);
        return;
    }
    if (room->instanceId.isEmpty())
        return;
    if (std::exchange(room->looking, false) || !room->drive)
        return look(room);
    if (!room->drive->found)
        return;
    if (!room->drive->readable || room->drive->where == KeptWorld::Where::Unclear) {
        // Another program may have the note open. Nothing is done until it can be read.
        room->looking = true;
        room->notBefore = nowMs() + 60'000;
        return settleSoon();
    }
    if (!room->sharing.isEmpty()) {
        if (!m_host->online() || !m_available || !room->drive->evening)
            return;
        const auto first = room->drive->evening;
        room->busy = true;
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
                const Told told = room->sharedTold;
                if (!reply.ok) {
                    if (passing(reply)) {
                        later(room, tr("Portal can't be reached right now. This world is shared as soon as it can."), reply.retryAfter);
                    } else {
                        // Nothing happened to the world: it is where it always was.
                        room->sharedTold = {};
                        remove(room);
                        if (told)
                            told(reply.message);
                    }
                    settleSoon();
                    return;
                }
                take(reply.body.value(QStringLiteral("world")).toObject());
                work(
                    room, WorldHere::Doing::Saving,
                    [open = opener(room), folder = room->sharing, mark] {
                        const auto kept = open();
                        return kept ? kept->begin(kept->worlds() + QLatin1Char('/') + folder, mark).problem : tr("The instance isn't there any more.");
                    },
                    [this, room, told](const QString& problem) {
                        if (!problem.isEmpty())
                            return later(room, problem);
                        room->sharing.clear();
                        room->sharedTold = {};
                        room->problem.clear();
                        room->failures = 0;
                        room->looking = true;
                        write(room);
                        if (told)
                            told({});
                    });
            });
        return;
    }
    if (room->drive->taken) {
        settleTaken(room);
        return;
    }
    settleFree(room);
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
        [all = m_host->instances(), id = room->id, instance = room->instanceId, key = room->key, open = opener(room), wanted, number, sharing = !room->sharing.isEmpty()] {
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
            out.waiting = kept->waiting();
            if (out.taken)
                out.untouched = kept->untouched();
            for (const WorldKeep::Kept& one : kept->all()) {
                out.marks.append(one.mark);
                out.numbers.insert(one.mark, one.list.number);
                if (sharing ? !out.evening : !out.waiting.isEmpty() && one.mark == out.waiting.constLast())
                    out.evening = std::make_shared<WorldKeep::Kept>(one);
                // The one the service means; until it is here, the newest before it.
                if (!out.waiting.contains(one.mark) && !sharing && (one.mark == wanted || (one.list.number <= number && !out.newest)))
                    out.newest = std::make_shared<WorldKeep::Kept>(one);
            }
            if (const auto& has = out.newest ? out.newest : out.evening) {
                const QString picture = has->world() + QStringLiteral("/icon.png");
                if (QFileInfo::exists(picture))
                    out.picture = picture;
            }
            return out;
        },
        [this, room](const Drive& drive) {
            room->drive = drive;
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
                    room->problem = tr("The others went on without this evening. It becomes a world of your own when you leave it.");
                room->saidHere = true;
                emit openChanged(room->instanceId);
                touched();
                settleSoon();
            });
        return true;
    }
    if (!room->question.isEmpty() && !room->over)
        return true;
    if (room->over) {
        // Never opened: there is no evening in it, so it goes back beside the others.
        if (drive.untouched)
            putAway(room);
        else if (drive.where == KeptWorld::Where::WithGame)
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
                    return later(room, tr("Portal can't write its note about this world."));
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
                    return ownEvening(room, tr("The others went on without this evening."));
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
                    // The service noted this copy with it.
                    room->saidHave = mark;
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
            return kept ? kept->giveUp(name) : tr("The instance isn't there any more.");
        },
        [this, room, name, why, was = room->drive ? room->drive->where : KeptWorld::Where::WithGame](const QString& problem) {
            room->looking = true;
            if (!problem.isEmpty())
                return later(room, problem);
            room->question.clear();
            room->damage.clear();
            room->problem = why;
            room->failures = 0;
            write(room);
            if (was == KeptWorld::Where::WithGame)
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
            room->problem = tr("Somebody else played it too. This evening becomes a world of your own when you leave it.");
        else
            ownEvening(room, tr("Somebody else played it while Portal couldn't be reached."));
        touched();
    };
    if (!room->seen || !room->seen->save || room->seen->out || room->seen->save->mark != taken.from)
        return late();
    const QByteArray random = freshRandom();
    room->asking = random;
    write(room);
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
                        return later(room, tr("Portal can't write its note about this world."));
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
        if (world.out) {
            room->wish = Wish::None;
            emit news(QStringLiteral("taken"), room->id, world.out->name);
        } else if (complete && world.carries()) {
            return takeOut(room);
        } else {
            room->wish = Wish::None;
            room->problem = tr("The newest state of the world isn't on this PC yet.");
            touched();
        }
    } else if (room->wish != Wish::None) {
        room->wish = Wish::None;
        touched();
    }
    if (!online || !world.carries() || !world.save)
        return;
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
                        room->problem = tr("Your things in this world are from another Minecraft version. Join once while somebody else plays it, and they are brought up to date.");
                        break;
                    case WorldKeep::HostTrouble::Unreadable:
                        room->problem = tr("Portal can't read who the last host of this world was, so it wasn't opened. Everybody would have woken up with somebody else's things.");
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
                        if (room->starting && !room->open && room->drive && room->drive->taken && room->drive->taken->random == random) {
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
                return tr("That state of the world isn't on this PC.");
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
        work(
            room, WorldHere::Doing::Nothing,
            [open = opener(room), line, first, name = room->seen ? room->seen->name : tr("World")] {
                QStringList own;
                const auto kept = open();
                if (!kept)
                    return own;
                const KeptWorld::Tidied tidied = kept->tidy(line);
                for (const WorldKeep::Kept& one : tidied.strangers) {
                    // Older than the service remembers: it can't be told, so it stays.
                    if (one.list.number < first)
                        continue;
                    const QString title = ownName(name, QFileInfo(one.folder).lastModified().toMSecsSinceEpoch());
                    if (kept->asOwnWorld(one, title)) {
                        kept->drop(one);
                        own.append(title);
                    }
                }
                return own;
            },
            [this, room](const QStringList& own) {
                room->looking = true;
                for (const QString& name : own)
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
    if (room->getting || room->busy || room->saidWant == room->seen->save->mark)
        return;
    room->saidWant = room->seen->save->mark;
    say({ { QStringLiteral("t"), QStringLiteral("keep.want") }, { QStringLiteral("world"), room->id } });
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
    if (room->getting || !room->seen || !room->seen->save || !room->seen->carries() || !room->drive->found || !room->drive->readable
        || room->drive->marks.contains(room->seen->save->mark) || room->triedLines.contains(line))
        return;
    room->triedLines.append(line);
    WorldKeep::KeepTaker::Ask ask;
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
                link->deleteLater();
                touched();
                if (state == State::Whole)
                    return got(room, list);
                if (state == State::NoRoom) {
                    room->problem = tr("There isn't enough room on this drive for the newest state. %1 more would do.").arg(QLocale().formattedDataSize(roomMissing));
                    return;
                }
                if (state == State::NotKept) {
                    room->problem = tr("The drive didn't take the newest state of this world.");
                } else if (reason == QLatin1String("unreachable")) {
                    room->problem = tr("Your PC and the one of %1 could not reach each other. A phone's hotspot or another network often works.")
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
    if (!room->seen || !room->seen->save || !room->drive || !room->drive->newest || room->drive->newest->mark != room->seen->save->mark || room->giving.size() >= kMostGiving || nowMs() < room->givesFrom
        || !note.contains(QLatin1String("\"offer\"")))
        return;
    const bool may = who == m_account || who == room->seen->ownerId
                     || std::any_of(room->seen->people.cbegin(), room->seen->people.cend(), [&](const SharedWorld::Member& one) { return one.id == who && one.carries && one.agreed; });
    if (!may)
        return;
    KeepLink* made = KeepLink::make(KeepLink::Side::Called, m_points, std::make_unique<WorldKeep::KeepGiver>(QList<WorldKeep::Kept>{ *room->drive->newest }));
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
    for (const Giving& one : std::as_const(room->giving))
        end(one.link);
    room->giving.clear();
}

void Keeper::setPaces()
{
    const qint64 pace = m_host->playing() ? kGentle : 0;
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

void Keeper::worldEntered(const QString& instanceId)
{
    m_entered.insert(instanceId);
    struct Folder {
        QString path;
        bool shows = true;
    };
    QHash<QString, Folder> folders;
    bool looking = false;
    for (const RoomPtr& one : std::as_const(m_rooms)) {
        if (one->instanceId != instanceId)
            continue;
        if (one->drive && one->drive->taken && !one->drive->folder.isEmpty())
            folders.insert(one->id, { one->drive->folder, !one->seen || showsLock(one->seen->game.minecraft) });
        else if (!one->drive || one->starting)
            looking = true;
    }
    if (folders.isEmpty() && !looking) {
        // It was asked before what is here, and now it is known: a world that isn't shared.
        if (m_unknownOpen.remove(instanceId))
            emit openChanged(instanceId);
        return;
    }
    const int round = ++m_openRound[instanceId];
    m_unknownOpen.insert(instanceId);
    emit openChanged(instanceId);
    if (looking) {
        // What is on the drive isn't known yet; it is in a moment.
        settleSoon();
        QTimer::singleShot(500, this, [this, instanceId, round] {
            if (m_openRound.value(instanceId) == round)
                worldEntered(instanceId);
        });
        return;
    }
    auto* watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, instanceId, round] {
        watcher->deleteLater();
        if (m_openRound.value(instanceId) != round || m_stop->load())
            return;
        const QString open = watcher->result();
        for (const RoomPtr& one : std::as_const(m_rooms)) {
            if (one->instanceId != instanceId)
                continue;
            // Another world is open, so this one isn't about to be: it goes back when it was never opened.
            one->starting = false;
            if (one->id != open)
                continue;
            one->open = true;
            one->clean = one->stopped = one->crashed = false;
            one->problem.clear();
        }
        m_unknownOpen.remove(instanceId);
        touched();
        settleSoon();
        emit openChanged(instanceId);
    });
    // Beside the queue: friends wait at the door, and another world may be being saved.
    watcher->setFuture(QtConcurrent::run([folders, stop = m_stop] {
        for (int i = 0; i < 40 && !stop->load(); i++) {
            for (auto it = folders.cbegin(); it != folders.cend(); ++it) {
                if (WorldSpace::lockOf(it->path) == WorldSpace::Lock::Held)
                    return it.key();
            }
            // Older games hold nothing, and write the lock when they open the world.
            for (auto it = folders.cbegin(); i > 4 && it != folders.cend(); ++it) {
                const QFileInfo lock(it->path + QStringLiteral("/session.lock"));
                if (!it->shows && lock.exists() && lock.lastModified().secsTo(QDateTime::currentDateTime()) < 60)
                    return it.key();
            }
            QThread::msleep(i < 5 ? 100 : 250);
        }
        return QString();
    }));
}

void Keeper::worldLeft(const QString& instanceId)
{
    m_entered.remove(instanceId);
    ++m_openRound[instanceId];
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
    if (m_unknownOpen.contains(instanceId) || (!m_listed && !m_account.isEmpty()))
        return { false, {} };
    for (const RoomPtr& one : std::as_const(m_rooms)) {
        if (one->instanceId != instanceId || !one->open)
            continue;
        // Shared, and not theirs to open to anybody: begun without the service, or it doesn't know yet that it is still here.
        const bool ours = !one->over && one->saidHere && one->drive && one->drive->taken && !one->drive->taken->alone;
        return { ours, one->id };
    }
    return {};
}

bool Keeper::lets(const QString& world, const QString& account) const
{
    const RoomPtr one = room(world);
    return one && !one->over && one->seen && one->seen->lets(account);
}

// ---------------------------------------------------------------------------
// What the player does

QString Keeper::share(const QString& instanceId, const QString& folder, const QString& name, const Told& then)
{
    const auto all = m_host->instances();
    const auto at = std::find_if(all.cbegin(), all.cend(), [&](const KeeperHost::Instance& one) { return one.id == instanceId; });
    if (at == all.cend() || !m_available || !m_host->online()) {
        then(tr("Portal can't be reached right now. Sharing a world needs it once, at the beginning."));
        return {};
    }
    const auto one = std::make_shared<Room>();
    one->id = word(freshRandom());
    one->instanceId = instanceId;
    one->key = word(freshRandom());
    one->sharing = folder;
    one->told = QJsonObject{ { QStringLiteral("name"), name } };
    one->sharedTold = then;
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
    say({ { QStringLiteral("t"), QStringLiteral("keep.let") },
          { QStringLiteral("world"), world },
          { QStringLiteral("who"), who },
          { QStringLiteral("may"), carries ? QStringLiteral("carry") : QStringLiteral("play") } },
        plainly(then));
}

void Keeper::unlet(const QString& world, const QString& who, const Told& then)
{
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
                    out.problem = tr("An evening in this world isn't put away yet.");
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
                out.problem = tr("Portal can't write its note about this world.");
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
    one->notBefore = 0;
    one->problem.clear();
    settleSoon();
}

void Keeper::goOnWithout(const QString& world, const Told& then)
{
    const RoomPtr one = room(world);
    if (!one || !one->seen || !one->drive || !one->drive->newest)
        return then(tr("The newest state of the world isn't on this PC yet."));
    say({ { QStringLiteral("t"), QStringLiteral("keep.without") },
          { QStringLiteral("world"), world },
          { QStringLiteral("mark"), word(one->drive->newest->mark) },
          { QStringLiteral("turn"), one->seen->turn } },
        [then](const Reply& reply) {
            if (!reply.ok)
                return plainly(then)(reply);
            if (reply.body.value(QStringLiteral("done")).toBool())
                return then({});
            const auto until = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(reply.body.value(QStringLiteral("until")).toDouble()));
            then(tr("You can go on without it from %1.").arg(QLocale().toString(until, QLocale::ShortFormat)));
        });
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
    if (one->busy || one->looking || !one->drive || one->drive->taken) {
        // What is under way is finished first; then this is asked again.
        QTimer::singleShot(one->open ? 5000 : 400, this, [this, world] { keepAsOwn(world); });
        settleSoon();
        return;
    }
    if (!one->drive->newest)
        return remove(one);
    const QString name = one->seen ? one->seen->name : tr("World");
    work(
        one, WorldHere::Doing::Saving,
        [open = opener(one), mark = one->drive->newest->mark, name, look = watch(one)] {
            const auto kept = open();
            const auto save = kept ? kept->save(mark) : std::nullopt;
            if (!save)
                return tr("The instance isn't there any more.");
            const auto made = kept->asOwnWorld(*save, name, look);
            return made ? QString() : made.error();
        },
        [this, one, name](const QString& problem) {
            if (!problem.isEmpty()) {
                one->problem = problem;
                return;
            }
            emit news(QStringLiteral("own"), one->id, name);
            remove(one);
        });
}

void Keeper::forget(const QString& world)
{
    if (const RoomPtr one = room(world); one && one->over && !one->busy && !one->looking && !one->open && !(one->drive && one->drive->taken))
        remove(one);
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
    here.doing = room.getting ? WorldHere::Doing::Getting : room.starting ? WorldHere::Doing::Starting : room.sharing.isEmpty() ? room.doing : WorldHere::Doing::Saving;
    if (room.instanceId.isEmpty())
        return here;
    here.place = room.drive && !room.drive->found ? WorldHere::Place::Gone : WorldHere::Place::There;
    if (!room.drive || !room.drive->found)
        return here;
    const Drive& drive = *room.drive;
    here.unclear = !drive.readable || drive.where == KeptWorld::Where::Unclear;
    if (drive.newest) {
        here.number = drive.newest->list.number;
        here.mark = drive.newest->mark;
    }
    here.taken = drive.taken.has_value();
    here.alone = drive.taken && drive.taken->alone;
    here.waiting = !drive.waiting.isEmpty() && !here.question;
    // Closed, and its evening isn't kept yet.
    if (here.taken && !here.open && !room.starting && !here.waiting && !here.question && here.doing == WorldHere::Doing::Nothing)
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
        out.picture = room.drive->picture;
    }
    return out;
}

QList<Keeper::Shown> Keeper::worlds() const
{
    QList<Shown> out;
    for (const RoomPtr& one : std::as_const(m_rooms))
        out.append(shown(*one));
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

bool Keeper::working() const
{
    return std::any_of(m_rooms.cbegin(), m_rooms.cend(), [](const RoomPtr& one) {
        return one->doing == WorldHere::Doing::Saving || std::any_of(one->giving.cbegin(), one->giving.cend(), [](const Giving& giving) { return giving.total > 0; });
    });
}

bool Keeper::settled() const
{
    if (working())
        return false;
    return std::none_of(m_rooms.cbegin(), m_rooms.cend(), [this](const RoomPtr& one) {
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
