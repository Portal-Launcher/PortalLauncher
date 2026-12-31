// SPDX-License-Identifier: GPL-3.0-only
#include "EveningKeeper.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QThread>
#include <QtConcurrentRun>

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceList.h"
#include "LaunchController.h"
#include "PrivateServers.h"
#include "home/HomeRecorder.h"
#include "launch/LaunchTask.h"
#include "launch/LogModel.h"
#include "lifetime/LifeKeeper.h"
#include "lifetime/Traits.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/World.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "portalaccount/Service.h"
#include "portalaccount/Worlds.h"
#include "settings/SettingsObject.h"
#include "stats/GameStats.h"
#include "ui/shell/FriendsPlayers.h"

namespace Portal::Evenings {

namespace {

// As long as the helper takes to name everybody again.
constexpr int kLookAround = 60 * 1000;
// Not while the first window is being put together, and not while the instances are being read.
constexpr int kBackAfter = 25 * 1000;

QString plain(const QString& id)
{
    return QString(id).remove(QLatin1Char('-')).toLower();
}

struct Own {
    QSet<QString> ids;
    QStringList names;
};

Own own()
{
    Own out;
    AccountList* accounts = APPLICATION->accounts();
    for (int i = 0; accounts && i < accounts->count(); ++i) {
        const MinecraftAccountPtr account = accounts->at(i);
        if (!account || !account->hasProfile())
            continue;
        out.ids.insert(plain(account->profileId()));
        out.names.append(account->profileName());
    }
    return out;
}

bool isFriend(const QString& id)
{
    if (!PortalAccount::Service::available())
        return false;
    return PortalAccount::Service::get()->people().find(id) != nullptr;
}

// Never a private one, and none at all while nobody can say which those are.
bool hidden(const QString& address)
{
    return PrivateServers::Store::get().hidesHost(address);
}

QList<WorldThere> worldsIn(const QString& game)
{
    QList<WorldThere> out;
    for (const QFileInfo& entry : QDir(game + QStringLiteral("/saves")).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        World world(entry);
        if (!world.isValid())
            continue;
        world.loadMetadata();
        const QDateTime made = entry.birthTime();
        out.append({ entry.fileName(), world.name().isEmpty() ? entry.fileName() : world.name(), world.lastPlayed().toMSecsSinceEpoch(), made.isValid() ? made.toMSecsSinceEpoch() : 0 });
    }
    return out;
}

QString rootOf(const QString& instanceId)
{
    const auto* instance = qobject_cast<MinecraftInstance*>(APPLICATION->instances()->getInstanceById(instanceId));
    return instance ? instance->gameRoot() : QString();
}

bool anyUp()
{
    InstanceList* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); ++i) {
        if (list->at(i)->isRunning())
            return true;
    }
    return false;
}

}  // namespace

EveningKeeper* EveningKeeper::get()
{
    static QPointer<EveningKeeper> made;
    if (!made)
        made = new EveningKeeper(qApp);
    return made;
}

EveningKeeper::EveningKeeper(QObject* parent) : QObject(parent), m_book(QDir(APPLICATION->dataRoot()).filePath(QStringLiteral("portal-evenings.json")))
{
    m_reader.setMaxThreadCount(1);
    m_reader.setThreadPriority(QThread::LowPriority);
    m_writer.setMaxThreadCount(1);
    m_around.setInterval(kLookAround);
    connect(&m_around, &QTimer::timeout, this, &EveningKeeper::lookAround);
    m_save.setSingleShot(true);
    connect(&m_save, &QTimer::timeout, this, &EveningKeeper::save);
    m_back.setSingleShot(true);
    connect(&m_back, &QTimer::timeout, this, &EveningKeeper::lookBack);
    m_book.load();
}

