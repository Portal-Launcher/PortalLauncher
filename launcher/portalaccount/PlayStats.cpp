// SPDX-License-Identifier: GPL-3.0-only
#include "PlayStats.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QSet>
#include <QUuid>
#include <QtConcurrentRun>

#include <algorithm>

#include "BaseInstance.h"
#include "AccountStore.h"
#include "Later.h"
#include "Service.h"

namespace PortalAccount {

namespace {

const int kWaitingAtMost = 400;
// What the service takes for one world.
const qint64 kStatsFileAtMost = 500 * 1024;

QString waitingNote()
{
    return QStringLiteral("stats:waiting");
}

// What the game counted in each world played, by the world's key: the newest reading of a world replaces the one before.
QString worldsNote()
{
    return QStringLiteral("stats:worlds");
}

// Games that are up, by instance, as last written down: { id, start, seenAt, offset, game }.
QString openNote()
{
    return QStringLiteral("stats:open");
}

// How often a game that is up is written down: what a PC that goes off without warning loses at most.
constexpr int kMarkEvery = 5 * 60 * 1000;

// What the service takes in one round.
constexpr qsizetype kPlaysAtOnce = 500;
constexpr qsizetype kWorldsAtOnce = 200;
constexpr qsizetype kWorldBytesAtOnce = 2 * 1024 * 1024;


QString dashed(const QString& id)
{
    const QUuid uuid = QUuid::fromString(id.contains(QLatin1Char('-')) ? id : QString(id).insert(8, QLatin1Char('-')).insert(13, QLatin1Char('-')).insert(18, QLatin1Char('-')).insert(23, QLatin1Char('-')));
    return uuid.isNull() ? QString() : uuid.toString(QUuid::WithoutBraces);
}

}  // namespace

QJsonObject playRecord(const QString& id, qint64 startMs, qint64 endMs, int minutesEastOfUtc, const Game& game, bool crashed)
{
    return QJsonObject{ { QStringLiteral("id"), id },
                        { QStringLiteral("start"), static_cast<double>(startMs) },
                        { QStringLiteral("seconds"), static_cast<double>(std::max<qint64>(0, (endMs - startMs) / 1000)) },
                        { QStringLiteral("offset"), minutesEastOfUtc },
                        { QStringLiteral("pack"), game.name.left(80) },
                        { QStringLiteral("minecraft"), game.minecraft },
                        { QStringLiteral("loader"), game.loader },
                        { QStringLiteral("crashed"), crashed } };
}

QString worldKey(const QString& accountId, const QString& instanceId, const QString& folder)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(accountId.toUtf8());
    hash.addData(QByteArrayView("\n"));
    hash.addData(instanceId.toUtf8());
    hash.addData(QByteArrayView("\n"));
    hash.addData(folder.toUtf8());
    return QString::fromLatin1(hash.result().toHex().left(40));
}

QJsonArray worldsPlayed(const QString& gameRoot, const QString& dashedUuid, qint64 sinceMs)
{
    QJsonArray out;
    if (dashedUuid.isEmpty())
        return out;
    const QDir saves(QDir(gameRoot).filePath(QStringLiteral("saves")));
    const QDateTime since = QDateTime::fromMSecsSinceEpoch(sinceMs);
    for (const QFileInfo& world : saves.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QFileInfo file(QDir(world.filePath()).filePath(QStringLiteral("stats/%1.json").arg(dashedUuid)));
        // A minute of slack: the game writes while it runs, and clocks of file systems are coarse.
        if (!file.isFile() || file.lastModified() < since.addSecs(-60) || file.size() > kStatsFileAtMost)
            continue;
        QFile opened(file.filePath());
        if (!opened.open(QIODevice::ReadOnly))
            continue;
        const QJsonObject stats = QJsonDocument::fromJson(opened.readAll()).object().value(QStringLiteral("stats")).toObject();
        if (stats.isEmpty())
            continue;
        const QDateTime made = world.birthTime();
        out.append(QJsonObject{ { QStringLiteral("folder"), world.fileName() }, { QStringLiteral("stats"), stats }, { QStringLiteral("fresh"), made.isValid() && made >= since } });
    }
    return out;
}

PlayStats* PlayStats::get()
{
    static PlayStats* stats = new PlayStats(Service::get(), Later::get());
    return stats;
}

