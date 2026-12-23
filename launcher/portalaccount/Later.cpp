// SPDX-License-Identifier: GPL-3.0-only
#include "Later.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>

#include <algorithm>
#include <utility>

#include "Account.h"
#include "AccountStore.h"
#include "Service.h"

namespace PortalAccount {

namespace {

const QString kSentNote = QStringLiteral("later:sent");
// When a round is due because a game ended, and when the last few games did.
const QString kGameNote = QStringLiteral("later:game");
const QString kGamesNote = QStringLiteral("later:games");

bool nothing(const QJsonValue& value)
{
    return value.isNull() || value.isUndefined() || (value.isArray() && value.toArray().isEmpty()) || (value.isObject() && value.toObject().isEmpty());
}

}  // namespace

bool Later::notNow(const QString& why)
{
    return why == QLatin1String("later") || why == QLatin1String("slow_down") || why == QLatin1String("busy") || why == QLatin1String("over")
           || why == QLatin1String("full");
}

Later* Later::get()
{
    static Later* later = [] {
        Service* service = Service::get();
        auto* made = new Later(service);
        // How busy the service is: said in the hello of every line, and again whenever it changes.
        connect(service, &Service::heard, made, [made](const QJsonObject& message) {
            const QString kind = message.value(QStringLiteral("t")).toString();
            if (kind == QLatin1String("hello") && message.contains(QStringLiteral("pace")))
                made->hearPace(message.value(QStringLiteral("pace")).toObject());
            else if (kind == QLatin1String("pace"))
                made->hearPace(message);
        });
        service->addLaterSections(made);
        return made;
    }();
    return later;
}

Later::Later(Account* account) : QObject(account), m_account(account)
{
    m_now = [] { return QDateTime::currentMSecsSinceEpoch(); };
    m_timer.setSingleShot(true);
    // A plan more than a day ahead wakes after a day and is made again; one that is due sends.
    connect(&m_timer, &QTimer::timeout, this, [this] {
        if (m_plannedAt >= 0 && m_now() + 1000 >= m_plannedAt)
            sendNow();
        else
            nudge();
    });
    // Signed in again, or another account: what waits for it is planned anew.
    connect(m_account, &Account::stateChanged, this, &Later::nudge);
    connect(m_account, &Account::meChanged, this, &Later::nudge);
}

void Later::setNow(std::function<qint64()> now)
{
    m_now = std::move(now);
}

void Later::setSpread(int fromMs, int toMs)
{
    m_spreadFrom = std::max(0, fromMs);
    m_spreadTo = std::max(m_spreadFrom, toMs);
}

void Later::add(const Section& section)
{
    m_sections.append(section);
    nudge();
}

void Later::hearPace(const QJsonObject& pace)
{
    const QString level = pace.value(QStringLiteral("level")).toString();
    const Pace was = m_pace;
    const qint64 wasUntil = m_until;
    m_pace = level == QLatin1String("hold") ? Pace::Hold : level == QLatin1String("slow") ? Pace::Slow : Pace::Normal;
    m_until = m_pace == Pace::Hold ? static_cast<qint64>(pace.value(QStringLiteral("until")).toDouble()) : 0;
    // A hold with no end, or one that names a time far off, still ends with the day at the latest.
    const qint64 now = m_now();
    if (m_pace == Pace::Hold && (m_until <= now || m_until > now + 24LL * 60 * 60 * 1000))
        m_until = now + 24LL * 60 * 60 * 1000;
    m_heardAt = now;
    if (m_pace != was || m_until != wasUntil) {
        emit paceChanged();
        nudge();
    }
}

void Later::gameEnded(const QString& account, bool crashed)
{
    if (account.isEmpty())
        return;
    const qint64 now = m_now();
    QJsonArray games;
    for (const auto& value : m_account->box().note(account, kGamesNote).toArray()) {
        const auto at = static_cast<qint64>(value.toDouble());
        if (at > now - kManyWithin && at <= now)
            games.append(value);
    }
    games.append(static_cast<double>(now));
    while (games.size() > kManyGames)
        games.removeFirst();
    m_account->box().setNote(account, kGamesNote, games);
    if (games.size() < kManyGames) {
        qint64 due = now + (crashed ? 0 : kAfterGame);
        // A crash hurries the game before it along, and a game does not put off the crash before it. The round that is
        // out does not have this one in it any more.
        const auto before = static_cast<qint64>(m_account->box().note(account, kGameNote).toDouble());
        if (before > 0 && !(m_sending && before == m_gameOut))
            due = std::min(due, before);
        m_account->box().setNote(account, kGameNote, static_cast<double>(due));
    }
    nudge();
}

void Later::forgetGames(const QString& account)
{
    m_account->box().setNote(account, kGameNote, QJsonValue());
    m_account->box().setNote(account, kGamesNote, QJsonValue());
}

void Later::reading(bool on)
{
    m_reading = std::max(0, m_reading + (on ? 1 : -1));
    nudge();
}

bool Later::waiting(const QString& account) const
{
    return std::any_of(m_sections.cbegin(), m_sections.cend(), [&](const Section& section) { return !nothing(section.take(account)); });
}

bool Later::held(qint64 now) const
{
    // Heard later than it is now: the PC's clock was set back, and the end it named is no longer when it was.
    return m_pace == Pace::Hold && now >= m_heardAt && now < m_until;
}

qint64 Later::nextAt(const QString& account) const
{
    if (!waiting(account))
        return -1;
    const qint64 now = m_now();
    // Held: nothing goes before the time the service named.
    if (held(now))
        return m_until;
    qint64 at = now;
    // Only with something to send: a section in a hurry that has nothing would hurry all the others along, every time.
    const bool soon = std::any_of(m_sections.cbegin(), m_sections.cend(), [&](const Section& section) {
        return section.soon && section.soon(account) && !nothing(section.take(account));
    });
    // Busy: once a day, a new day's check-in included. Otherwise a new day's check-in goes now and the rest every few hours.
    const bool busy = m_pace == Pace::Slow;
    if ((busy || !soon) && !m_rest) {
        const qint64 last = static_cast<qint64>(m_account->box().note(account, kSentNote).toDouble());
        if (last > 0 && last <= now)
            at = std::max(at, last + (busy ? kEverySlow : kEvery));
    }
    // A game ended: sooner than that, once what it left behind is read. Not while the service is busy.
    if (!busy && m_reading == 0) {
        // (one that seems further off than it can be was noted before the PC's clock was set back)
        if (const auto due = static_cast<qint64>(m_account->box().note(account, kGameNote).toDouble()); due > 0)
            at = std::min(at, std::clamp(due, now, now + kAfterGame));
    }
    // (a failure from after now is from before the clock was set back)
    if (m_failedAt > 0 && m_failedAt <= now)
        at = std::max(at, m_failedAt + kAfterFailure);
    return at;
}

void Later::plan(qint64 at)
{
    const qint64 now = m_now();
    // Due already, and about to go: what else happens in between does not put it off again. A game that just ended does,
    // so there is time to read what it left behind.
    const bool leaving = m_reading == 0 && m_plannedAt >= 0 && m_plannedAt <= now && m_timer.isActive() && m_timer.remainingTime() <= m_spreadTo;
    m_plannedAt = at;
    if (at < 0) {
        m_timer.stop();
        return;
    }
    if (leaving && at <= now)
        return;
    // Every round waits a little longer than planned, a different little on every PC: a service that was updated sees
    // every launcher come back at once, and one that held them names all of them the same moment. Their rounds should
    // not come together.
    const qint64 spread = m_spreadTo > m_spreadFrom ? QRandomGenerator::global()->bounded(m_spreadFrom, m_spreadTo + 1) : m_spreadFrom;
    // A timer counts in int milliseconds: a plan days ahead is made again when the day comes, or at the next nudge.
    const qint64 wait = std::clamp<qint64>(at - now, 0, 24LL * 60 * 60 * 1000) + spread;
    m_timer.start(static_cast<int>(wait));
}

void Later::nudge()
{
    if (m_sending)
        return;
    if (!m_account->signedIn()) {
        plan(-1);
        return;
    }
    plan(nextAt(m_account->id()));
}

void Later::sendNow()
{
    if (m_sending || !m_account->signedIn())
        return;
    const QString account = m_account->id();
    if (held(m_now())) {
        nudge();
        return;
    }
    QJsonObject body;
    for (const Section& section : std::as_const(m_sections)) {
        const QJsonValue value = section.take(account);
        if (!nothing(value))
            body.insert(section.name, value);
    }
    if (body.isEmpty()) {
        plan(-1);
        return;
    }
    // Over what the service takes in one round (4 MB): the first sections go now and the rest right after, as their
    // own round. Nothing is left out; what was not sent stays where it waits.
    bool more = false;
    while (body.size() > 1 && QJsonDocument(body).toJson(QJsonDocument::Compact).size() > kBytesAtOnce) {
        body.remove(body.keys().constLast());
        more = true;
    }
    // What time it is on this PC: with a clock that is wrong, the service puts the times in here right instead of
    // turning away what seems to come from the future.
    body.insert(QStringLiteral("clock"), static_cast<double>(QDateTime::currentMSecsSinceEpoch()));
    m_sending = true;
    m_timer.stop();
    m_gameOut = static_cast<qint64>(m_account->box().note(account, kGameNote).toDouble());
    m_account->call(this, "POST", QStringLiteral("/me/later"), body, [this, account, body, more](const Reply& reply) {
        m_sending = false;
        // Not reached, or the service could not take it now (too much at once included): everything stays, and goes
        // with a later round. A school's or a company's network may answer in its place, with a page of its own and any
        // status it likes, so only the service's own words count: what it says of a section it was sent, or its code for a
        // round it cannot read.
        const bool taken = reply.ok && std::any_of(m_sections.cbegin(), m_sections.cend(),
                                                   [&body, &reply](const Section& one) { return body.contains(one.name) && reply.body.contains(one.name); });
        const bool unreadable = !reply.ok && reply.status == 400 && !reply.error.isEmpty();
        if (!taken && !unreadable) {
            if (reply.status == 503 && reply.error == QLatin1String("later")) {
                QJsonObject held{ { QStringLiteral("level"), QStringLiteral("hold") } };
                const QJsonValue until = reply.body.value(QStringLiteral("until"));
                if (until.isDouble())
                    held.insert(QStringLiteral("until"), until);
                else if (reply.retryAfter > 0)
                    held.insert(QStringLiteral("until"), static_cast<double>(m_now() + reply.retryAfter * 1000LL));
                hearPace(held);
            } else {
                m_failedAt = m_now();
            }
            nudge();
            return;
        }
        m_failedAt = 0;
        // The games up to this round were in it, or are in the rest of it. One that ended while it was out has its own time.
        if (!(more && taken) && static_cast<qint64>(m_account->box().note(account, kGameNote).toDouble()) == m_gameOut)
            m_account->box().setNote(account, kGameNote, QJsonValue());
        // Taken, or refused as a whole for good (a bad request): each section hears which, so the refused do not
        // come back with every round.
        const QJsonObject refused{ { QStringLiteral("error"), reply.error }, { QStringLiteral("message"), reply.message } };
        if (taken)
            m_account->box().setNote(account, kSentNote, static_cast<double>(m_now()));
        for (const Section& section : std::as_const(m_sections)) {
            if (body.contains(section.name))
                section.done(account, body.value(section.name), taken ? reply.body.value(section.name) : QJsonValue(refused));
        }
        emit sent();
        m_rest = more && taken;
        nudge();
    });
}

}  // namespace PortalAccount