void EveningKeeper::begin()
{
    if (std::exchange(m_begun, true))
        return;
    InstanceList* list = APPLICATION->instances();
    connect(list, &QAbstractItemModel::rowsInserted, this, &EveningKeeper::watchAll);
    connect(list, &QAbstractItemModel::modelReset, this, &EveningKeeper::watchAll);
    watchAll();
    connect(Home::SessionRecorder::ensure(), &Home::SessionRecorder::recorded, this, &EveningKeeper::takeSessions);
    connect(&PrivateServers::Store::get(), &PrivateServers::Store::changed, this, &EveningKeeper::hidePrivate);
    hidePrivate();
    if (PortalAccount::Service::available()) {
        auto* worlds = PortalAccount::Worlds::get();
        connect(worlds, &PortalAccount::Worlds::hostingChanged, this, &EveningKeeper::lookAround);
        connect(worlds, &PortalAccount::Worlds::visitChanged, this, &EveningKeeper::lookAround);
    }
    connect(Lifetime::LifeKeeper::get(), &Lifetime::LifeKeeper::firstRead, this, [this](const QString& player, const QString& what, qint64 at, const QString& instanceId, const QString& kind, const QString& key, const QString& name) {
        BaseInstance* instance = APPLICATION->instances()->getInstanceById(instanceId);
        const QString shown = kind == QLatin1String("server") && (name.isEmpty() || hidden(name)) ? QString() : name;
        if (instance && m_book.first(player, what, { at, instanceId, instance->name(), kind, key, shown })) {
            saveSoon();
            emit changed();
        }
    });
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        if (m_save.isActive())
            save();
        m_reader.clear();
        m_writer.waitForDone();
    });
    lookBackSoon();
}

void EveningKeeper::hidePrivate()
{
    // While that list cannot be read every server counts as private, and what is known would be lost for nothing.
    if (!PrivateServers::Store::get().trouble().isEmpty() || !m_book.hide(hidden))
        return;
    saveSoon();
    emit changed();
}

// ---- a game that is up

void EveningKeeper::watchAll()
{
    InstanceList* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); ++i) {
        BaseInstance* instance = list->at(i);
        if (instance->property("evenings").toBool())
            continue;
        instance->setProperty("evenings", true);
        connect(instance, &BaseInstance::launchTaskChanged, this, [this, instance](LaunchTask* task) { watch(instance, task); });
        connect(instance, &BaseInstance::minecraftRunningChanged, this, [this, instance](bool up) {
            const auto live = m_live.find(instance->id());
            if (live == m_live.end())
                return;
            if (up) {
                if (LaunchController* controller = instance->launchController())
                    live->player = plain(controller->playerId());
                return;
            }
            live->track.over(QDateTime::currentMSecsSinceEpoch());
        });
        if (instance->isRunning())
            watch(instance, instance->getLaunchTask());
    }
}

void EveningKeeper::watch(BaseInstance* instance, LaunchTask* task)
{
    if (!task)
        return;
    LogModel* log = task->getLogModel().get();
    const QString id = instance->id();
    if (!log || (m_live.contains(id) && m_live.value(id).task == task))
        return;
    Live live;
    live.task = task;
    live.since = QDateTime::currentMSecsSinceEpoch();
    const Own me = own();
    live.track.setOwn(me.ids, me.names);
    m_live.insert(id, live);
    connect(log, &QAbstractItemModel::rowsInserted, this, [this, log, id](const QModelIndex&, int first, int last) {
        for (int row = first; row <= last; ++row)
            hear(id, log->data(log->index(row, 0), Qt::DisplayRole).toString());
    });
    if (!m_around.isActive())
        m_around.start();
}

void EveningKeeper::hear(const QString& instanceId, const QString& line)
{
    if (!Track::telling(line))
        return;
    const auto live = m_live.find(instanceId);
    if (live == m_live.end())
        return;
    const Track::Heard heard = live->track.line(line, QDateTime::currentMSecsSinceEpoch());
    if (heard.name.isEmpty())
        return;
    QString who = heard.id;
    if (who.isEmpty()) {
        // The game did not ask Mojang who this is, so neither does Portal: the name could be anybody's. Somebody it has met
        // under that name before is who it was.
        for (const auto& known : PlayerWatch::instance()->search(heard.name, 5)) {
            if (known.name.compare(heard.name, Qt::CaseInsensitive) == 0) {
                who = known.uuid;
                live->track.named(heard.name, who);
                break;
            }
        }
    }
    if (!who.isEmpty())
        emit met(who, heard.name, instanceId);
}