PlayStats::PlayStats(Account* account, Later* later) : QObject(account), m_service(account), m_later(later)
{
    m_clock = [] {
        static QElapsedTimer since = [] {
            QElapsedTimer timer;
            timer.start();
            return timer;
        }();
        return since.elapsed();
    };
    // Whether statistics are on is remembered each time the service says; the round itself is planned by Later.
    connect(m_service, &Account::meChanged, this, [this] {
        noteChoice();
        m_later->nudge();
    });
    addSections();

    m_marks.setInterval(kMarkEvery);
    connect(&m_marks, &QTimer::timeout, this, &PlayStats::mark);
    // The launcher is closing while a game is up: where it stands is written down now.
    connect(qApp, &QCoreApplication::aboutToQuit, this, &PlayStats::mark);
    // Whatever the last run left open is kept, for this account now and for any other once it is chosen.
    connect(m_service, &Account::stateChanged, this, [this] { recover(m_service->id()); });
    recover(m_service->id());
    noteChoice();
}

void PlayStats::noteChoice()
{
    if (!m_service->signedIn() || m_service->me().isEmpty())
        return;
    const bool on = m_service->me().value(QStringLiteral("prefs")).toObject().value(QStringLiteral("stats")).toBool();
    m_service->box().setNote(m_service->id(), QStringLiteral("stats:on"), on ? QJsonValue(true) : QJsonValue());
}

bool PlayStats::wanted(const QString& account) const
{
    if (account.isEmpty() || account != m_service->id())
        return false;
    if (m_service->signedIn() && !m_service->me().isEmpty())
        return m_service->me().value(QStringLiteral("prefs")).toObject().value(QStringLiteral("stats")).toBool();
    return m_service->box().note(account, QStringLiteral("stats:on")).toBool();
}

void PlayStats::started(const QString& instanceId, const Game& game, const QString& gameRoot)
{
    // Noted even while statistics are off, so nothing has to be guessed if they are switched on
    // mid-game; whether anything is kept is decided when the game stops.
    Running run;
    run.game = game;
    run.root = gameRoot;
    run.start = QDateTime::currentMSecsSinceEpoch();
    run.account = m_service->id();
    run.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_running.insert(instanceId, run);
}

void PlayStats::gameChanged(bool up)
{
    const auto* instance = qobject_cast<BaseInstance*>(sender());
    if (up && instance)
        gameUp(instance->id());
}

void PlayStats::gameUp(const QString& instanceId)
{
    const auto found = m_running.find(instanceId);
    if (found == m_running.end() || found->up)
        return;
    found->up = true;
    found->start = QDateTime::currentMSecsSinceEpoch();
    found->upAt = m_clock();
    mark();
    if (!m_marks.isActive())
        m_marks.start();
}

void PlayStats::mark()
{
    const int offset = QDateTime::currentDateTime().offsetFromUtc() / 60;
    QHash<QString, QJsonObject> byAccount;
    for (auto it = m_running.cbegin(); it != m_running.cend(); ++it) {
        const Running& run = it.value();
        if (!run.up || !wanted(run.account))
            continue;
        QJsonObject& open = byAccount[run.account];
        if (open.isEmpty())
            open = m_service->box().note(run.account, openNote()).toObject();
        // Measured as the session itself is: from when the game came up, on the clock that only goes forward.
        const qint64 played = std::clamp<qint64>(m_clock() - run.upAt, 0, kLongest);
        open.insert(it.key(), QJsonObject{ { QStringLiteral("id"), run.id },
                                           { QStringLiteral("start"), static_cast<double>(run.start) },
                                           { QStringLiteral("seenAt"), static_cast<double>(run.start + played) },
                                           { QStringLiteral("offset"), offset },
                                           { QStringLiteral("game"), run.game.json() } });
    }
    for (auto it = byAccount.cbegin(); it != byAccount.cend(); ++it)
        m_service->box().setNote(it.key(), openNote(), it.value());
    if (std::none_of(m_running.cbegin(), m_running.cend(), [](const Running& run) { return run.up; }))
        m_marks.stop();
}

