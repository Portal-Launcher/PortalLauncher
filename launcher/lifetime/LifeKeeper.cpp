// SPDX-License-Identifier: GPL-3.0-only
#include "LifeKeeper.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QPointer>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSysInfo>
#include <QtConcurrentRun>

#include <algorithm>
#include <utility>

#include "Application.h"
#include "BaseInstance.h"
#include "FileSystem.h"
#include "InstanceList.h"
#include "LaunchController.h"
#include "Traits.h"
#include "home/HomeRecorder.h"
#include "launch/LaunchTask.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/auth/AccountList.h"
#include "portalaccount/AccountStore.h"
#include "portalaccount/AccountSync.h"
#include "portalaccount/Later.h"
#include "portalaccount/PlayStats.h"
#include "portalaccount/Service.h"
#include "settings/SettingsObject.h"
#include "stats/HiddenStats.h"

namespace Portal::Lifetime {

namespace {

// The worlds of Minecraft's own folder, as an origin.
const QString kOwnFolder = QStringLiteral("minecraft-folder");
constexpr qint64 kDay = 24LL * 60 * 60 * 1000;
// A profile is not a live feed: the account hears of new hours every third day at most.
constexpr qint64 kTellEvery = 3 * kDay;
// Turned down for now, a summary is offered again after this, in ms. The account takes one an hour from all PCs together.
constexpr qint64 kTellAgain = 60 * 60 * 1000;
// How old the account's copy may be when a card is made from it, in ms.
constexpr qint64 kFreshFor = 60 * 60 * 1000;
// How far a session of an earlier run may end before the last one that was taken, in ms: games that ended together are
// not written down in the order they ended in.
constexpr qint64 kLateBy = 10 * 60 * 1000;
// What is taken out of a world (Traits.cpp), by number: one more when that changes, and every world is read once more.
constexpr int kCountsAs = 2;

QString plain(QString id)
{
    return id.remove(QLatin1Char('-')).toLower();
}

qint64 now()
{
    return QDateTime::currentMSecsSinceEpoch();
}

Home::SessionRecorder* recorder()
{
    return Home::SessionRecorder::ensure();
}

QString packOf(BaseInstance* instance)
{
    const QString id = instance->getManagedPackID();
    if (id.isEmpty())
        return {};
    const QString type = instance->getManagedPackType();
    return type == QLatin1String("modrinth") ? QStringLiteral("modrinth:") + id : type == QLatin1String("flame") ? QStringLiteral("curseforge:") + id : QString();
}

// Somebody who turned game time off for an instance, or asked not to count it, is taken at their word here too.
bool counted(BaseInstance* instance)
{
    return instance->settings()->get("RecordGameTime").toBool() && instance->countTimePlayed();
}

QString ownFolderPath()
{
#if defined(Q_OS_WIN)
    return QDir(qEnvironmentVariable("APPDATA")).filePath(QStringLiteral(".minecraft"));
#elif defined(Q_OS_MACOS)
    return QDir::home().filePath(QStringLiteral("Library/Application Support/minecraft"));
#else
    return QDir::home().filePath(QStringLiteral(".minecraft"));
#endif
}

// Two states of one PC's share, as the account keeps them.
QJsonValue joined(const QJsonValue& a, const QJsonValue& b)
{
    return Share::merged(Share::fromJson(a.toObject()), Share::fromJson(b.toObject())).toJson();
}

// What this PC is called: beside the record, and in the account's notes, which are kept somewhere else.
const QString kNamesFile = QStringLiteral(".pc");
const QString kNamesNote = QStringLiteral("life:names");
const QString kThisPc = QStringLiteral("this-pc");

QString machine()
{
    // Not the PC's own number: what is written down is of no use to anybody who reads the file.
    return ownerTag(QString::fromLatin1(QSysInfo::machineUniqueId()));
}

}  // namespace

LifeKeeper* LifeKeeper::get()
{
    static LifeKeeper* keeper = new LifeKeeper(qApp);
    return keeper;
}

LifeKeeper::LifeKeeper(QObject* parent) : QObject(parent), m_path(FS::PathCombine(APPLICATION->dataRoot(), "portal-lifetime.json"))
{
    // One file at a time, behind everything else the PC does.
    m_pool.setMaxThreadCount(1);
    m_pool.setThreadPriority(QThread::LowestPriority);
    m_save.setSingleShot(true);
    m_save.setInterval(3000);
    connect(&m_save, &QTimer::timeout, this, &LifeKeeper::save);
    // The counter of an instance is written just after its session: both are looked at once that has settled.
    m_settle.setSingleShot(true);
    m_settle.setInterval(2000);
    connect(&m_settle, &QTimer::timeout, this, &LifeKeeper::lookAtInstances);
    m_afterGame.setSingleShot(true);
    m_afterGame.setInterval(60 * 1000);
    connect(&m_afterGame, &QTimer::timeout, this, &LifeKeeper::readNextWorlds);
    m_handsTimer.setInterval(static_cast<int>(Hands::kLookEvery));
    m_handsTimer.setTimerType(Qt::VeryCoarseTimer);
    connect(&m_handsTimer, &QTimer::timeout, this, &LifeKeeper::lookAtHands);
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        m_pool.clear();
        if (m_save.isActive())
            save();
    });
    load();
}

// ---- the file