void EveningKeeper::lookAround()
{
    bool any = false;
    for (auto it = m_live.cbegin(); it != m_live.cend(); ++it)
        any |= it->task && it->task->isRunning();
    if (!any) {
        m_around.stop();
        return;
    }
    if (!PortalAccount::Service::available())
        return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    auto* worlds = PortalAccount::Worlds::get();
    const auto here = [this, now](const QString& instanceId, const QString& id, const QString& name) {
        const auto live = m_live.find(instanceId);
        if (live == m_live.end() || id.isEmpty())
            return;
        live->track.sees(id, name, now);
        emit met(id, name, instanceId);
    };
    const QString open = worlds->hostingInstance();
    for (const auto& guest : worlds->guests()) {
        // On their way is not in the world yet.
        if (!open.isEmpty() && guest.playing)
            here(open, guest.id, guest.name);
    }
    const auto& visit = worlds->visit();
    if (visit.step == PortalAccount::Worlds::Visit::Step::There && !visit.left) {
        here(visit.instanceId, visit.host, visit.name);
        if (const auto live = m_live.find(visit.instanceId); live != m_live.end())
            live->track.hostIs(visit.host);
    }
}

void EveningKeeper::takeSessions()
{
    QList<Evening> fresh;
    bool missed = false;
    for (const Home::Session& session : Home::SessionRecorder::ensure()->log().sessions()) {
        if (m_book.find(session.instanceId, session.start))
            continue;
        const auto live = m_live.constFind(session.instanceId);
        BaseInstance* instance = APPLICATION->instances()->getInstanceById(session.instanceId);
        if (live == m_live.constEnd() || !instance || session.start < live->since) {
            // Portal was not there when this game ended. What is older than the record is looked for once, see lookBack().
            missed |= m_book.looked() > 0 && session.start >= m_book.looked();
            continue;
        }
        Evening evening = live->track.of(session.start, session.start + session.seconds * 1000, hidden, isFriend);
        evening.instance = session.instanceId;
        evening.seconds = session.seconds;
        evening.pack = instance->name();
        evening.player = live->player;
        fresh.append(evening);
    }
    if (!fresh.isEmpty())
        keep(fresh);
    if (missed)
        lookBackSoon();
}

void EveningKeeper::keep(const QList<Evening>& evenings)
{
    // Kept at once, and the folders of the worlds a moment later: they are read off the window's thread.
    bool any = false;
    QHash<QString, QList<Evening>> open;
    for (const Evening& evening : evenings) {
        any |= m_book.put(evening);
        if (std::any_of(evening.places.cbegin(), evening.places.cend(), [](const Place& place) { return place.kind == Place::Kind::World; }))
            open[evening.instance].append(evening);
    }
    if (any) {
        saveSoon();
        emit changed();
    }
    for (auto it = open.cbegin(); it != open.cend(); ++it) {
        const QString root = rootOf(it.key());
        if (root.isEmpty())
            continue;
        QPointer<EveningKeeper> self(this);
        (void)QtConcurrent::run(&m_reader, [self, root, list = it.value()]() mutable {
            const QList<WorldThere> worlds = worldsIn(root);
            for (Evening& one : list)
                settleWorlds(one, worlds);
            QMetaObject::invokeMethod(
                qApp,
                [self, list] {
                    if (!self)
                        return;
                    bool more = false;
                    for (const Evening& one : list)
                        more |= self->m_book.put(one);
                    if (more) {
                        self->saveSoon();
                        emit self->changed();
                    }
                },
                Qt::QueuedConnection);
        });
    }
}

