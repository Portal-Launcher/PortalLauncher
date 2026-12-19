// SPDX-License-Identifier: GPL-3.0-only
#include "DiscoverStages.h"

#include <algorithm>

namespace Discovery {

namespace {

constexpr qint64 kMinute = 60 * 1000;

int problemRank(const QString& problem)
{
    if (problem == QLatin1String("rateLimited"))
        return 4;
    if (problem == QLatin1String("offline"))
        return 3;
    if (problem == QLatin1String("server"))
        return 2;
    return problem.isEmpty() ? 0 : 1;
}

// The page has words for three kinds of failure; anything else reads as no connection.
QString shownProblem(const QString& problem)
{
    if (problem == QLatin1String("rateLimited") || problem == QLatin1String("server"))
        return problem;
    if (problem == QLatin1String("notFound"))
        return QStringLiteral("missing");
    return problem.isEmpty() ? QString() : QStringLiteral("offline");
}

}  // namespace

QString ProjectStages::name(Part part)
{
    switch (part) {
        case Detail:
            return QStringLiteral("detail");
        case Description:
            return QStringLiteral("description");
        case Versions:
            return QStringLiteral("versions");
        case Members:
            return QStringLiteral("members");
        case Names:
            return QStringLiteral("names");
        case PartCount:
            break;
    }
    return {};
}

void ProjectStages::begin(Part part)
{
    m_parts[part].loading = true;
}

void ProjectStages::arrived(Part part, bool saved)
{
    One& one = m_parts[part];
    // A kept copy never replaces a fresh answer, and does not end the request that will.
    if (saved) {
        if (!one.has) {
            one.has = true;
            one.saved = true;
        }
        return;
    }
    one.has = true;
    one.saved = false;
    one.loading = false;
    one.tried = true;
    one.problem.clear();
}

void ProjectStages::failed(Part part, const QString& problem)
{
    One& one = m_parts[part];
    one.loading = false;
    one.tried = true;
    one.problem = problem.isEmpty() ? QStringLiteral("failed") : problem;
}

void ProjectStages::cancelled(Part part)
{
    m_parts[part].loading = false;
}

void ProjectStages::clear(Part part)
{
    const bool loading = m_parts[part].loading;
    m_parts[part] = One();
    m_parts[part].loading = loading;
}

QString ProjectStages::state(Part part) const
{
    const One& one = m_parts[part];
    if (one.has)
        return QStringLiteral("ready");
    if (one.loading)
        return QStringLiteral("loading");
    if (one.tried)
        return QStringLiteral("error");
    return QStringLiteral("idle");
}

bool ProjectStages::busy() const
{
    for (const One& one : m_parts) {
        if (one.loading)
            return true;
    }
    return false;
}

QVariantMap ProjectStages::toMap() const
{
    QVariantMap out;
    bool saved = false;
    for (int i = 0; i < PartCount; i++) {
        const Part part = static_cast<Part>(i);
        out.insert(name(part), state(part));
        out.insert(name(part) + QStringLiteral("Error"), shownProblem(problem(part)));
        saved = saved || this->saved(part);
    }
    out.insert(QStringLiteral("saved"), saved);
    out.insert(QStringLiteral("busy"), busy());
    return out;
}

QString ProjectStages::pageState() const
{
    const One& detail = m_parts[Detail];
    const One& versions = m_parts[Versions];
    // Gone from the site: waiting for the versions would only say the same.
    if (!detail.has && detail.problem == QLatin1String("notFound"))
        return QStringLiteral("error");
    if (detail.has && versions.has)
        return QStringLiteral("ready");
    if (!settled(Detail) || !settled(Versions))
        return detail.loading || versions.loading || detail.has || versions.has ? QStringLiteral("loading") : QStringLiteral("idle");
    return detail.has || versions.has ? QStringLiteral("ready") : QStringLiteral("error");
}

QString ProjectStages::pageError() const
{
    if (pageState() != QLatin1String("error"))
        return {};
    const QString detail = problem(Detail);
    const QString versions = problem(Versions);
    if (detail == QLatin1String("notFound"))
        return QStringLiteral("missing");
    const QString worst = problemRank(versions) > problemRank(detail) ? versions : detail;
    const QString shown = shownProblem(worst);
    return shown.isEmpty() || shown == QLatin1String("missing") ? QStringLiteral("offline") : shown;
}

bool PrefetchBudget::take(const QString& source, qint64 nowMs, int perMinute)
{
    if (nowMs < m_hold.value(source))
        return false;
    QList<qint64>& times = m_taken[source];
    while (!times.isEmpty() && nowMs - times.constFirst() >= kMinute)
        times.removeFirst();
    if (times.size() >= perMinute)
        return false;
    times.append(nowMs);
    return true;
}

void PrefetchBudget::holdOff(const QString& source, qint64 untilMs)
{
    m_hold.insert(source, std::max(untilMs, m_hold.value(source)));
}

int PrefetchBudget::taken(const QString& source, qint64 nowMs) const
{
    int count = 0;
    for (const qint64 time : m_taken.value(source)) {
        if (nowMs - time < kMinute)
            count++;
    }
    return count;
}

}  // namespace Discovery