void LifeKeeper::noteNames()
{
    const QString current = (QStringList{ machine() } + m_ledger.names()).join(QLatin1Char(' '));
    if (!m_readable)
        return;
    if (m_named != current) {
        QSaveFile kept(m_path + kNamesFile);
        if (kept.open(QIODevice::WriteOnly)) {
            kept.write(current.toLatin1());
            if (kept.commit())
                m_named = current;
        }
    }
    if (PortalAccount::Service::available() && PortalAccount::Service::get()->box().note(kThisPc, kNamesNote).toString() != current)
        PortalAccount::Service::get()->box().setNote(kThisPc, kNamesNote, current);
}

void LifeKeeper::load()
{
    QFile file(m_path);
    if (file.exists()) {
        const bool open = file.open(QIODevice::ReadOnly);
        const QByteArray bytes = open ? file.readAll() : QByteArray();
        file.close();
        if (!open) {
            // Held by something else for now. Written over, years would be gone.
            m_readable = false;
            qWarning() << "The lifetime record could not be opened; nothing is written to it in this run:" << m_path;
        } else if (!m_ledger.read(bytes)) {
            const QString aside = m_path + QStringLiteral(".bad");
            QFile::remove(aside);
            m_readable = QFile::rename(m_path, aside);
            qWarning() << "The lifetime record could not be read and was set aside:" << aside;
        }
    }
    m_firstRead = m_ledger.origins().isEmpty();
    QFile name(m_path + kNamesFile);
    m_named = name.open(QIODevice::ReadOnly) ? QString::fromLatin1(name.read(64 * 1024)) : QString();
    name.close();
    QStringList names = m_named.split(QLatin1Char(' '));
    if (PortalAccount::Service::available()) {
        const QStringList noted = PortalAccount::Service::get()->box().note(kThisPc, kNamesNote).toString().split(QLatin1Char(' '));
        if (noted.first() == machine() && (names.first() != machine() || noted.size() > names.size()))
            names = noted;
    }
    m_ledger.onMachine(machine(), names.takeFirst() == machine() ? names : QStringList());
    noteNames();
    QFile seen(m_path + QStringLiteral(".seen"));
    if (!m_firstRead && seen.open(QIODevice::ReadOnly)) {
        const QJsonObject kept = QJsonDocument::fromJson(seen.readAll()).object();
        const bool same = kept.value(QStringLiteral("countsAs")).toInt() == kCountsAs;
        for (auto it = kept.constBegin(); same && it != kept.constEnd(); ++it) {
            if (it.value().isString())
                m_signatures.insert(it.key(), it.value().toString());
        }
    }
}

void LifeKeeper::dirty()
{
    m_life.reset();
    if (!m_save.isActive())
        m_save.start();
    emit changed();
}

void LifeKeeper::save()
{
    m_save.stop();
    if (!m_readable)
        return;
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly) || file.write(m_ledger.toBytes()) < 0 || !file.commit()) {
        qWarning() << "The lifetime record could not be written:" << m_path << file.errorString();
        return;
    }
    // Only to save work: without it every world is read once more.
    QJsonObject seen{ { QStringLiteral("countsAs"), kCountsAs } };
    for (auto it = m_signatures.cbegin(); it != m_signatures.cend(); ++it)
        seen.insert(it.key(), it.value());
    QSaveFile kept(m_path + QStringLiteral(".seen"));
    if (kept.open(QIODevice::WriteOnly)) {
        kept.write(QJsonDocument(seen).toJson(QJsonDocument::Compact));
        kept.commit();
    }
}

// ---- what is played

void LifeKeeper::begin()
{
    if (m_begun)
        return;
    m_begun = true;
    m_ledger.setPlayers(players());
    InstanceList* list = APPLICATION->instances();
    connect(list, &QAbstractItemModel::rowsInserted, this, &LifeKeeper::watch);
    connect(list, &QAbstractItemModel::modelReset, this, &LifeKeeper::watch);
    watch();
    connect(recorder(), &Home::SessionRecorder::recorded, this, [this] { takeSessions(); });
    connect(HiddenStats::get(), &HiddenStats::changed, this, [this] {
        m_life.reset();
        emit changed();
        PortalAccount::Later::get()->nudge();
    });
    connect(APPLICATION->accounts(), &AccountList::listChanged, this, [this] {
        const QStringList known = players();
        // Accounts are gone for a moment while their file is read; that is nobody leaving.
        if (known.isEmpty())
            return;
        m_ledger.setPlayers(known);
        dirty();
    });
    if (PortalAccount::Service::available())
        joinAccount();
    // Not while the first window is being put together.
    QTimer::singleShot(12000, this, &LifeKeeper::settle);
}

void LifeKeeper::settle()
{
    if (!APPLICATION->instances()->isLoaded()) {
        connect(APPLICATION->instances(), &InstanceList::loaded, this, &LifeKeeper::settle, Qt::SingleShotConnection);
        return;
    }
    takeSessions(true);
    lookAt({});
    if (ownFolder() && !m_worldsWaiting.contains(kOwnFolder))
        m_worldsWaiting.append(kOwnFolder);
    m_settled = true;
    if (m_hearAgain)
        m_hearAgain();
}

