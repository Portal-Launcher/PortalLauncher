// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime
 *
 *  BisectPlanner: given a mod set that is good and one that is bad (slower,
 *  crashing, whatever the caller measures), finds the mod, or the small group
 *  of mods, that makes the difference, with as few test launches as it can.
 *
 *  It does not run anything. It hands out the next mod set to test and
 *  consumes one pass or fail at a time:
 *
 *      BisectPlanner planner(input);
 *      while (planner.state() == BisectPlanner::State::NeedsTest) {
 *          bool bad = launchAndMeasure(planner.nextTest());
 *          planner.report(bad);
 *      }
 *      planner.result();
 *
 *  What differs between the sets is a list of changes: a mod added in the bad
 *  set, a mod gone from it, or a mod at another version. A test set is the good
 *  set with some of those changes applied. Mods need each other, so a test set
 *  is never one where a mod is missing something it requires: applying a mod
 *  brings the changed mods it requires along, and leaving one out also leaves
 *  out the changed mods that need it.
 *
 *  The search is delta debugging (ddmin): split the changes, test the parts,
 *  test what is left without each part, keep whatever still fails, split finer
 *  when nothing does. It ends on a set where removing any one change makes the
 *  failure go away. That is one mod, a pair that only fails together, or, rarely,
 *  a larger group. Mods in that set that are only there because another one
 *  requires them are listed separately, so a culprit is named, not its libraries.
 *
 *  Results of sets already tested are remembered, so the same set is never
 *  launched twice.
 */
#pragma once

#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>

namespace Runtime {

/** mod id -> version (the version may be empty when it does not matter) */
using ModSet = QMap<QString, QString>;

class BisectPlanner {
   public:
    struct Input {
        ModSet good;
        ModSet bad;
        /**
         * mod id -> the mod ids it requires. Only needs to cover mods that appear in good or bad.
         * A key of the form "id@version" holds the requirements of that version alone, for a
         * mod whose update brought a new library; it wins over the plain "id" entry.
         */
        QMap<QString, QStringList> requirements;
    };

    enum class State {
        NeedsTest,  // nextTest() holds a set to try
        Done,       // result() names the culprit
        Invalid,    // the input cannot be bisected, see error()
    };

    struct Change {
        enum class Kind { Added, Removed, Changed };
        QString id;
        Kind kind = Kind::Added;
        QString fromVersion;
        QString toVersion;
    };

    struct Result {
        enum class Kind {
            None,    // the sets do not differ, or no search was needed
            Single,  // one change does it
            Pair,    // two changes that only fail together
            Group,   // three or more
        };
        Kind kind = Kind::None;
        /** The changes that cause the failure, not counting libraries that are only along for the ride. */
        QList<Change> culprits;
        /** Changes in the failing set that exist only because a culprit requires them. */
        QList<Change> alsoNeeded;
        int testsRun = 0;
        /** One sentence for a person. */
        QString summary;
    };

    explicit BisectPlanner(const Input& input);

    State state() const { return m_state; }
    QString error() const { return m_error; }

    /** The mod set to launch next. Only meaningful in State::NeedsTest. */
    ModSet nextTest() const { return m_pendingSet; }
    /** Which changes the next test applies. */
    QStringList nextTestChanges() const { return m_pending; }
    /** Consumes the outcome of nextTest(): true when it was bad (failed, slower ...). */
    void report(bool bad);

    int testsRun() const { return m_testsRun; }
    /** Every set handed out so far, in order. */
    QList<ModSet> testedSets() const { return m_history; }
    Result result() const;

    /** The changes between good and bad, in a stable order. */
    QList<Change> changes() const { return m_changes; }

    /** Runs the whole search with a predicate instead of a person. Convenience for tests and for automated runs. */
    template <class IsBad>
    static Result run(const Input& input, IsBad isBad)
    {
        BisectPlanner planner(input);
        while (planner.state() == State::NeedsTest)
            planner.report(isBad(planner.nextTest()));
        return planner.result();
    }

    /** True when every mod in the set has the mods it requires. */
    static bool isConsistent(const ModSet& set, const QMap<QString, QStringList>& requirements);

   private:
    ModSet setFor(const QSet<QString>& applied) const;
    QSet<QString> closeUp(const QSet<QString>& units) const;
    QSet<QString> withoutDependents(const QSet<QString>& whole, const QSet<QString>& removed) const;
    void advance();
    bool nextCandidate(QSet<QString>* out);
    static QString keyOf(const QSet<QString>& units);
    void finishWith(const QStringList& units);
    QStringList chunk(int index, int parts) const;

    Input m_input;
    State m_state = State::Invalid;
    QString m_error;

    QList<Change> m_changes;
    QMap<QString, Change> m_byId;
    // unit u needs units needs_[u] to be applied along with it
    QMap<QString, QSet<QString>> m_needs;

    // ddmin state
    QStringList m_current;  // the failing set of changes found so far, sorted
    int m_parts = 2;
    enum class Phase { Subsets, Complements } m_phase = Phase::Subsets;
    int m_index = 0;

    QStringList m_pending;
    ModSet m_pendingSet;
    QSet<QString> m_pendingUnits;
    QMap<QString, bool> m_known;  // key of units -> was bad
    QList<ModSet> m_history;
    int m_testsRun = 0;
    QStringList m_final;
};

}  // namespace Runtime