// ---- what was there before

void EveningKeeper::lookBackSoon()
{
    if (!m_looking)
        m_back.start(kBackAfter);
}

namespace {

// One instance's sessions that nothing is known about, and where to look.
struct Job {
    QString pack;
    QString root;  // empty for an instance that is gone
    QList<Evening> sessions;
    struct Met {
        Person person;
        qint64 from = 0;
        qint64 to = 0;
    };
    QList<Met> met;
};

QList<Evening> lookBackAt(const Job& job, const Own& me)
{
    Track track;
    track.setOwn(me.ids, me.names);
    qint64 from = 0;
    for (const Evening& one : job.sessions)
        from = from == 0 ? one.start : std::min(from, one.start);
    if (!job.root.isEmpty())
        readLogs(track, job.root + QStringLiteral("/logs"), from);
    const QList<WorldThere> worlds = job.root.isEmpty() ? QList<WorldThere>() : worldsIn(job.root);
    QList<Evening> out;
    for (const Evening& session : job.sessions) {
        const qint64 end = session.start + session.seconds * 1000;
        Evening one = track.of(session.start, end, hidden, {});
        one.instance = session.instance;
        one.seconds = session.seconds;
        one.player = session.player;
        one.pack = job.pack;
        settleWorlds(one, worlds);
        for (const Job::Met& met : job.met) {
            const qint64 lo = std::max(met.from, session.start);
            const qint64 hi = std::min(met.to + 60 * 1000, end);
            if (hi <= lo || one.with.size() >= kPeople || std::any_of(one.with.cbegin(), one.with.cend(), [&met](const Person& there) { return there.id == met.person.id; }))
                continue;
            one.with.append({ met.person.id, met.person.name, (hi - lo) / 1000, lo, hi });
        }
        out.append(one);
    }
    return out;
}

}  // namespace

void EveningKeeper::lookBack()
{
    if (m_looking)
        return;
    // Never beside a game: the disk is the game's then.
    if (!APPLICATION->instances()->isLoaded() || anyUp() || PlayerWatch::instance()->logState() == QLatin1String("loading")) {
        m_back.start(60 * 1000);
        return;
    }
    const bool first = m_book.looked() == 0;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QHash<QString, QString> who = players();
    QHash<QString, Job> jobs;
    QHash<QString, QString> byName;
    for (const Played& one : played()) {
        if (one.record || one.start > now || (!first && one.start < m_book.looked()))
            continue;
        Job& job = jobs[one.instance];
        if (job.pack.isEmpty()) {
            BaseInstance* instance = APPLICATION->instances()->getInstanceById(one.instance);
            job.pack = instance ? instance->name() : QString();
            job.root = rootOf(one.instance);
        }
        Evening session;
        session.instance = one.instance;
        session.start = one.start;
        session.seconds = one.seconds;
        session.player = one.player;
        job.sessions.append(session);
    }
    // An instance that is gone has its name from the lifetime record, and may share it with nobody who is still here.
    const QHash<QString, QString> origins = Lifetime::LifeKeeper::get()->originNames();
    for (const Lifetime::Session& session : Lifetime::LifeKeeper::get()->sessions()) {
        const auto job = jobs.find(session.instance);
        if (job != jobs.end() && job->pack.isEmpty())
            job->pack = origins.value(session.origin);
    }
    for (auto it = jobs.cbegin(); it != jobs.cend(); ++it) {
        if (!it->pack.isEmpty())
            byName.insert(it->pack, byName.contains(it->pack) ? QString() : it.key());
    }
    // Whom Portal has noted meeting, by the name of the instance: two of one name cannot be told apart.
    auto* watch = PlayerWatch::instance();
    for (const auto& known : watch->search({}, PortalSocial::PlayerLog::MaxPlayers)) {
        const PortalSocial::PlayerRecord* record = watch->record(known.uuid);
        for (const PortalSocial::Meeting& met : record ? record->met : QList<PortalSocial::Meeting>()) {
            const auto job = jobs.find(byName.value(met.instance));
            if (job != jobs.end())
                job->met.append({ { known.uuid, known.name, 0, 0, 0 }, met.first, met.last });
        }
    }

    m_looking = true;
    const Own me = own();
    QPointer<EveningKeeper> self(this);
    for (auto it = jobs.cbegin(); it != jobs.cend(); ++it) {
        (void)QtConcurrent::run(&m_reader, [self, job = it.value(), me, first] {
            QList<Evening> found = lookBackAt(job, me);
            // Of the time before this record only what there is to say. A session from today is noted either way, or it would
            // be looked for again.
            if (first)
                found.removeIf([](const Evening& one) { return one.places.isEmpty() && one.with.isEmpty(); });
            QMetaObject::invokeMethod(
                qApp,
                [self, found] {
                    if (!self)
                        return;
                    bool any = false;
                    for (const Evening& one : found) {
                        // One that was noted meanwhile knows better.
                        if (!self->m_book.find(one.instance, one.start))
                            any |= self->m_book.put(one);
                    }
                    if (any)
                        emit self->changed();
                },
                Qt::QueuedConnection);
        });
    }
    (void)QtConcurrent::run(&m_reader, [self, first, now] {
        QMetaObject::invokeMethod(
            qApp,
            [self, first, now] {
                if (!self)
                    return;
                self->m_looking = false;
                if (first)
                    self->m_book.setLooked(now);
                self->saveSoon();
                // Whatever was played while this looked.
                self->takeSessions();
                self->lookAtFirsts();
                emit self->changed();
            },
            Qt::QueuedConnection);
    });
}

