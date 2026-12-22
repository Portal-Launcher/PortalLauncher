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
    if (m_pace != was || m_until != wasUntil) {
        emit paceChanged();
        nudge();
    }
}

bool Later::waiting(const QString& account) const
{
    return std::any_of(m_sections.cbegin(), m_sections.cend(), [&](const Section& section) { return !nothing(section.take(account)); });
}

qint64 Later::nextAt(const QString& account) const
{
    if (!waiting(account))
        return -1;
    const qint64 now = m_now();
    // Held: nothing goes before the time the service named.
    if (m_pace == Pace::Hold && now < m_until)
        return m_until;
    qint64 at = now;
    const bool soon = std::any_of(m_sections.cbegin(), m_sections.cend(), [&](const Section& section) { return section.soon && section.soon(account); });
    // Busy: once a day, a new day's check-in included. Otherwise a new day's check-in goes now and the rest every few hours.
    const bool busy = m_pace == Pace::Slow;
    if ((busy || !soon) && !m_rest) {
        const qint64 last = static_cast<qint64>(m_account->box().note(account, kSentNote).toDouble());
        if (last > 0 && last <= now)
            at = std::max(at, last + (busy ? kEverySlow : kEvery));
    }
    if (m_failedAt > 0)
        at = std::max(at, m_failedAt + kAfterFailure);
    return at;
}

void Later::plan(qint64 at)
{
    m_plannedAt = at;
    if (at < 0) {
        m_timer.stop();
        return;
    }
    const qint64 now = m_now();
    // A round that is due now waits a little all the same, a different little on every PC: a service that was
    // updated sees every launcher come back at once, and their rounds should not.
    const qint64 spread = m_spreadTo > m_spreadFrom ? QRandomGenerator::global()->bounded(m_spreadFrom, m_spreadTo + 1) : m_spreadFrom;
    const qint64 wait = std::max<qint64>(at - now, spread);
    // A timer counts in int milliseconds: a plan days ahead is made again when the day comes, or at the next nudge.
    m_timer.start(static_cast<int>(std::min<qint64>(wait, 24LL * 60 * 60 * 1000)));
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
    if (m_pace == Pace::Hold && m_now() < m_until) {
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
    m_account->call(this, "POST", QStringLiteral("/me/later"), body, [this, account, body, more](const Reply& reply) {
        m_sending = false;
        // Not reached, or the service could not take it now (too much at once included): everything stays, and goes
        // with a later round.
        if (!reply.ok && (reply.status == 0 || reply.status == 401 || reply.status == 404 || reply.status == 413 || reply.status == 429
                          || reply.status >= 500)) {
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
        // Taken, or refused as a whole for good (a bad request): each section hears which, so the refused do not
        // come back with every round.
        const QJsonObject refused{ { QStringLiteral("error"), reply.error.isEmpty() ? QStringLiteral("refused") : reply.error },
                                   { QStringLiteral("message"), reply.message } };
        if (reply.ok)
            m_account->box().setNote(account, kSentNote, static_cast<double>(m_now()));
        for (const Section& section : std::as_const(m_sections)) {
            if (body.contains(section.name))
                section.done(account, body.value(section.name), reply.ok ? reply.body.value(section.name) : QJsonValue(refused));
        }
        emit sent();
        m_rest = more && reply.ok;
        nudge();
    });
}

}  // namespace PortalAccount