QStringList LifeKeeper::players() const
{
    QStringList out;
    AccountList* accounts = APPLICATION->accounts();
    for (int i = 0; accounts && i < accounts->count(); ++i) {
        const MinecraftAccountPtr account = accounts->at(i);
        const QString id = account && account->hasProfile() ? plain(account->profileId()) : QString();
        if (!id.isEmpty() && !out.contains(id))
            out.append(id);
    }
    return out;
}

QString LifeKeeper::player() const
{
    if (PortalAccount::Service::available()) {
        const QString id = plain(PortalAccount::Service::get()->id());
        if (!id.isEmpty())
            return id;
    }
    const MinecraftAccountPtr usual = APPLICATION->accounts()->defaultAccount();
    if (usual && usual->hasProfile())
        return plain(usual->profileId());
    return players().value(0);
}

void LifeKeeper::watch()
{
    InstanceList* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); ++i) {
        BaseInstance* instance = list->at(i);
        connect(instance, &BaseInstance::minecraftRunningChanged, this, &LifeKeeper::gameChanged, Qt::UniqueConnection);
        // Copied, imported or put back since the last look, or another one in the folder of one that was deleted. That
        // is said at once: what is played in it now is not the other's.
        SettingsObject* settings = instance->settings();
        const QString uuid = settings->get("uuid").toString();
        if (m_ledger.knows(instance->id(), uuid, settings->get("LifetimeOrigin").toString()))
            continue;
        // It may be played before it can be looked at: what is on its counter now is what it came with.
        if (const auto appeared = m_appeared.constFind(instance->id()); appeared == m_appeared.cend() || appeared->uuid != uuid)
            m_appeared.insert(instance->id(), { uuid, settings->get("totalTimePlayed").toLongLong(), now() });
        m_signatures.removeIf([prefix = QString(instance->id() + QLatin1Char('|'))](const QHash<QString, QString>::iterator& it) { return it.key().startsWith(prefix); });
        if (m_begun)
            lookAt(instance->id());
    }
}

void LifeKeeper::gameChanged(bool up)
{
    auto* instance = qobject_cast<BaseInstance*>(sender());
    if (!instance)
        return;
    const QString id = instance->id();
    if (!up) {
        // Whoever else hears of it writes the session down first.
        if (const auto playing = m_playing.constFind(id); playing != m_playing.cend())
            QTimer::singleShot(0, this, [this, id, at = playing->at] { gameOver(id, at); });
        return;
    }
    Playing playing;
    playing.at = now();
    if (LaunchController* controller = instance->launchController())
        playing.player = plain(controller->playerId());
    m_playing.insert(id, playing);
    if (!m_hands)
        m_hands = HandsSource::make();
    // Also where nobody says what the hands do: that the PC slept is seen all the same.
    if (!m_handsTimer.isActive()) {
        m_sinceLook.start();
        m_lookedAt = now();
        m_handsTimer.start();
    }
}

void LifeKeeper::gameOver(const QString& id, qint64 at)
{
    const auto playing = m_playing.constFind(id);
    // Started again meanwhile.
    if (playing == m_playing.cend() || playing->at != at)
        return;
    m_playing.erase(playing);
    lookAt(id);
}

void LifeKeeper::lookAtHands()
{
    const qint64 since = m_sinceLook.restart();
    const qint64 clock = now();
    const qint64 passed = clock - std::exchange(m_lookedAt, clock);
    const qint64 untouched = m_hands ? m_hands->untouched() : -1;
    const bool blind = m_hands && m_hands->blind();
    bool any = false;
    for (auto it = m_playing.begin(); it != m_playing.end(); ++it) {
        if (passed > 4 * Hands::kLookEvery)
            it->gaps.append({ clock, passed - Hands::kLookEvery });
        BaseInstance* instance = APPLICATION->instances()->getInstanceById(it.key());
        LaunchTask* task = instance && instance->isRunning() ? instance->getLaunchTask() : nullptr;
        if (!task)
            continue;
        any = true;
        it->hands.look(clock, std::max(since, passed), m_hands && m_hands->inFront(task->pid()), untouched, blind);
    }
    if (!any)
        m_handsTimer.stop();
}

void LifeKeeper::takeSessions(bool missed)
{
    // A PC that wakes up and a game that ends in the same moment: the gap is seen before the session is taken.
    if (m_handsTimer.isActive() && now() - m_lookedAt > Hands::kLookEvery)
        lookAtHands();
    // Each game is taken when it ends, or by the next start when Portal went down with it. So what turns up from long
    // before the last one was not played here: somebody wrote it into the file.
    qint64 newest = 0;
    if (missed) {
        for (const Session& one : m_ledger.sessions()) {
            if (const qint64 end = one.start + one.seconds * 1000; end <= now())
                newest = std::max(newest, end);
        }
    }
    bool changed = false;
    const QList<Home::Session> sessions = recorder()->log().sessions();
    for (const Home::Session& one : sessions) {
        if (m_ledger.has(one.instanceId, one.start) || one.start + one.seconds * 1000 < newest - kLateBy)
            continue;
        BaseInstance* instance = APPLICATION->instances()->getInstanceById(one.instanceId);
        const QString uuid = instance ? instance->settings()->get("uuid").toString() : QString();
        if (instance && !counted(instance)) {
            changed |= m_ledger.passOver(one.instanceId, uuid, one.start);
            continue;
        }
        if (m_ledger.passedOver(one.instanceId, uuid, one.start))
            continue;
        Session session{ one.instanceId, {}, one.start, one.seconds, {}, 0, 0 };
        // One game can leave several: each stretch between two sleeps may be one of its own.
        const auto playing = m_playing.find(one.instanceId);
        if (playing != m_playing.end() && one.start >= playing->at - 60 * 1000) {
            const qint64 end = one.start + one.seconds * 1000;
            playing->hands.settle(end);
            const Hands::Piece hands = playing->hands.take(one.start, end);
            session.player = playing->player;
            session.on = hands.on / 1000;
            session.off = hands.off / 1000;
            for (const auto& [at, length] : std::as_const(playing->gaps)) {
                if (at - length >= one.start - Hands::kLookEvery && at <= end + Hands::kLookEvery)
                    session.seconds -= length / 1000;
            }
        }
        changed |= m_ledger.add(session);
    }
    if (changed)
        dirty();
}

