// SPDX-License-Identifier: GPL-3.0-only
#include "PlayStats.h"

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
#include "Service.h"
#include "AccountStore.h"

namespace PortalAccount {

namespace {

const int kWaitingAtMost = 400;
// What the service takes for one world.
const qint64 kStatsFileAtMost = 500 * 1024;

QString waitingNote()
{
    return QStringLiteral("stats:waiting");
}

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
    static PlayStats* stats = new PlayStats(Service::get());
    return stats;
}

PlayStats::PlayStats(Account* account) : QObject(account), m_service(account)
{
    m_clock = [] {
        static QElapsedTimer since = [] {
            QElapsedTimer timer;
            timer.start();
            return timer;
        }();
        return since.elapsed();
    };
    // What waited for a connection goes once the account is signed in again.
    connect(m_service, &Account::meChanged, this, [this] {
        noteChoice();
        send();
    });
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
}

void PlayStats::forget()
{
    m_full = false;
    if (m_service->signedIn())
        m_service->box().setNote(m_service->id(), waitingNote(), QJsonValue());
}

void PlayStats::stopped(const QString& instanceId, bool crashed)
{
    const auto found = m_running.constFind(instanceId);
    if (found == m_running.constEnd())
        return;
    const Running run = found.value();
    m_running.erase(found);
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
        waiting.append(playRecord(QUuid::createUuid().toString(QUuid::WithoutBraces), run.start, run.start + played, offset, run.game, crashed));
        while (waiting.size() > kWaitingAtMost)
            waiting.removeFirst();
        m_service->box().setNote(account, waitingNote(), waiting);
    }
    send();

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
    for (const auto& value : worlds) {
        const QJsonObject world = value.toObject();
        const QJsonObject body{ { QStringLiteral("year"), year },
                                { QStringLiteral("pack"), run.game.name.left(80) },
                                { QStringLiteral("fresh"), world.value(QStringLiteral("fresh")).toBool() },
                                { QStringLiteral("stats"), world.value(QStringLiteral("stats")) } };
        m_service->call(this, "PUT", QStringLiteral("/stats/worlds/") + worldKey(account, instanceId, world.value(QStringLiteral("folder")).toString()), body,
                        [](const Reply&) {});
    }
}

void PlayStats::send()
{
    if (m_sending || m_full || !m_service->signedIn() || !wanted(m_service->id()))
        return;
    const QString account = m_service->id();
    const QJsonArray all = m_service->box().note(account, waitingNote()).toArray();
    if (all.isEmpty())
        return;
    // The service takes five hundred at a time.
    constexpr qsizetype kAtOnce = 500;
    QJsonArray waiting;
    for (qsizetype i = 0; i < all.size() && i < kAtOnce; ++i)
        waiting.append(all.at(i));
    const bool moreWaits = all.size() > kAtOnce;
    m_sending = true;
    m_service->call(this, "POST", QStringLiteral("/stats/plays"), { { QStringLiteral("plays"), waiting } }, [this, account, waiting, moreWaits](const Reply& reply) {
        m_sending = false;
        // Taken, or refused for good (statistics were switched off elsewhere): either way they stop waiting.
        // Not reached at all: they stay, and go with the next session or the next sign-in.
        if (!reply.ok && (reply.status == 0 || reply.status >= 500 || reply.status == 401 || reply.status == 429))
            return;
        // Each session the service did not take is named with a reason. Two of them mean "later": one too many for
        // this request, and no room left. Every other one is refused for good and stops waiting like the taken ones.
        QSet<QString> later;
        for (const auto& value : reply.body.value(QStringLiteral("rejected")).toArray()) {
            const QString why = value.toObject().value(QStringLiteral("why")).toString();
            if (why == QLatin1String("over") || why == QLatin1String("full"))
                later.insert(value.toObject().value(QStringLiteral("id")).toString());
            m_full = m_full || why == QLatin1String("full");
        }
        QJsonArray left = m_service->box().note(account, waitingNote()).toArray();
        for (const auto& sent : waiting) {
            const QString id = sent.toObject().value(QStringLiteral("id")).toString();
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
        if (reply.ok && moreWaits && later.isEmpty())
            send();
    });
}

}  // namespace PortalAccount