void PlayStats::recover(const QString& account)
{
    if (account.isEmpty())
        return;
    QJsonObject open = m_service->box().note(account, openNote()).toObject();
    if (open.isEmpty())
        return;
    QJsonArray waiting = m_service->box().note(account, waitingNote()).toArray();
    bool kept = false;
    for (const QString& instanceId : open.keys()) {
        // Still up in this run of the launcher: it ends the ordinary way.
        const auto running = m_running.constFind(instanceId);
        if (running != m_running.constEnd() && running->account == account)
            continue;
        const QJsonObject left = open.take(instanceId).toObject();
        const qint64 start = static_cast<qint64>(left.value(QStringLiteral("start")).toDouble());
        const qint64 end = std::min(static_cast<qint64>(left.value(QStringLiteral("seenAt")).toDouble()), start + kLongest);
        // The game went down with the launcher or the PC: kept as a session up to the last mark, not called a crash.
        if (start > 0 && end - start >= 5000 && wanted(account)) {
            waiting.append(playRecord(left.value(QStringLiteral("id")).toString(), start, end, left.value(QStringLiteral("offset")).toInt(),
                                      Game::read(left.value(QStringLiteral("game")).toObject()), false));
            kept = true;
        }
    }
    while (waiting.size() > kWaitingAtMost)
        waiting.removeFirst();
    if (kept)
        m_service->box().setNote(account, waitingNote(), waiting);
    m_service->box().setNote(account, openNote(), open.isEmpty() ? QJsonValue() : QJsonValue(open));
    if (kept)
        m_later->nudge();
}

void PlayStats::forget()
{
    m_full = false;
    if (m_service->signedIn()) {
        m_service->box().setNote(m_service->id(), waitingNote(), QJsonValue());
        m_service->box().setNote(m_service->id(), worldsNote(), QJsonValue());
    }
}

void PlayStats::stopped(const QString& instanceId, bool crashed)
{
    const auto found = m_running.constFind(instanceId);
    if (found == m_running.constEnd())
        return;
    const Running run = found.value();
    m_running.erase(found);
    // It ends the ordinary way: its mark is not needed any more.
    QJsonObject open = m_service->box().note(run.account, openNote()).toObject();
    if (open.contains(instanceId)) {
        open.remove(instanceId);
        m_service->box().setNote(run.account, openNote(), open.isEmpty() ? QJsonValue() : QJsonValue(open));
    }
    // A start that never reached the game (it failed while downloading, or was cancelled) is not a session.
    // Another account was switched to while the game ran: the session is nobody's to keep.
    if (!run.up || !wanted(run.account))
        return;

    const QString account = run.account;
    // How long it ran is counted on a clock that only goes forward: setting the PC's clock mid-game changes nothing.
    const qint64 played = std::clamp<qint64>(m_clock() - run.upAt, 0, kLongest);
    // Under five seconds is a start that did not happen, not a session.
    if (played >= 5000) {
        const int offset = QDateTime::currentDateTime().offsetFromUtc() / 60;
        QJsonArray waiting = m_service->box().note(account, waitingNote()).toArray();
        waiting.append(playRecord(run.id, run.start, run.start + played, offset, run.game, crashed));
        while (waiting.size() > kWaitingAtMost)
            waiting.removeFirst();
        m_service->box().setNote(account, waitingNote(), waiting);
    }
    m_later->nudge();

    // What the game itself counted in the worlds that were played, as it stands now.
    // Reading them means opening files in every world that was played; not on the thread the window draws on.
    const int year = QDateTime::fromMSecsSinceEpoch(run.start).date().year();
    auto* reading = new QFutureWatcher<QJsonArray>(this);
    connect(reading, &QFutureWatcher<QJsonArray>::finished, this, [this, reading, run, account, year, instanceId] {
        reading->deleteLater();
        if (!m_service->signedIn() || !wanted(account))
            return;
        sendWorlds(reading->result(), run, account, year, instanceId);
    });
    reading->setFuture(QtConcurrent::run(worldsPlayed, run.root, dashed(account), run.start));
}