// ---- counters and worlds

void LifeKeeper::lookAt(const QString& instance)
{
    if (instance.isEmpty()) {
        InstanceList* list = APPLICATION->instances();
        for (int i = 0; i < list->count(); ++i)
            m_toLook.insert(list->at(i)->id());
    } else {
        m_toLook.insert(instance);
    }
    m_settle.start();
}

std::optional<Seen> LifeKeeper::seenNow(const QString& id) const
{
    BaseInstance* instance = APPLICATION->instances()->getInstanceById(id);
    // While a game is up its counter and its history say different things.
    if (!instance || instance->isRunning() || !counted(instance))
        return {};
    SettingsObject* settings = instance->settings();
    Seen seen{ id, settings->get("uuid").toString(), settings->get("LifetimeOrigin").toString(), settings->get("LifetimeUndated").toLongLong(),
               settings->get("LifetimeOwner").toString(), settings->get("totalTimePlayed").toLongLong(), instance->name(), packOf(instance), {} };
    if (const auto appeared = m_appeared.constFind(id); appeared != m_appeared.cend() && appeared->uuid == seen.uuid) {
        seen.first = appeared->counter;
        seen.firstAt = appeared->at;
    }
    return seen;
}

void LifeKeeper::lookAtInstances()
{
    QList<Seen> known;
    const QSet<QString> looking = std::exchange(m_toLook, {});
    for (const QString& id : looking) {
        const std::optional<Seen> seen = seenNow(id);
        if (!seen)
            continue;
        // What a new one is, a copy or not, its worlds help to say: it waits until they are read.
        if (m_ledger.knows(id, seen->uuid, seen->origin))
            known.append(*seen);
        if (!m_worldsWaiting.contains(id))
            m_worldsWaiting.append(id);
    }
    if (!known.isEmpty()) {
        const QList<Mark> marks = m_ledger.look(known, now());
        for (const Mark& mark : marks)
            tell(mark);
        dirty();
    }
    readNextWorlds();
}

void LifeKeeper::tell(const Mark& mark)
{
    BaseInstance* instance = APPLICATION->instances()->getInstanceById(mark.instance);
    if (!instance)
        return;
    instance->settings()->set("LifetimeOrigin", mark.origin);
    instance->settings()->set("LifetimeUndated", mark.undated);
    instance->settings()->set("LifetimeOwner", mark.owner);
}

void LifeKeeper::readNextWorlds()
{
    // Never beside a game: the disk is the game's then, and its files are half written.
    if (m_readingWorlds)
        return;
    if (m_worldsWaiting.isEmpty()) {
        settleWorlds();
        return;
    }
    if (!m_playing.isEmpty() && m_handsTimer.isActive()) {
        if (!m_afterGame.isActive())
            m_afterGame.start();
        return;
    }
    const QString id = m_worldsWaiting.takeFirst();
    const bool alone = id == kOwnFolder;
    BaseInstance* there = alone ? nullptr : APPLICATION->instances()->getInstanceById(id);
    auto* instance = qobject_cast<MinecraftInstance*>(there);
    const QString root = alone ? ownFolderPath() : instance ? instance->gameRoot() : QString();
    if (root.isEmpty()) {
        // One without worlds still has its counter.
        if (there)
            m_read.insert(id, {});
        QTimer::singleShot(0, this, &LifeKeeper::readNextWorlds);
        return;
    }
    m_readingWorlds = true;
    const QStringList who = players();
    const QHash<QString, QString> before = m_signatures;
    QPointer<LifeKeeper> self(this);
    (void)QtConcurrent::run(&m_pool, [self, id, root, who, before] {
        QHash<QString, QList<GameStats::Place>> fresh;
        QHash<QString, QString> signatures;
        for (const QString& player : who) {
            const QString prefix = id + QLatin1Char('|') + player + QLatin1Char('|');
            QHash<QString, GameStats::Place> known;
            for (auto it = before.cbegin(); it != before.cend(); ++it) {
                if (!it.key().startsWith(prefix))
                    continue;
                GameStats::Place place;
                place.key = it.key().mid(prefix.size());
                place.signature = it.value();
                place.state = QStringLiteral("known");
                known.insert(place.key, place);
            }
            const QList<GameStats::Place> places = GameStats::readGame(root, { GameStats::dashedUuid(player) }, known, 0);
            for (const GameStats::Place& place : places) {
                // One that could not be read whole is tried again the next time.
                if (place.state != QLatin1String("ok") && place.state != QLatin1String("known") && place.state != QLatin1String("none"))
                    continue;
                signatures.insert(prefix + place.key, place.signature);
                if (place.state == QLatin1String("ok"))
                    fresh[player].append(place);
            }
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, id, fresh, signatures] {
                if (!self)
                    return;
                self->m_readingWorlds = false;
                self->tookWorlds(id, fresh, signatures);
                self->readNextWorlds();
            },
            Qt::QueuedConnection);
    });
}

