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
#include <QTimeZone>
#include <QtConcurrentRun>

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

namespace Portal::Lifetime {

namespace {

// The worlds of Minecraft's own folder, as an origin.
const QString kOwnFolder = QStringLiteral("minecraft-folder");
constexpr qint64 kDay = 24LL * 60 * 60 * 1000;
// A profile is not a live feed: the account hears of new hours every third day at most.
constexpr qint64 kTellEvery = 3 * kDay;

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
    return Home::SessionRecorder::ensure(FS::PathCombine(APPLICATION->dataRoot(), "portal-sessions.json"));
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
    m_ledger.onMachine(machine());
    QFile seen(m_path + QStringLiteral(".seen"));
    if (!m_firstRead && seen.open(QIODevice::ReadOnly)) {
        const QJsonObject kept = QJsonDocument::fromJson(seen.readAll()).object();
        for (auto it = kept.constBegin(); it != kept.constEnd(); ++it)
            m_signatures.insert(it.key(), it.value().toString());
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
    QJsonObject seen;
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
    connect(recorder(), &Home::SessionRecorder::recorded, this, &LifeKeeper::takeSessions);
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
    QTimer::singleShot(12000, this, [this] {
        takeSessions();
        lookAt({});
        if (ownFolder() && !m_worldsWaiting.contains(kOwnFolder))
            m_worldsWaiting.append(kOwnFolder);
    });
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
        // Copied, imported or put back since the last look.
        if (m_begun && m_ledger.originOf(instance->id()).isEmpty())
            lookAt(instance->id());
    }
}

void LifeKeeper::gameChanged(bool up)
{
    auto* instance = qobject_cast<BaseInstance*>(sender());
    if (!instance || !up)
        return;
    Playing playing;
    playing.at = now();
    if (LaunchController* controller = instance->launchController())
        playing.player = plain(controller->playerId());
    m_playing.insert(instance->id(), playing);
    if (!m_hands)
        m_hands = HandsSource::make();
    if (m_hands && !m_handsTimer.isActive()) {
        m_sinceLook.start();
        m_handsTimer.start();
    }
}

void LifeKeeper::lookAtHands()
{
    const qint64 since = m_sinceLook.restart();
    const qint64 untouched = m_hands ? m_hands->untouched() : -1;
    bool any = false;
    for (auto it = m_playing.begin(); it != m_playing.end(); ++it) {
        BaseInstance* instance = APPLICATION->instances()->getInstanceById(it.key());
        LaunchTask* task = instance && instance->isRunning() ? instance->getLaunchTask() : nullptr;
        if (!task)
            continue;
        any = true;
        it->hands.look(now(), since, m_hands && m_hands->inFront(task->pid()), untouched);
    }
    if (!any)
        m_handsTimer.stop();
}

void LifeKeeper::takeSessions()
{
    bool changed = false;
    const QList<Home::Session> sessions = recorder()->log().sessions();
    for (const Home::Session& one : sessions) {
        const auto playing = m_playing.find(one.instanceId);
        const bool fresh = playing != m_playing.end() && one.start >= playing->at - 60 * 1000;
        if (m_ledger.has(one.instanceId, one.start) && !fresh)
            continue;
        BaseInstance* instance = APPLICATION->instances()->getInstanceById(one.instanceId);
        if (instance && !counted(instance))
            continue;
        Session session{ one.instanceId, {}, one.start, one.seconds, {}, 0, 0 };
        if (fresh) {
            const qint64 end = one.start + one.seconds * 1000;
            playing->hands.settle(end);
            const Hands::Piece hands = playing->hands.take(one.start, end);
            session.player = playing->player;
            session.on = hands.on / 1000;
            session.off = hands.off / 1000;
            m_playing.erase(playing);
            m_toLook.insert(one.instanceId);
            m_settle.start();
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

void LifeKeeper::lookAtInstances()
{
    QList<Seen> seen;
    const QSet<QString> looking = std::exchange(m_toLook, {});
    for (const QString& id : looking) {
        BaseInstance* instance = APPLICATION->instances()->getInstanceById(id);
        // While a game is up its counter and its history say different things.
        if (!instance || instance->isRunning() || !counted(instance))
            continue;
        SettingsObject* settings = instance->settings();
        seen.append({ id, settings->get("uuid").toString(), settings->get("LifetimeOrigin").toString(), settings->get("LifetimeUndated").toLongLong(),
                      settings->get("LifetimeOwner").toString(), settings->get("totalTimePlayed").toLongLong(), instance->name(), packOf(instance), {} });
        if (!m_worldsWaiting.contains(id))
            m_worldsWaiting.append(id);
    }
    if (!seen.isEmpty()) {
        const QList<Mark> marks = m_ledger.look(seen, now());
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
    if (m_readingWorlds || m_worldsWaiting.isEmpty())
        return;
    if (!m_playing.isEmpty() && m_handsTimer.isActive()) {
        QTimer::singleShot(60 * 1000, this, &LifeKeeper::readNextWorlds);
        return;
    }
    const QString id = m_worldsWaiting.takeFirst();
    const bool alone = id == kOwnFolder;
    auto* instance = alone ? nullptr : qobject_cast<MinecraftInstance*>(APPLICATION->instances()->getInstanceById(id));
    const QString origin = alone ? kOwnFolder : m_ledger.originOf(id);
    const QString root = alone ? ownFolderPath() : instance ? instance->gameRoot() : QString();
    if (root.isEmpty() || origin.isEmpty()) {
        QTimer::singleShot(0, this, &LifeKeeper::readNextWorlds);
        return;
    }
    m_readingWorlds = true;
    const QStringList who = players();
    const QHash<QString, QString> before = m_signatures;
    QPointer<LifeKeeper> self(this);
    (void)QtConcurrent::run(&m_pool, [self, id, origin, root, who, before, alone] {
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
            [self, id, origin, alone, fresh, signatures] {
                if (!self)
                    return;
                self->m_readingWorlds = false;
                for (auto it = self->m_signatures.begin(); it != self->m_signatures.end();)
                    it = it.key().startsWith(id + QLatin1Char('|')) ? self->m_signatures.erase(it) : std::next(it);
                self->m_signatures.insert(signatures);
                self->tookWorlds(origin, alone, fresh);
                self->readNextWorlds();
            },
            Qt::QueuedConnection);
    });
}

void LifeKeeper::tookWorlds(const QString& origin, bool alone, const QHash<QString, QList<GameStats::Place>>& byPlayer)
{
    if (byPlayer.isEmpty()) {
        if (m_firstRead && m_worldsWaiting.isEmpty()) {
            m_firstRead = false;
            emit changed();
        }
        return;
    }
    QList<WorldSeen> worlds;
    for (auto who = byPlayer.cbegin(); who != byPlayer.cend(); ++who) {
        for (const GameStats::Place& place : who.value()) {
            qint64 first = 0;
            for (const GameStats::Advancement& one : place.advancements) {
                if (one.at > 0 && (first == 0 || one.at < first))
                    first = one.at;
            }
            const bool world = place.kind == QLatin1String("world");
            // A server's counts are one player's wherever it is joined from, but Portal keeps them by instance.
            const QString lineage = world ? lineageOf(place.seed, first, place.name) : ownerTag(origin + QLatin1Char('|') + place.key).left(12);
            worlds.append(seenIn(place, who.key(), lineage));
            m_ledger.dated(who.key(), first);
            const bool played = place.mode != QLatin1String("creative") && place.mode != QLatin1String("spectator");
            for (const GameStats::Advancement& one : place.advancements) {
                const QString key = played ? firstOf(one.id) : QString();
                if (!key.isEmpty())
                    m_ledger.dated(who.key(), one.at, key);
            }
        }
    }
    m_ledger.look(origin, worlds, now(), alone);
    if (m_worldsWaiting.isEmpty())
        m_firstRead = false;
    dirty();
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
    if (const std::optional<Mark> mark = m_ledger.countDoubt(instance)) {
        tell(*mark);
        dirty();
    }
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

const Life& LifeKeeper::life() const
{
    const QString who = player();
    if (m_life && m_lifeOf == who)
        return *m_life;
    QHash<QString, Share> shares = m_ledger.shares(who, QTimeZone::systemTimeZone(), false);
    if (PortalAccount::Service::available()) {
        PortalAccount::Service* account = PortalAccount::Service::get();
        if (plain(account->id()) == who) {
            const QJsonObject others = account->box().note(account->id(), QStringLiteral("life:pcs")).toObject();
            for (auto it = others.constBegin(); it != others.constEnd(); ++it) {
                const Share there = Share::fromJson(it.value().toObject());
                const auto here = shares.constFind(it.key());
                // This PC's own, as the account remembers it: more than is here when the data folder was put back.
                shares.insert(it.key(), here == shares.cend() || here->rev > there.rev ? (here == shares.cend() ? there : *here) : Share::merged(*here, there));
            }
        }
    }
    m_life = lifeOf(shares.values());
    m_lifeOf = who;
    return *m_life;
}

bool LifeKeeper::sharing(const QString& account) const
{
    // Statistics off means off: nothing of it leaves this PC, and the numbers stay here for the player.
    return !account.isEmpty() && PortalAccount::PlayStats::get()->wanted(account);
}

QJsonObject LifeKeeper::toldShares()
{
    PortalAccount::Service* account = PortalAccount::Service::get();
    const QString id = account->id();
    const QJsonObject last = account->box().note(id, QStringLiteral("life:told")).toObject();
    const qint64 at = static_cast<qint64>(last.value(QStringLiteral("at")).toDouble());
    const QJsonObject was = last.value(QStringLiteral("pcs")).toObject();
    // Nothing is told before the first look is over: a first number that is half is one everybody saw.
    if (m_firstRead || (!was.isEmpty() && now() - at < kTellEvery && now() >= at))
        return was;
    const QHash<QString, Share> shares = m_ledger.shares(plain(id), QTimeZone::systemTimeZone(), true);
    QJsonObject pcs;
    for (auto it = shares.cbegin(); it != shares.cend(); ++it) {
        // A PC on which nothing was played has nothing to say.
        if (*it != Share{} && (!it->months.isEmpty() || !it->origins.isEmpty() || !it->worlds.isEmpty()))
            pcs.insert(it.key(), it->toJson());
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
    life.ready = [this, account] { return sharing(account->id()); };
    life.read = [this] { return toldShares(); };
    life.apply = [this, account](const QJsonObject& changed) {
        QJsonObject pcs = account->box().note(account->id(), QStringLiteral("life:pcs")).toObject();
        for (auto it = changed.begin(); it != changed.end(); ++it)
            pcs.insert(it.key(), it.value());
        account->box().setNote(account->id(), QStringLiteral("life:pcs"), pcs);
        m_life.reset();
        emit this->changed();
    };
    life.cleared = [this, account](double at) {
        // The statistics were deleted, here or on another PC. What was played before stays on this PC, for the player,
        // and is never told again.
        m_ledger.forget(plain(account->id()), static_cast<qint64>(at));
        account->box().setNote(account->id(), QStringLiteral("life:pcs"), QJsonValue());
        account->box().setNote(account->id(), QStringLiteral("life:told"), QJsonValue());
        dirty();
    };
    sync->add(life);
    connect(this, &LifeKeeper::changed, sync, [sync] { sync->touched(QStringLiteral("life")); });
    // Statistics switched on again: from here on it is told.
    connect(account, &PortalAccount::Account::meChanged, sync, [sync, this, account] {
        const bool on = sharing(account->id());
        if (std::exchange(m_shared, on) != on && on)
            sync->back(QStringLiteral("life"));
    });

    PortalAccount::Later::Section card;
    card.name = QStringLiteral("card");
    card.take = [this](const QString& who) { return cardDue(who); };
    card.done = [account](const QString& who, const QJsonValue& sent, const QJsonValue& answer) {
        if (PortalAccount::Later::notNow(answer.toObject().value(QStringLiteral("error")).toString()))
            return;
        account->box().setNote(who, QStringLiteral("card:sent"), QJsonObject{ { QStringLiteral("at"), now() }, { QStringLiteral("card"), sent } });
    };
    PortalAccount::Later::get()->add(card);
}

QJsonValue LifeKeeper::cardDue(const QString& account)
{
    if (!sharing(account) || !told() || m_firstRead || plain(account) != player())
        return {};
    const QJsonObject last = PortalAccount::Service::get()->box().note(account, QStringLiteral("card:sent")).toObject();
    const qint64 at = static_cast<qint64>(last.value(QStringLiteral("at")).toDouble());
    if (now() >= at && now() - at < kTellEvery)
        return {};
    // What was to be forgotten is not on it.
    QHash<QString, Share> shares = m_ledger.shares(plain(account), QTimeZone::systemTimeZone(), true);
    const QJsonObject others = PortalAccount::Service::get()->box().note(account, QStringLiteral("life:pcs")).toObject();
    for (auto it = others.constBegin(); it != others.constEnd(); ++it) {
        if (!shares.contains(it.key()))
            shares.insert(it.key(), Share::fromJson(it.value().toObject()));
    }
    const QJsonObject card = cardOf(lifeOf(shares.values()));
    if (card.isEmpty() || card == last.value(QStringLiteral("card")).toObject())
        return {};
    return card;
}

bool LifeKeeper::told() const
{
    return PortalAccount::Service::available() && PortalAccount::Service::get()->box().note(PortalAccount::Service::get()->id(), QStringLiteral("card:told")).toBool();
}

bool LifeKeeper::tellDue() const
{
    return PortalAccount::Service::available() && PortalAccount::Service::get()->signedIn() && sharing(PortalAccount::Service::get()->id()) && !told() && !m_firstRead &&
           life().total >= 60 * 60;
}

void LifeKeeper::setTold()
{
    if (!PortalAccount::Service::available())
        return;
    PortalAccount::Service* account = PortalAccount::Service::get();
    account->box().setNote(account->id(), QStringLiteral("card:told"), true);
    PortalAccount::Later::get()->nudge();
    emit changed();
}

}  // namespace Portal::Lifetime