void EveningKeeper::lookAtFirsts()
{
    if (m_book.firstsLooked())
        return;
    QStringList players;
    for (const QString& id : own().ids)
        players.append(id);
    QPointer<EveningKeeper> self(this);
    struct Found {
        QString player;
        QString what;
        First first;
    };
    InstanceList* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); ++i) {
        const auto* instance = qobject_cast<MinecraftInstance*>(list->at(i));
        if (!instance)
            continue;
        (void)QtConcurrent::run(&m_reader, [self, players, id = instance->id(), name = instance->name(), root = instance->gameRoot()] {
            QList<Found> found;
            for (const QString& player : players) {
                for (const GameStats::Place& place : GameStats::readGame(root, { GameStats::dashedUuid(player) }, {}, 0)) {
                    if (place.state != QLatin1String("ok") || place.mode == QLatin1String("creative") || place.mode == QLatin1String("spectator"))
                        continue;
                    for (const GameStats::Advancement& one : place.advancements) {
                        const QString what = Lifetime::firstOf(one.id);
                        if (!what.isEmpty())
                            found.append({ player, what, { one.at, id, name, place.kind, place.key, place.kind == QLatin1String("server") && !place.name.isEmpty() && hidden(place.name) ? QString() : place.name } });
                    }
                }
            }
            QMetaObject::invokeMethod(
                qApp,
                [self, found] {
                    if (!self)
                        return;
                    for (const Found& one : found)
                        self->m_book.first(one.player, one.what, one.first);
                },
                Qt::QueuedConnection);
        });
    }
    (void)QtConcurrent::run(&m_reader, [self] {
        QMetaObject::invokeMethod(
            qApp,
            [self] {
                if (!self)
                    return;
                self->m_book.setFirstsLooked();
                self->saveSoon();
                emit self->changed();
            },
            Qt::QueuedConnection);
    });
}

// ---- the file

void EveningKeeper::saveSoon()
{
    if (!m_save.isActive())
        m_save.start(1500);
}

