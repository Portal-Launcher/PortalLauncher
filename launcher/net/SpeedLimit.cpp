// SPDX-License-Identifier: GPL-3.0-only
#include "SpeedLimit.h"

#include <QCoreApplication>
#include <QElapsedTimer>

#include <algorithm>
#include <limits>
#include <utility>

#include "Application.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"

namespace Net {

namespace {
constexpr int TURN_MS = 50;
}  // namespace

void Bucket::setRate(qint64 perSecond, qint64 nowMs)
{
    fill(nowMs);
    m_rate = std::max<qint64>(0, perSecond);
    // A limit that was just lifted or changed owes nothing from before.
    m_held = 0;
}

void Bucket::fill(qint64 nowMs)
{
    const qint64 passed = std::max<qint64>(0, nowMs - m_at);
    m_at = nowMs;
    // A quarter of a second's worth at most: a quiet minute is not saved up for a burst.
    m_held = std::min(m_held + static_cast<double>(m_rate) * static_cast<double>(passed) / 1000.0, static_cast<double>(m_rate) / 4.0);
}

qint64 Bucket::allowed(qint64 nowMs)
{
    if (m_rate == 0)
        return std::numeric_limits<qint64>::max();
    fill(nowMs);
    return std::max<qint64>(0, static_cast<qint64>(m_held));
}

void Bucket::spend(qint64 bytes, qint64 nowMs)
{
    if (m_rate == 0)
        return;
    fill(nowMs);
    m_held -= static_cast<double>(bytes);
}

int Bucket::owedMs(qint64 nowMs)
{
    if (m_rate == 0)
        return 0;
    fill(nowMs);
    if (m_held >= 0)
        return 0;
    return static_cast<int>(std::min(60000.0, -m_held * 1000.0 / static_cast<double>(m_rate))) + 1;
}

SpeedLimit* SpeedLimit::get()
{
    static QPointer<SpeedLimit> one;
    if (!one)
        one = new SpeedLimit(QCoreApplication::instance());
    return one;
}

SpeedLimit::SpeedLimit(QObject* parent) : QObject(parent)
{
    m_turns.setInterval(TURN_MS);
    connect(&m_turns, &QTimer::timeout, this, &SpeedLimit::turn);
    for (const char* id : { "DownloadLimit", "DownloadLimitWhen" }) {
        if (const auto setting = APPLICATION->settings()->getSetting(QLatin1String(id)))
            connect(setting.get(), &Setting::SettingChanged, this, &SpeedLimit::read);
    }
    connect(APPLICATION, &Application::updateAllowedChanged, this, &SpeedLimit::read);
    read();
}

void SpeedLimit::read()
{
    const bool was = makingWay();
    m_chosen = std::max<qint64>(0, APPLICATION->settings()->get("DownloadLimit").toLongLong()) * 1024;
    apply();
    if (makingWay() != was)
        emit wayChanged();
}

void SpeedLimit::apply()
{
    // Games running is the one thing that stops an update, and what this waits for too.
    const bool holds = APPLICATION->settings()->get("DownloadLimitWhen").toString() != QLatin1String("playing") || !APPLICATION->updatesAreAllowed();
    const qint64 rate = m_chosen > 0 ? (holds ? m_chosen : 0) : m_starting || m_waited ? 0 : m_way.rate();
    if (rate == m_bucket.rate())
        return;
    m_bucket.setRate(rate, now());
    emit changed();
}

void SpeedLimit::setPlay(MakeWay::Play play)
{
    if (play == m_way.play())
        return;
    const bool was = makingWay();
    const bool full = m_way.full();
    m_way.setPlay(play, now());
    apply();
    if (makingWay() != was || m_way.full() != full)
        emit wayChanged();
}

void SpeedLimit::felt(bool busy)
{
    m_way.felt(busy, now());
    apply();
}

void SpeedLimit::setStarting(bool starting)
{
    m_starting = starting;
    apply();
}

void SpeedLimit::setWaited(bool waited)
{
    m_waited = waited;
    apply();
}

void SpeedLimit::setFull(bool full)
{
    m_way.setFull(full);
    apply();
    emit wayChanged();
}

void SpeedLimit::passed(qint64 bytes)
{
    m_way.passed(bytes, now());
}

qint64 SpeedLimit::now()
{
    static const QElapsedTimer clock = [] {
        QElapsedTimer started;
        started.start();
        return started;
    }();
    return clock.elapsed();
}

void SpeedLimit::queue(QObject* owner, Reader reader)
{
    const bool there = std::any_of(m_waiting.cbegin(), m_waiting.cend(), [owner](const Waiting& one) { return one.owner == owner; });
    if (!there)
        m_waiting.append({ owner, std::move(reader) });
    if (!m_turns.isActive())
        m_turns.start();
}

// Everyone waiting gets an equal part; what one has no use for goes to those after it.
void SpeedLimit::turn()
{
    QList<Waiting> round = std::exchange(m_waiting, {});
    round.removeIf([](const Waiting& one) { return !one.owner; });
    while (!round.isEmpty()) {
        const Waiting one = round.takeFirst();
        const qint64 share = m_bucket.allowed(now()) / (round.size() + 1);
        if (share == 0) {
            // Not enough for everybody: these are the first next time.
            round.prepend(one);
            break;
        }
        if (one.owner)
            one.reader(share);
    }
    m_waiting = round + m_waiting;
    if (m_waiting.isEmpty())
        m_turns.stop();
}

void SpeedLimit::spend(qint64 bytes)
{
    moved();
    m_bucket.spend(bytes, now());
}

int SpeedLimit::owedMs()
{
    return m_bucket.owedMs(now());
}

bool SpeedLimit::movedWithin(int ms) const
{
    return m_movedAt > 0 && now() - m_movedAt < ms;
}

void SpeedLimit::moved()
{
    m_movedAt = std::max<qint64>(1, now());
}

}  // namespace Net