void LifeKeeper::tookWorlds(const QString& id, const QHash<QString, QList<GameStats::Place>>& byPlayer, const QHash<QString, QString>& signatures)
{
    Folded& folded = m_read[id];
    folded.signatures = signatures;
    for (auto who = byPlayer.cbegin(); who != byPlayer.cend(); ++who) {
        for (const GameStats::Place& place : who.value()) {
            const bool world = place.kind == QLatin1String("world");
            WorldSeen seen = seenIn(place, who.key(), {});
            if (world)
                seen.lineage = lineageOf(place.seed, seen.first);
            m_ledger.dated(who.key(), seen.first);
            const bool played = place.mode != QLatin1String("creative") && place.mode != QLatin1String("spectator");
            for (const GameStats::Advancement& one : place.advancements) {
                const QString key = played ? firstOf(one.id) : QString();
                if (key.isEmpty())
                    continue;
                m_ledger.dated(who.key(), one.at, key);
                if (id != kOwnFolder)
                    emit firstRead(who.key(), key, one.at, id, place.kind, place.key, place.name);
            }
            folded.worlds.append({ seen, world ? QString() : place.key });
        }
    }
}

void LifeKeeper::settleWorlds()
{
    if (m_read.isEmpty()) {
        if (std::exchange(m_firstRead, false))
            emit changed();
        return;
    }
    QHash<QString, Folded> read = std::exchange(m_read, {});
    QList<Seen> seen;
    for (auto it = read.begin(); it != read.end();) {
        if (it.key() == kOwnFolder) {
            ++it;
            continue;
        }
        std::optional<Seen> one = seenNow(it.key());
        if (!one) {
            // Started or deleted meanwhile. It is read again when it is looked at again.
            it = read.erase(it);
            continue;
        }
        for (const Read& world : std::as_const(it->worlds)) {
            if (!world.world.lineage.isEmpty())
                one->worlds.insert(world.world.lineage);
        }
        seen.append(*one);
        ++it;
    }
    const QList<Mark> marks = m_ledger.look(seen, now());
    for (const Mark& mark : marks)
        tell(mark);
    for (const Seen& one : std::as_const(seen))
        m_appeared.remove(one.instance);
    QList<Folder> folders;
    for (auto it = read.cbegin(); it != read.cend(); ++it) {
        const bool alone = it.key() == kOwnFolder;
        Folder folder{ alone ? kOwnFolder : m_ledger.originOf(it.key()), {}, alone };
        for (Read one : it->worlds) {
            // A server's counts are one player's wherever it is joined from, but Portal keeps them by instance.
            if (!one.server.isEmpty())
                one.world.lineage = ownerTag(folder.origin + QLatin1Char('|') + one.server).left(12);
            folder.worlds.append(one.world);
        }
        folders.append(folder);
        // What was read is written down with what came of it, never before.
        m_signatures.removeIf([prefix = QString(it.key() + QLatin1Char('|'))](const QHash<QString, QString>::iterator& one) { return one.key().startsWith(prefix); });
        m_signatures.insert(it->signatures);
    }
    m_ledger.look(folders, now());
    m_firstRead = false;
    dirty();
}

QHash<QString, QString> LifeKeeper::originPacks() const
{
    QHash<QString, QString> out;
    const QHash<QString, Origin>& origins = m_ledger.origins();
    for (auto it = origins.cbegin(); it != origins.cend(); ++it) {
        if (!it->pack.isEmpty())
            out.insert(it.key(), it->pack);
    }
    return out;
}

QHash<QString, QString> LifeKeeper::originNames() const
{
    QHash<QString, QString> out;
    const QHash<QString, Origin>& origins = m_ledger.origins();
    for (auto it = origins.cbegin(); it != origins.cend(); ++it)
        out.insert(it.key(), it->name);
    return out;
}

// ---- its two questions, and Minecraft's own folder

void LifeKeeper::nameUnnamed()
{
    const QString who = player();
    if (who.isEmpty())
        return;
    m_ledger.nameUnnamed(who);
    // Every mark says whose it is now.
    lookAt({});
    dirty();
}

void LifeKeeper::countDoubt(const QString& instance)
{
    // As much as was asked: where the rest was played another PC has said.
    qint64 seconds = 0;
    for (const Doubt& doubt : doubts()) {
        if (doubt.instance == instance)
            seconds = doubt.seconds;
    }
    if (const std::optional<Mark> mark = seconds > 0 ? m_ledger.countDoubt(instance, seconds) : std::nullopt) {
        tell(*mark);
        dirty();
    }
}

void LifeKeeper::countPerhaps()
{
    m_ledger.countPerhaps(player());
    dirty();
}