void EveningKeeper::save()
{
    m_save.stop();
    if (m_book.later())
        return;
    if (!m_book.ready()) {
        if (!m_book.later())
            m_save.start(20 * 1000);
        return;
    }
    m_book.written();
    QPointer<EveningKeeper> self(this);
    (void)QtConcurrent::run(&m_writer, [self, path = m_book.path(), data = m_book.toBytes()] {
        const QString why = KeptFile::save(path, data);
        if (why.isEmpty())
            return;
        qWarning().noquote() << "The record of who was where could not be written to" << path << ":" << why;
        QMetaObject::invokeMethod(
            qApp,
            [self] {
                // A few more times, then with the next evening.
                if (self && self->m_refused++ < 5)
                    self->m_save.start(30 * 1000);
            },
            Qt::QueuedConnection);
    });
}

// ---- questions

QHash<QString, QString> EveningKeeper::players() const
{
    QHash<QString, QString> out;
    for (const Lifetime::Session& session : Lifetime::LifeKeeper::get()->sessions()) {
        if (!session.player.isEmpty())
            out.insert(session.instance + QLatin1Char('@') + QString::number(session.start), session.player);
    }
    for (const Evening& evening : m_book.all()) {
        if (!evening.player.isEmpty())
            out.insert(evening.instance + QLatin1Char('@') + QString::number(evening.start), evening.player);
    }
    return out;
}

QList<Played> EveningKeeper::played(const QString& player) const
{
    QList<Played> out;
    QSet<QString> there;
    const QHash<QString, QString> who = players();
    const auto add = [&](const QString& instance, qint64 start, qint64 seconds, const QString& ended) {
        const QString key = instance + QLatin1Char('@') + QString::number(start);
        if (there.contains(key))
            return;
        there.insert(key);
        const QString by = who.value(key);
        if (player.isEmpty() || by == player)
            out.append({ instance, start, seconds, by, ended, m_book.find(instance, start) });
    };
    for (const Home::Session& session : Home::SessionRecorder::ensure()->log().sessions())
        add(session.instanceId, session.start, session.seconds, session.ended);
    // The play history forgets after four hundred days; this one does not.
    for (const Lifetime::Session& session : Lifetime::LifeKeeper::get()->sessions())
        add(session.instance, session.start, session.seconds, {});
    return out;
}

int EveningKeeper::unnamed() const
{
    int count = 0;
    for (const Played& one : played())
        count += one.player.isEmpty() ? 1 : 0;
    return count;
}

QHash<QString, Together> EveningKeeper::everybody(const QString& only) const
{
    const QString who = plain(only);
    // A meeting has the instance's name, as it was then. One that two instances have says nothing.
    QHash<QString, QString> byName;
    InstanceList* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); ++i)
        byName.insert(list->at(i)->name(), byName.contains(list->at(i)->name()) ? QString() : list->at(i)->id());
    auto* watch = PlayerWatch::instance();
    QHash<QString, QList<Meeting>> meetings;
    const auto add = [&](const QString& id) {
        const PortalSocial::PlayerRecord* record = watch->record(id);
        for (const PortalSocial::Meeting& met : record ? record->met : QList<PortalSocial::Meeting>())
            meetings[id].append({ byName.value(met.instance), met.instance, met.first, met.last });
    };
    if (!who.isEmpty()) {
        add(who);
    } else {
        for (const auto& known : watch->search({}, PortalSocial::PlayerLog::MaxPlayers))
            add(known.uuid);
    }
    return togetherWith(m_book.all(), meetings, QTimeZone::systemTimeZone(), who);
}

bool EveningKeeper::atLeast(const QString& id) const
{
    const PortalSocial::PlayerRecord* record = PlayerWatch::instance()->record(plain(id));
    return record && record->met.size() >= PortalSocial::PlayerLog::MaxMeetings;
}

std::optional<First> EveningKeeper::firstAt(const QString& player, const QString& what, qint64 at) const
{
    const auto known = m_book.firstOf(player, what);
    // The account may know an earlier one, from another PC. The record of a life counts in ms as the file does.
    if (!known || std::abs(known->at - at) > 1000)
        return {};
    return known;
}

}  // namespace Portal::Evenings
