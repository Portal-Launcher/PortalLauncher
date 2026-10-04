// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/runtime/BisectPlanner.h"

#include <algorithm>

namespace Runtime {

namespace {

QStringList sortedList(const QSet<QString>& set)
{
    QStringList list(set.cbegin(), set.cend());
    list.sort();
    return list;
}

QSet<QString> asSet(const QStringList& list)
{
    return QSet<QString>(list.cbegin(), list.cend());
}

/** What a mod needs at one version: the "id@version" entry when there is one, else the "id" entry. */
QStringList needsOf(const QMap<QString, QStringList>& requirements, const QString& id, const QString& version)
{
    const auto exact = requirements.constFind(id + QLatin1Char('@') + version);
    return exact != requirements.constEnd() ? *exact : requirements.value(id);
}

QString describe(const BisectPlanner::Change& change)
{
    switch (change.kind) {
        case BisectPlanner::Change::Kind::Added:
            return QStringLiteral("added");
        case BisectPlanner::Change::Kind::Removed:
            return QStringLiteral("removed");
        case BisectPlanner::Change::Kind::Changed:
            if (!change.fromVersion.isEmpty() || !change.toVersion.isEmpty())
                return QStringLiteral("changed from %1 to %2")
                    .arg(change.fromVersion.isEmpty() ? QStringLiteral("no version") : change.fromVersion,
                         change.toVersion.isEmpty() ? QStringLiteral("no version") : change.toVersion);
            return QStringLiteral("changed");
    }
    return QString();
}

QString named(const BisectPlanner::Change& change)
{
    return QStringLiteral("\"%1\" (%2)").arg(change.id, describe(change));
}

}  // namespace

bool BisectPlanner::isConsistent(const ModSet& set, const QMap<QString, QStringList>& requirements)
{
    for (auto it = set.cbegin(); it != set.cend(); ++it) {
        for (const QString& need : needsOf(requirements, it.key(), it.value())) {
            if (!set.contains(need))
                return false;
        }
    }
    return true;
}

BisectPlanner::BisectPlanner(const Input& input) : m_input(input)
{
    auto missingNeed = [&](const ModSet& set, const QString& name) -> QString {
        for (auto it = set.cbegin(); it != set.cend(); ++it) {
            for (const QString& need : needsOf(m_input.requirements, it.key(), it.value())) {
                if (!set.contains(need))
                    return QStringLiteral("The %1 set is not valid: %2 needs %3, which is not in it.").arg(name, it.key(), need);
            }
        }
        return QString();
    };
    if (const QString problem = missingNeed(m_input.good, QStringLiteral("good")); !problem.isEmpty()) {
        m_error = problem;
        return;
    }
    if (const QString problem = missingNeed(m_input.bad, QStringLiteral("bad")); !problem.isEmpty()) {
        m_error = problem;
        return;
    }

    QSet<QString> ids;
    for (auto it = m_input.good.cbegin(); it != m_input.good.cend(); ++it)
        ids.insert(it.key());
    for (auto it = m_input.bad.cbegin(); it != m_input.bad.cend(); ++it)
        ids.insert(it.key());
    for (const QString& id : sortedList(ids)) {
        const bool inGood = m_input.good.contains(id);
        const bool inBad = m_input.bad.contains(id);
        Change change;
        change.id = id;
        change.fromVersion = m_input.good.value(id);
        change.toVersion = m_input.bad.value(id);
        if (inGood && inBad) {
            if (change.fromVersion == change.toVersion)
                continue;
            change.kind = Change::Kind::Changed;
        } else {
            change.kind = inBad ? Change::Kind::Added : Change::Kind::Removed;
        }
        m_changes.append(change);
        m_byId.insert(id, change);
    }

    // which changes have to travel together
    for (const Change& change : m_changes) {
        QSet<QString>& needs = m_needs[change.id];
        if (change.kind == Change::Kind::Removed) {
            // taking this mod out means taking out every changed-away mod that requires it
            for (const Change& other : m_changes) {
                if (other.kind == Change::Kind::Removed && needsOf(m_input.requirements, other.id, other.fromVersion).contains(change.id))
                    needs.insert(other.id);
            }
        } else {
            // putting this mod in needs the mods it requires that were not there before
            for (const QString& need : needsOf(m_input.requirements, change.id, change.toVersion)) {
                const auto found = m_byId.constFind(need);
                if (found != m_byId.constEnd() && found->kind == Change::Kind::Added)
                    needs.insert(need);
            }
        }
    }

    if (m_changes.isEmpty()) {
        m_state = State::Done;
        return;
    }
    for (const Change& change : m_changes)
        m_current.append(change.id);
    m_current.sort();

    if (m_current.size() == 1) {
        finishWith(m_current);
        return;
    }
    m_state = State::NeedsTest;
    advance();
}

ModSet BisectPlanner::setFor(const QSet<QString>& applied) const
{
    ModSet set = m_input.good;
    for (const QString& id : applied) {
        const Change& change = m_byId[id];
        if (change.kind == Change::Kind::Removed)
            set.remove(id);
        else
            set.insert(id, change.toVersion);
    }
    return set;
}

QSet<QString> BisectPlanner::closeUp(const QSet<QString>& units) const
{
    QSet<QString> out = units;
    QStringList work = sortedList(units);
    while (!work.isEmpty()) {
        const QString id = work.takeLast();
        for (const QString& need : m_needs.value(id)) {
            if (!out.contains(need)) {
                out.insert(need);
                work.append(need);
            }
        }
    }
    return out;
}

QSet<QString> BisectPlanner::withoutDependents(const QSet<QString>& whole, const QSet<QString>& removed) const
{
    QSet<QString> gone = removed;
    bool grew = true;
    while (grew) {
        grew = false;
        for (const QString& id : whole) {
            if (gone.contains(id))
                continue;
            for (const QString& need : m_needs.value(id)) {
                if (gone.contains(need)) {
                    gone.insert(id);
                    grew = true;
                    break;
                }
            }
        }
    }
    QSet<QString> out = whole;
    out.subtract(gone);
    return out;
}

QString BisectPlanner::keyOf(const QSet<QString>& units)
{
    return sortedList(units).join(QLatin1Char('\n'));
}

QStringList BisectPlanner::chunk(int index, int parts) const
{
    const qsizetype n = m_current.size();
    const qsizetype start = n * index / parts;
    const qsizetype end = n * (index + 1) / parts;
    return m_current.mid(start, end - start);
}

void BisectPlanner::finishWith(const QStringList& units)
{
    m_final = units;
    m_final.sort();
    m_state = State::Done;
}

void BisectPlanner::report(bool bad)
{
    if (m_state != State::NeedsTest)
        return;
    m_known.insert(keyOf(m_pendingUnits), bad);
    m_history.append(m_pendingSet);
    ++m_testsRun;

    if (bad) {
        // whichever phase produced this set, what still fails is the new, smaller problem
        m_current = sortedList(m_pendingUnits);
        if (m_phase == Phase::Subsets) {
            m_parts = 2;
        } else {
            m_parts = std::max(m_parts - 1, 2);
            m_phase = Phase::Subsets;
        }
        m_index = 0;
    }
    advance();
}

void BisectPlanner::advance()
{
    while (true) {
        if (m_current.size() < 2) {
            finishWith(m_current);
            return;
        }
        QSet<QString> candidate;
        if (m_phase == Phase::Subsets) {
            if (m_index >= m_parts) {
                m_phase = Phase::Complements;
                m_index = 0;
                continue;
            }
            candidate = closeUp(asSet(chunk(m_index++, m_parts)));
        } else {
            if (m_index >= m_parts) {
                // nothing failed on its own or without a part: look closer, or stop when it cannot get finer
                if (m_parts >= m_current.size()) {
                    finishWith(m_current);
                    return;
                }
                m_parts = static_cast<int>(std::min<qsizetype>(m_current.size(), static_cast<qsizetype>(m_parts) * 2));
                m_phase = Phase::Subsets;
                m_index = 0;
                continue;
            }
            candidate = withoutDependents(asSet(m_current), asSet(chunk(m_index++, m_parts)));
        }

        // a set that is empty or is the failing set itself tells nothing new
        if (candidate.isEmpty() || candidate == asSet(m_current))
            continue;

        const QString key = keyOf(candidate);
        const auto known = m_known.constFind(key);
        if (known != m_known.constEnd()) {
            if (*known) {
                m_current = sortedList(candidate);
                if (m_phase == Phase::Subsets) {
                    m_parts = 2;
                } else {
                    m_parts = std::max(m_parts - 1, 2);
                    m_phase = Phase::Subsets;
                }
                m_index = 0;
            }
            continue;
        }

        m_pendingUnits = candidate;
        m_pending = sortedList(candidate);
        m_pendingSet = setFor(candidate);
        return;
    }
}

BisectPlanner::Result BisectPlanner::result() const
{
    Result result;
    result.testsRun = m_testsRun;
    if (m_state == State::Invalid) {
        result.summary = m_error;
        return result;
    }
    if (m_state == State::NeedsTest) {
        result.summary = QStringLiteral("The search is not finished yet.");
        return result;
    }
    if (m_changes.isEmpty()) {
        result.summary = QStringLiteral("The two mod sets are the same, so there is nothing to find.");
        return result;
    }

    const QSet<QString> finalSet = asSet(m_final);
    QSet<QString> along;
    for (const QString& id : m_final) {
        for (const QString& need : m_needs.value(id)) {
            if (finalSet.contains(need))
                along.insert(need);
        }
    }
    QStringList roots;
    for (const QString& id : m_final) {
        if (!along.contains(id))
            roots.append(id);
    }
    // a ring of mods that require each other has no root; then all of them are named
    if (roots.isEmpty())
        roots = m_final;
    for (const QString& id : m_final) {
        if (roots.contains(id))
            result.culprits.append(m_byId.value(id));
        else
            result.alsoNeeded.append(m_byId.value(id));
    }

    switch (result.culprits.size()) {
        case 1:
            result.kind = Result::Kind::Single;
            result.summary = QStringLiteral("The change that makes the difference is %1.").arg(named(result.culprits.first()));
            break;
        case 2:
            result.kind = Result::Kind::Pair;
            result.summary = QStringLiteral("Two changes only cause it together: %1 and %2.")
                                 .arg(named(result.culprits.at(0)), named(result.culprits.at(1)));
            break;
        default: {
            result.kind = Result::Kind::Group;
            QStringList names;
            for (const Change& change : result.culprits)
                names.append(named(change));
            result.summary = QStringLiteral("A group of %1 changes causes it together: %2.")
                                 .arg(result.culprits.size())
                                 .arg(names.join(QStringLiteral(", ")));
            break;
        }
    }
    if (!result.alsoNeeded.isEmpty()) {
        QStringList ids;
        for (const Change& change : result.alsoNeeded)
            ids.append(change.id);
        result.summary += QStringLiteral(" They bring along: %1.").arg(ids.join(QStringLiteral(", ")));
    }
    result.summary +=
        QStringLiteral(" Found with %1 test launch%2.").arg(m_testsRun).arg(m_testsRun == 1 ? QString() : QStringLiteral("es"));
    return result;
}

}  // namespace Runtime