QList<Doubt> LifeKeeper::doubts() const
{
    QList<Doubt> out = m_ledger.doubts();
    if (out.isEmpty())
        return out;
    // Played on another PC of the same account, which says so itself: nothing to ask. Of this PC the account may have
    // more than is here, once its record was lost.
    const QHash<QString, Share> there = fromAccount();
    const QHash<QString, Share> here = there.isEmpty() ? there : m_ledger.shares(player(), false);
    for (Doubt& doubt : out) {
        if (!doubt.origin.isEmpty())
            continue;
        const QString origin = m_ledger.originOf(doubt.instance).left(16);
        for (auto it = there.cbegin(); it != there.cend(); ++it)
            doubt.seconds -= std::max<qint64>(0, it->origins.value(origin).dated - here.value(it.key()).origins.value(origin).dated);
    }
    out.removeIf([](const Doubt& doubt) { return doubt.origin.isEmpty() && doubt.seconds < kWorthAsking; });
    return out;
}

bool LifeKeeper::ownFolder() const
{
    return APPLICATION->settings()->get("LifetimeOwnFolder").toBool();
}

bool LifeKeeper::ownFolderThere() const
{
    return QFileInfo::exists(QDir(ownFolderPath()).filePath(QStringLiteral("saves")));
}

void LifeKeeper::setOwnFolder(bool on)
{
    APPLICATION->settings()->set("LifetimeOwnFolder", on);
    if (on && !m_worldsWaiting.contains(kOwnFolder)) {
        m_worldsWaiting.append(kOwnFolder);
        m_firstRead = true;
        readNextWorlds();
    }
    emit changed();
}

// ---- as one life, and with the account

QHash<QString, Share> LifeKeeper::fromAccount() const
{
    QHash<QString, Share> out;
    if (!PortalAccount::Service::available())
        return out;
    PortalAccount::Service* account = PortalAccount::Service::get();
    const QJsonObject kept = account->box().note(account->id(), QStringLiteral("life:pcs")).toObject();
    const QJsonObject told = account->box().note(account->id(), QStringLiteral("life:told")).toObject().value(QStringLiteral("pcs")).toObject();
    for (const QJsonObject& from : { kept, told }) {
        for (auto it = from.constBegin(); it != from.constEnd(); ++it) {
            const Share share = Share::fromJson(it.value().toObject());
            const auto have = out.constFind(it.key());
            out.insert(it.key(), have == out.cend() ? share : Share::merged(*have, share));
        }
    }
    return out;
}

const Life& LifeKeeper::life() const
{
    const QString who = player();
    if (m_life && m_lifeOf == who)
        return *m_life;
    QHash<QString, Share> shares = m_ledger.shares(who, false);
    if (PortalAccount::Service::available() && plain(PortalAccount::Service::get()->id()) == who) {
        const QHash<QString, Share> known = fromAccount();
        for (auto it = known.cbegin(); it != known.cend(); ++it) {
            const auto here = shares.constFind(it.key());
            if (here == shares.cend()) {
                shares.insert(it.key(), *it);
                continue;
            }
            // This PC's own, as the account remembers it: more than is here when the data folder was put back. What was
            // to be forgotten is only not told; here the player still has it.
            Share there = *it;
            there.from = here->from;
            shares.insert(it.key(), Share::merged(*here, there));
        }
    }
    for (Share& share : shares)
        share = share.sessionsOnly();
    m_life = shown(lifeOf(shares), who, false);
    m_lifeOf = who;
    return *m_life;
}

Life LifeKeeper::shown(const Life& life, const QString& who, bool told) const
{
    const QSet<QString> hidden = HiddenStats::get()->ids();
    if (hidden.isEmpty())
        return life;
    const auto own = [&](const QSet<QString>& without) {
        QHash<QString, Share> shares = m_ledger.shares(who, told, without);
        for (Share& share : shares)
            share = share.sessionsOnly();
        return lifeOf(shares);
    };
    return lifeWithout(life, own({}), own(hidden));
}

bool LifeKeeper::sharing(const QString& account) const
{
    // Statistics off means off: nothing of it leaves this PC, and the numbers stay here for the player.
    return !account.isEmpty() && PortalAccount::PlayStats::get()->wanted(account);
}

void LifeKeeper::heed(const QString& account, const QJsonObject& there, bool heard)
{
    if (!m_readable || there.isEmpty())
        return;
    const QString name = m_ledger.pc();
    if (!m_ledger.catchUp(plain(account), Share::fromJson(there)))
        return;
    // On the disk before anybody hears of the new name: found again without it, the record would make another.
    noteNames();
    save();
    m_life.reset();
    if (!heard || m_ledger.pc() == name)
        return;
    // What was going to be told under the old name has hours that go under the new one now.
    PortalAccount::AccountStore& box = PortalAccount::Service::get()->box();
    QJsonObject told = box.note(account, QStringLiteral("life:told")).toObject();
    QJsonObject pcs = told.value(QStringLiteral("pcs")).toObject();
    pcs.remove(name);
    told.insert(QStringLiteral("pcs"), pcs);
    told.insert(QStringLiteral("at"), 0);
    box.setNote(account, QStringLiteral("life:told"), told);
}

