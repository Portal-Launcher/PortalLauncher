// SPDX-License-Identifier: GPL-3.0-only
#include "CrashHunt.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <functional>
#include <numeric>

#include "SafeNames.h"

namespace CrashHunt {

namespace {

// Three is already a lot to hold in a head; past that the crash is something else.
const int kMostCulprits = 3;
// Enough answers to take back for anyone who pressed the wrong one more than once.
const int kKeptAnswers = 24;

QStringList closure(const State& state, const QSet<int>& units)
{
    QHash<QString, const Mod*> byFile;
    for (const Mod& mod : state.mods)
        byFile.insert(mod.file, &mod);
    QSet<QString> on;
    QStringList todo;
    for (int unit : units) {
        for (const QString& file : state.units.value(unit))
            todo.append(file);
    }
    while (!todo.isEmpty()) {
        const QString file = todo.takeLast();
        if (on.contains(file))
            continue;
        on.insert(file);
        if (const Mod* mod = byFile.value(file))
            todo.append(mod->needs);
    }
    QStringList out(on.begin(), on.end());
    out.sort(Qt::CaseInsensitive);
    return out;
}

QSet<int> frontOf(const State& state, int count)
{
    QSet<int> out(state.fixed.begin(), state.fixed.end());
    for (int i = 0; i < count && i < state.order.size(); i++)
        out.insert(state.order.at(i));
    return out;
}

// The units on in the test now.
QSet<int> testedUnits(const State& state)
{
    switch (state.phase) {
        case Phase::Search:
            return frontOf(state, (state.lo + state.hi) / 2);
        case Phase::AllOn:
            return frontOf(state, state.hi);
        case Phase::Confirm: {
            QSet<int> out(state.fixed.begin(), state.fixed.end());
            out.insert(state.order.at(state.hi - 1));
            return out;
        }
        default:
            return {};
    }
}

// Moves on from a search that has narrowed to one unit.
void settle(State& state)
{
    if (state.phase != Phase::Search)
        return;
    if (state.hi <= 0) {
        // Nothing left to search and the crash still needs more than what was found: it is not steady.
        state.phase = Phase::Mixed;
        return;
    }
    if (state.hi - state.lo > 1)
        return;
    state.phase = state.hiSeen ? Phase::Confirm : Phase::AllOn;
}

QByteArray snapshot(const State& state)
{
    return QJsonDocument(toJson(state, false)).toJson(QJsonDocument::Compact);
}

}  // namespace

QList<QStringList> unitsOf(const QList<Mod>& mods)
{
    // Tarjan's strongly connected parts over "needs". A part is finished only once everything it
    // reaches is, so they come out with what is needed first.
    QHash<QString, int> at;
    for (int i = 0; i < mods.size(); i++)
        at.insert(mods.at(i).file, i);
    // Visited in name order, so the same mods always give the same tests.
    QList<int> visit(mods.size());
    std::iota(visit.begin(), visit.end(), 0);
    std::sort(visit.begin(), visit.end(), [&mods](int a, int b) { return QString::compare(mods.at(a).file, mods.at(b).file, Qt::CaseInsensitive) < 0; });

    QList<int> index(mods.size(), -1);
    QList<int> low(mods.size(), 0);
    QList<bool> onStack(mods.size(), false);
    QList<int> stack;
    QList<QStringList> out;
    int counter = 0;
    std::function<void(int)> reach = [&](int v) {
        index[v] = low[v] = counter++;
        stack.append(v);
        onStack[v] = true;
        QStringList needs = mods.at(v).needs;
        needs.sort(Qt::CaseInsensitive);
        for (const QString& file : std::as_const(needs)) {
            const int w = at.value(file, -1);
            if (w < 0)
                continue;
            if (index[w] < 0) {
                reach(w);
                low[v] = std::min(low[v], low[w]);
            } else if (onStack[w]) {
                low[v] = std::min(low[v], index[w]);
            }
        }
        if (low[v] != index[v])
            return;
        QStringList unit;
        int w = -1;
        do {
            w = stack.takeLast();
            onStack[w] = false;
            unit.append(mods.at(w).file);
        } while (w != v);
        unit.sort(Qt::CaseInsensitive);
        out.append(unit);
    };
    for (int v : std::as_const(visit)) {
        if (index[v] < 0)
            reach(v);
    }
    return out;
}

State begin(const QList<Mod>& mods)
{
    State state;
    state.mods = mods;
    state.units = unitsOf(mods);
    for (int i = 0; i < state.units.size(); i++)
        state.order.append(i);
    state.lo = 0;
    state.hi = static_cast<int>(state.order.size());
    // The crash that started all this was with everything on; that is taken as the first answer,
    // and checked once only if the search never sees the crash again.
    state.hiSeen = false;
    state.phase = Phase::Search;
    settle(state);
    return state;
}

QStringList onNow(const State& state)
{
    return closure(state, testedUnits(state));
}

QStringList offNow(const State& state)
{
    if (over(state))
        return {};
    const QStringList on = onNow(state);
    const QSet<QString> lit(on.begin(), on.end());
    QStringList out;
    for (const Mod& mod : state.mods) {
        if (!lit.contains(mod.file))
            out.append(mod.file);
    }
    out.sort(Qt::CaseInsensitive);
    return out;
}

QStringList culprits(const State& state)
{
    if (state.phase != Phase::Found)
        return {};
    QStringList out;
    for (int unit : state.fixed)
        out.append(state.units.value(unit));
    return out;
}

bool over(const State& state)
{
    return state.phase == Phase::Found || state.phase == Phase::WentAway || state.phase == Phase::Mixed;
}

int testsLeft(const State& state)
{
    switch (state.phase) {
        case Phase::Search: {
            const int span = std::max(1, state.hi - state.lo);
            return static_cast<int>(std::ceil(std::log2(static_cast<double>(span)))) + 1;
        }
        case Phase::AllOn:
            return 2;
        case Phase::Confirm:
            return 1;
        default:
            return 0;
    }
}

void answer(State& state, bool crashed)
{
    if (over(state))
        return;
    state.before.append(snapshot(state));
    while (state.before.size() > kKeptAnswers)
        state.before.removeFirst();
    state.tests++;

    switch (state.phase) {
        case Phase::Search: {
            const int middle = (state.lo + state.hi) / 2;
            if (crashed) {
                state.hi = middle;
                state.hiSeen = true;
            } else {
                state.lo = middle;
            }
            settle(state);
            return;
        }
        case Phase::AllOn: {
            if (!crashed) {
                // With everything that was on, on again, it did not crash: it went away by itself, or comes and goes.
                state.phase = state.fixed.isEmpty() ? Phase::WentAway : Phase::Mixed;
                return;
            }
            state.hiSeen = true;
            // When the one unit alone is what was just tried, that answer is already the confirmation.
            State alone = state;
            alone.phase = Phase::Confirm;
            if (onNow(alone) == closure(state, frontOf(state, state.hi))) {
                state.fixed.append(state.order.at(state.hi - 1));
                state.phase = Phase::Found;
                return;
            }
            state.phase = Phase::Confirm;
            return;
        }
        case Phase::Confirm: {
            const int candidate = state.order.at(state.hi - 1);
            state.fixed.append(candidate);
            if (crashed) {
                state.phase = Phase::Found;
                return;
            }
            if (state.fixed.size() >= kMostCulprits || state.hi - 1 <= 0) {
                state.phase = Phase::Mixed;
                return;
            }
            // Something before it is needed too. The front up to it crashed with it on, so that is the new upper end.
            state.order = state.order.mid(0, state.hi - 1);
            state.lo = 0;
            state.hi = static_cast<int>(state.order.size());
            state.hiSeen = true;
            state.phase = Phase::Search;
            settle(state);
            return;
        }
        default:
            return;
    }
}

bool takeBack(State& state)
{
    if (state.before.isEmpty())
        return false;
    QList<QByteArray> history = state.before;
    const QByteArray last = history.takeLast();
    State back = fromJson(QJsonDocument::fromJson(last).object());
    back.before = history;
    state = back;
    return true;
}

void learn(State& state, const QString& file, const QString& needs)
{
    bool changed = false;
    for (Mod& mod : state.mods) {
        if (mod.file == file && !mod.needs.contains(needs)) {
            mod.needs.append(needs);
            changed = true;
        }
    }
    if (!changed)
        return;
    // What was found stays found, by its files.
    QSet<QString> found;
    for (int unit : std::as_const(state.fixed))
        for (const QString& f : state.units.value(unit))
            found.insert(f);
    state.units = unitsOf(state.mods);
    state.fixed.clear();
    state.order.clear();
    for (int i = 0; i < state.units.size(); i++) {
        const QStringList& unit = state.units.at(i);
        const bool kept = std::any_of(unit.begin(), unit.end(), [&found](const QString& f) { return found.contains(f); });
        if (kept)
            state.fixed.append(i);
        else
            state.order.append(i);
    }
    state.lo = 0;
    state.hi = static_cast<int>(state.order.size());
    state.hiSeen = false;
    state.phase = Phase::Search;
    settle(state);
}

QString phaseName(Phase phase)
{
    switch (phase) {
        case Phase::Search:
            return QStringLiteral("search");
        case Phase::AllOn:
            return QStringLiteral("allOn");
        case Phase::Confirm:
            return QStringLiteral("confirm");
        case Phase::Found:
            return QStringLiteral("found");
        case Phase::WentAway:
            return QStringLiteral("wentAway");
        case Phase::Mixed:
            return QStringLiteral("mixed");
    }
    return {};
}

namespace {

Phase phaseFrom(const QString& name)
{
    for (Phase p : { Phase::Search, Phase::AllOn, Phase::Confirm, Phase::Found, Phase::WentAway, Phase::Mixed }) {
        if (phaseName(p) == name)
            return p;
    }
    return Phase::Mixed;
}

QJsonArray intsOf(const QList<int>& list)
{
    QJsonArray out;
    for (int v : list)
        out.append(v);
    return out;
}

QList<int> intsFrom(const QJsonValue& value)
{
    QList<int> out;
    for (const QJsonValue& v : value.toArray())
        out.append(v.toInt());
    return out;
}

}  // namespace

QJsonObject toJson(const State& state, bool withHistory)
{
    QJsonArray mods;
    for (const Mod& mod : state.mods)
        mods.append(QJsonObject{ { "file", mod.file }, { "name", mod.name }, { "version", mod.version }, { "needs", QJsonArray::fromStringList(mod.needs) } });
    QJsonArray units;
    for (const QStringList& unit : state.units)
        units.append(QJsonArray::fromStringList(unit));
    QJsonObject out{ { "mods", mods },
                     { "units", units },
                     { "fixed", intsOf(state.fixed) },
                     { "order", intsOf(state.order) },
                     { "lo", state.lo },
                     { "hi", state.hi },
                     { "hiSeen", state.hiSeen },
                     { "phase", phaseName(state.phase) },
                     { "tests", state.tests } };
    if (withHistory) {
        QJsonArray before;
        for (const QByteArray& step : state.before)
            before.append(QString::fromUtf8(step));
        out.insert(QStringLiteral("before"), before);
    }
    return out;
}

State fromJson(const QJsonObject& json)
{
    State state;
    for (const QJsonValue& v : json.value(QStringLiteral("mods")).toArray()) {
        const QJsonObject o = v.toObject();
        Mod mod;
        mod.file = o.value(QStringLiteral("file")).toString();
        mod.name = o.value(QStringLiteral("name")).toString();
        mod.version = o.value(QStringLiteral("version")).toString();
        for (const QJsonValue& need : o.value(QStringLiteral("needs")).toArray())
            mod.needs.append(need.toString());
        // The names are used to switch files in the mods folder on and off, so each is a file in there and nothing else.
        if (SafeNames::isPlain(mod.file))
            state.mods.append(mod);
    }
    for (const QJsonValue& v : json.value(QStringLiteral("units")).toArray()) {
        QStringList unit;
        for (const QJsonValue& f : v.toArray()) {
            if (SafeNames::isPlain(f.toString()))
                unit.append(f.toString());
        }
        state.units.append(unit);
    }
    state.fixed = intsFrom(json.value(QStringLiteral("fixed")));
    state.order = intsFrom(json.value(QStringLiteral("order")));
    state.lo = json.value(QStringLiteral("lo")).toInt();
    state.hi = json.value(QStringLiteral("hi")).toInt();
    state.hiSeen = json.value(QStringLiteral("hiSeen")).toBool();
    state.phase = phaseFrom(json.value(QStringLiteral("phase")).toString());
    state.tests = json.value(QStringLiteral("tests")).toInt();
    for (const QJsonValue& v : json.value(QStringLiteral("before")).toArray())
        state.before.append(v.toString().toUtf8());

    // A file that was edited by hand, or cut short, must not send the search out of bounds.
    const int units = static_cast<int>(state.units.size());
    const auto valid = [units](int u) { return u >= 0 && u < units; };
    const bool sane = std::all_of(state.fixed.begin(), state.fixed.end(), valid) && std::all_of(state.order.begin(), state.order.end(), valid) &&
                      state.lo >= 0 && state.hi <= state.order.size() && state.lo <= state.hi &&
                      (state.phase != Phase::Confirm || state.hi >= 1);
    if (!sane || state.units.isEmpty())
        state.phase = Phase::Mixed;
    return state;
}

}  // namespace CrashHunt