void PlayStats::sendWorlds(const QJsonArray& worlds, const Running& run, const QString& account, int year, const QString& instanceId)
{
    if (worlds.isEmpty())
        return;
    // Kept here until the next round of what can wait. A world played again before then replaces its own reading.
    QJsonObject kept = m_service->box().note(account, worldsNote()).toObject();
    for (const auto& value : worlds) {
        const QJsonObject world = value.toObject();
        const QString key = worldKey(account, instanceId, world.value(QStringLiteral("folder")).toString());
        kept.insert(key, QJsonObject{ { QStringLiteral("key"), key },
                                      { QStringLiteral("year"), year },
                                      { QStringLiteral("pack"), run.game.name.left(80) },
                                      { QStringLiteral("fresh"), world.value(QStringLiteral("fresh")).toBool() || kept.value(key).toObject().value(QStringLiteral("fresh")).toBool() },
                                      { QStringLiteral("stats"), world.value(QStringLiteral("stats")) } });
    }
    // A PC that has not reached the service in a long time keeps a few hundred worlds, not every world it ever played.
    while (kept.size() > kWaitingAtMost)
        kept.erase(kept.begin());
    m_service->box().setNote(account, worldsNote(), kept);
    m_later->nudge();
}

void PlayStats::addSections()
{
    Later::Section plays;
    plays.name = QStringLiteral("plays");
    plays.take = [this](const QString& account) -> QJsonValue {
        if (m_full || !wanted(account))
            return {};
        const QJsonArray all = m_service->box().note(account, waitingNote()).toArray();
        QJsonArray now;
        for (qsizetype i = 0; i < all.size() && i < kPlaysAtOnce; ++i)
            now.append(all.at(i));
        return now;
    };
    plays.done = [this](const QString& account, const QJsonValue& sent, const QJsonValue& answer) {
        const QJsonObject said = answer.toObject();
        if (Later::notNow(said.value(QStringLiteral("error")).toString()))
            return;
        // Each session the service did not take is named with a reason. Some mean "not now"; every other one is refused
        // for good and stops waiting like the taken ones.
        QSet<QString> later;
        for (const auto& value : said.value(QStringLiteral("rejected")).toArray()) {
            const QString why = value.toObject().value(QStringLiteral("why")).toString();
            if (Later::notNow(why))
                later.insert(value.toObject().value(QStringLiteral("id")).toString());
            m_full = m_full || why == QLatin1String("full");
        }
        QJsonArray left = m_service->box().note(account, waitingNote()).toArray();
        for (const auto& one : sent.toArray()) {
            const QString id = one.toObject().value(QStringLiteral("id")).toString();
            if (later.contains(id))
                continue;
            for (qsizetype i = 0; i < left.size(); ++i) {
                if (left.at(i).toObject().value(QStringLiteral("id")).toString() == id) {
                    left.removeAt(i);
                    break;
                }
            }
        }
        m_service->box().setNote(account, waitingNote(), left);
    };
    m_later->add(plays);

    Later::Section worlds;
    worlds.name = QStringLiteral("worlds");
    worlds.take = [this](const QString& account) -> QJsonValue {
        if (m_full || !wanted(account))
            return {};
        const QJsonObject kept = m_service->box().note(account, worldsNote()).toObject();
        QJsonArray now;
        // The service takes 4 MB in one round; a world's numbers can be large, so a round carries up to 2 MB of them.
        qsizetype bytes = 0;
        for (auto it = kept.constBegin(); it != kept.constEnd() && now.size() < kWorldsAtOnce; ++it) {
            const qsizetype size = QJsonDocument(it.value().toObject()).toJson(QJsonDocument::Compact).size();
            if (!now.isEmpty() && bytes + size > kWorldBytesAtOnce)
                break;
            bytes += size;
            now.append(it.value());
        }
        return now;
    };
    worlds.done = [this](const QString& account, const QJsonValue& sent, const QJsonValue& answer) {
        const QJsonObject said = answer.toObject();
        if (Later::notNow(said.value(QStringLiteral("error")).toString()))
            return;
        QSet<QString> later;
        for (const auto& value : said.value(QStringLiteral("rejected")).toArray()) {
            if (Later::notNow(value.toObject().value(QStringLiteral("why")).toString()))
                later.insert(value.toObject().value(QStringLiteral("key")).toString());
        }
        QJsonObject kept = m_service->box().note(account, worldsNote()).toObject();
        for (const auto& one : sent.toArray()) {
            const QString key = one.toObject().value(QStringLiteral("key")).toString();
            // A world read again while the round was out keeps its newer reading for the next one.
            if (!later.contains(key) && kept.value(key) == one)
                kept.remove(key);
        }
        m_service->box().setNote(account, worldsNote(), kept);
    };
    m_later->add(worlds);
}

}  // namespace PortalAccount