QJsonObject LifeKeeper::toldShares()
{
    PortalAccount::Service* account = PortalAccount::Service::get();
    const QString id = account->id();
    if (m_settled && std::exchange(m_heeded, id) != id) {
        for (const QJsonObject& known : { account->box().note(id, QStringLiteral("life:told")).toObject().value(QStringLiteral("pcs")).toObject(),
                                          account->box().note(id, QStringLiteral("life:pcs")).toObject() })
            heed(id, known.value(m_ledger.pc()).toObject(), false);
    }
    const QJsonObject last = account->box().note(id, QStringLiteral("life:told")).toObject();
    const qint64 at = static_cast<qint64>(last.value(QStringLiteral("at")).toDouble());
    const QJsonObject was = last.value(QStringLiteral("pcs")).toObject();
    const QJsonObject kept = account->box().note(id, QStringLiteral("life:pcs")).toObject();
    // Neither what was told last nor what the account has is ever less than this: the record here may have been lost, or
    // put back from a backup, and the hours were played all the same.
    const auto grown = [&kept, &was](const QString& pc, QJsonObject share) {
        for (const QJsonObject* known : { &was, &kept }) {
            if (known->contains(pc) && known->value(pc) != share)
                share = joined(share, known->value(pc)).toObject();
        }
        return Share::fromJson(share).sessionsOnly().toJson();
    };
    // Nothing is told before the first look is over: a first number that is half is one everybody saw.
    // And nothing new while the record can't be read: it would be told, and not written down.
    if (!m_settled || m_firstRead || !m_readable || (!was.isEmpty() && now() - at < kTellEvery && now() >= at)) {
        QJsonObject out;
        for (auto it = was.constBegin(); it != was.constEnd(); ++it)
            out.insert(it.key(), grown(it.key(), it.value().toObject()));
        return out;
    }
    const QHash<QString, Share> shares = m_ledger.shares(plain(id), true);
    QJsonObject pcs;
    for (auto it = shares.cbegin(); it != shares.cend(); ++it) {
        // A PC on which nothing was played has nothing to say.
        const QJsonObject share = grown(it.key(), it->toJson());
        if (const Share all = Share::fromJson(share); !all.months.isEmpty() || !all.origins.isEmpty() || !all.worlds.isEmpty())
            pcs.insert(it.key(), share);
    }
    if (pcs != was)
        account->box().setNote(id, QStringLiteral("life:told"), QJsonObject{ { QStringLiteral("at"), now() }, { QStringLiteral("pcs"), pcs } });
    return pcs;
}

void LifeKeeper::joinAccount()
{
    PortalAccount::Service* account = PortalAccount::Service::get();
    connect(account, &PortalAccount::Service::stateChanged, this, [this] {
        m_life.reset();
        emit changed();
    });

    auto* sync = new PortalAccount::AccountSync(account, this);
    PortalAccount::AccountSync::Source life;
    life.key = QStringLiteral("life");
    life.always = true;
    life.ready = [this, account] { return m_settled && sharing(account->id()); };
    life.read = [this] { return toldShares(); };
    life.apply = [this, account](const QJsonObject& changed) {
        QJsonObject pcs = account->box().note(account->id(), QStringLiteral("life:pcs")).toObject();
        for (auto it = changed.begin(); it != changed.end(); ++it)
            pcs.insert(it.key(), it.value());
        account->box().setNote(account->id(), QStringLiteral("life:pcs"), pcs);
        m_life.reset();
        emit this->changed();
    };
    life.join = joined;
    life.before = [this, account](const QJsonObject& there) { heed(account->id(), there.value(m_ledger.pc()).toObject(), true); };
    life.heard = [this] {
        m_heard.start();
        // A card may have waited for it.
        PortalAccount::Later::get()->nudge();
    };
    m_hearAgain = [sync] { sync->back(QStringLiteral("life")); };
    life.cleared = [this, account](double at) {
        // The statistics were deleted, here or on another PC. What was played before stays on this PC, for the player,
        // and is never told again.
        m_ledger.forget(plain(account->id()), static_cast<qint64>(at));
        account->box().setNote(account->id(), QStringLiteral("life:pcs"), QJsonValue());
        account->box().setNote(account->id(), QStringLiteral("life:told"), QJsonValue());
        // The page went with them, so what is played from now on is not "as it was".
        account->box().setNote(account->id(), QStringLiteral("card:sent"), QJsonValue());
        m_cardThere = 0;
        dirty();
    };
    sync->add(life);
    connect(this, &LifeKeeper::changed, sync, [sync] { sync->touched(QStringLiteral("life")); });
    // Statistics switched on again: from here on it is told.
    connect(account, &PortalAccount::Account::meChanged, sync, [sync, this, account] {
        const QJsonObject prefs = account->me().value(QStringLiteral("prefs")).toObject();
        const QJsonValue there = account->me().value(QStringLiteral("card"));
        m_cardThere = there.isDouble() ? static_cast<qint64>(there.toDouble()) : 0;
        // The account has the one answer to who may see the page, for every PC, and an account made anew has none.
        // Kept here for when it cannot be asked.
        if (const QJsonValue told = prefs.value(QStringLiteral("told")); told.isBool() && told.toBool() != account->box().note(account->id(), QStringLiteral("card:told")).toBool()) {
            account->box().setNote(account->id(), QStringLiteral("card:told"), told.toBool());
            PortalAccount::Later::get()->nudge();
            emit changed();
        }
        // The account says itself whether its page has a summary, whoever took it away and wherever: statistics switched
        // off and on, or an account deleted and made anew. What this PC sent before that is no longer there.
        if ((prefs.value(QStringLiteral("stats")) == QJsonValue(false) || (there.isDouble() && m_cardThere == 0))
            && !account->box().note(account->id(), QStringLiteral("card:sent")).toObject().value(QStringLiteral("card")).toObject().isEmpty()) {
            account->box().setNote(account->id(), QStringLiteral("card:sent"), QJsonValue());
            PortalAccount::Later::get()->nudge();
        }
        const bool on = sharing(account->id());
        if (std::exchange(m_shared, on) == on)
            return;
        if (on)
            sync->back(QStringLiteral("life"));
        emit changed();
    });

    PortalAccount::Later::Section card;
    card.name = QStringLiteral("card");
    card.take = [this](const QString& who) { return cardDue(who); };
    // The first one goes right after the player said who may see it. A friend may be looking already.
    card.soon = [this, account](const QString& who) {
        return m_cardThere == 0 && account->box().note(who, QStringLiteral("card:sent")).toObject().value(QStringLiteral("card")).toObject().isEmpty();
    };
    card.done = [this, account](const QString& who, const QJsonValue& sent, const QJsonValue& answer) {
        const QString error = answer.toObject().value(QStringLiteral("error")).toString();
        if (error == QLatin1String("stats_off"))
            return;
        // Not now, as when another PC was a moment sooner: not again before the account can take one.
        if (PortalAccount::Later::notNow(error)) {
            account->box().setNote(who, QStringLiteral("card:sent"),
                                   QJsonObject{ { QStringLiteral("at"), now() - kTellEvery + kTellAgain }, { QStringLiteral("card"), account->box().note(who, QStringLiteral("card:sent")).toObject().value(QStringLiteral("card")).toObject() } });
            QTimer::singleShot(static_cast<int>(kTellAgain) + 1000, this, [] { PortalAccount::Later::get()->nudge(); });
            return;
        }
        // One that was turned down is not what the page shows, and is tried again when the next is due.
        account->box().setNote(who, QStringLiteral("card:sent"),
                               QJsonObject{ { QStringLiteral("at"), now() }, { QStringLiteral("card"), error.isEmpty() ? sent : QJsonValue(QJsonObject()) } });
    };
    PortalAccount::Later::get()->add(card);
}

QJsonValue LifeKeeper::cardDue(const QString& account)
{
    if (!sharing(account) || !told() || m_firstRead || plain(account) != player())
        return {};
    const QJsonObject last = PortalAccount::Service::get()->box().note(account, QStringLiteral("card:sent")).toObject();
    // Another PC may have sent one since: it had this one's hours in it as well.
    const qint64 at = std::max(static_cast<qint64>(last.value(QStringLiteral("at")).toDouble()), m_cardThere);
    if (now() >= at && now() - at < kTellEvery)
        return {};
    // Two PCs make this card in turn. Each makes it from what the account has of both, read just now, and not from what
    // it knows better itself: else the hours on the profile go up and down with whichever was used last.
    if (!m_heard.isValid() || m_heard.elapsed() > kFreshFor) {
        if (m_hearAgain && (!m_askedFor.isValid() || m_askedFor.elapsed() > kFreshFor / 6)) {
            m_askedFor.start();
            // Not from within the round that asks for the card.
            QTimer::singleShot(0, this, [this] { m_hearAgain(); });
        }
        return {};
    }
    // What was to be forgotten is not in it.
    QJsonObject pcs = PortalAccount::Service::get()->box().note(account, QStringLiteral("life:pcs")).toObject();
    const QJsonObject own = toldShares();
    for (auto it = own.constBegin(); it != own.constEnd(); ++it)
        pcs.insert(it.key(), it.value());
    QHash<QString, Share> shares;
    for (auto it = pcs.constBegin(); it != pcs.constEnd(); ++it)
        shares.insert(it.key(), Share::fromJson(it.value().toObject()).sessionsOnly());
    const QJsonObject card = cardOf(shown(lifeOf(shares), player(), true));
    if (card.isEmpty())
        return {};
    if (card == last.value(QStringLiteral("card")).toObject()) {
        // As it was: looked at again when the next one is due.
        PortalAccount::Service::get()->box().setNote(account, QStringLiteral("card:sent"), QJsonObject{ { QStringLiteral("at"), now() }, { QStringLiteral("card"), card } });
        return {};
    }
    return card;
}

QJsonObject LifeKeeper::ownCard() const
{
    // Half read, it would be less than what is known.
    if (m_firstRead || !told() || !sharing(PortalAccount::Service::get()->id()) || plain(PortalAccount::Service::get()->id()) != player())
        return {};
    return cardOf(life());
}

bool LifeKeeper::told() const
{
    return PortalAccount::Service::available() && PortalAccount::Service::get()->box().note(PortalAccount::Service::get()->id(), QStringLiteral("card:told")).toBool();
}

bool LifeKeeper::tellDue() const
{
    // Not before the account has said whether it was answered on another PC.
    return PortalAccount::Service::available() && PortalAccount::Service::get()->signedIn() && !PortalAccount::Service::get()->me().isEmpty() && !told();
}

}  // namespace Portal::Lifetime
