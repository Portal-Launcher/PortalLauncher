// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime
 *
 *  ProcessTuning (Windows): three small, reversible changes to the game process
 *  right after it starts.
 *
 *    - above normal priority. Never high and never realtime: a game that
 *      outranks the audio and input threads of the system makes things worse.
 *      A process that is already at or above this level is left alone.
 *    - an opt out of power throttling (EcoQoS), so Windows does not decide a
 *      busy game belongs on the slow, efficient cores.
 *    - on a hybrid CPU, a soft preference for the performance cores through
 *      CPU sets. Never hard affinity. On a CPU whose cores are all alike
 *      there is nothing to prefer and the step reports NotApplicable.
 *
 *  Every call says what it did, step by step, and apply() fills a TuningUndo
 *  that revert() uses to put back exactly what was there. The undo also
 *  remembers when the process started, so it cannot hit a different process
 *  that got the same id later.
 *
 *  Refused outright: process ids 0 to 4 and the calling process itself.
 */
#pragma once

#include <QList>
#include <QString>

#include "minecraft/runtime/RuntimeTypes.h"

namespace Runtime {

struct TuningOptions {
    bool priority = true;
    bool powerThrottling = true;
    bool coreSets = true;
};

enum class TuningOutcome {
    Applied,
    AlreadySet,
    NotApplicable,
    Failed,
};

struct TuningStep {
    /** "priority", "power throttling" or "core preference" */
    QString what;
    TuningOutcome outcome = TuningOutcome::NotApplicable;
    /** A sentence for a person. */
    QString detail;
};

struct TuningReport {
    qint64 pid = 0;
    QList<TuningStep> steps;

    /** No step failed. NotApplicable and AlreadySet are fine. */
    bool ok() const;
    const TuningStep* find(const QString& what) const;
    /** One line per step. */
    QString summary() const;
};

/** One logical processor as the scheduler lists it for CPU sets. */
struct CpuSet {
    quint32 id = 0;
    /** Higher is faster. Hybrid CPUs have more than one value. */
    int efficiencyClass = 0;
    int coreIndex = 0;
    int logicalIndex = 0;
};

class CpuTopology {
   public:
    virtual ~CpuTopology() = default;
    virtual QList<CpuSet> cpuSets() = 0;
};

class StaticCpuTopology : public CpuTopology {
   public:
    explicit StaticCpuTopology(const QList<CpuSet>& list) : m_list(list) {}
    QList<CpuSet> cpuSets() override { return m_list; }

   private:
    QList<CpuSet> m_list;
};

/** GetSystemCpuSetInformation. Empty on other systems. */
class SystemCpuTopology : public CpuTopology {
   public:
    QList<CpuSet> cpuSets() override;
};

enum class PriorityLevel {
    Idle,
    BelowNormal,
    Normal,
    AboveNormal,
    High,
    Realtime,
    Unknown,
};

struct ProcessState {
    bool valid = false;
    QString error;
    PriorityLevel priority = PriorityLevel::Unknown;
    /** The process asked Windows not to throttle it. */
    bool throttlingOptedOut = false;
    /** The process controls throttling itself (either way) instead of leaving it to the system. */
    bool throttlingControlled = false;
    /**
     * Windows told us the two above. Only build 22000 and later (Windows 11, Server 2025) answer;
     * Windows 10 and Server 2019 and 2022 take the setting but refuse to report it.
     */
    bool throttlingReadable = false;
    /** Empty means no preference, the whole machine. */
    QList<quint32> cpuSets;
};

/** What apply() changed, so revert() can undo it and nothing else. */
struct TuningUndo {
    qint64 pid = 0;
    /** when the process started, as Windows counts it; 0 when unknown */
    quint64 startedAt = 0;
    bool priorityChanged = false;
    PriorityLevel previousPriority = PriorityLevel::Normal;
    bool throttlingChanged = false;
    quint32 previousControlMask = 0;
    quint32 previousStateMask = 0;
    bool cpuSetsChanged = false;
    QList<quint32> previousCpuSets;
};

class ProcessTuning {
   public:
    /**
     * Applies the selected steps to the process. `undo` (if given) is filled for
     * revert(). `topology` defaults to the real one; tests hand in their own.
     */
    static TuningReport apply(qint64 pid, const TuningOptions& options, TuningUndo* undo, CpuTopology* topology = nullptr);
    static TuningReport revert(const TuningUndo& undo);

    /** Reads the current state of a process. */
    static ProcessState read(qint64 pid);

    /**
     * The CPU set ids of the fastest efficiency class, but only when there is
     * more than one class. Empty on an ordinary CPU.
     */
    static QList<quint32> performanceCpuSetIds(const QList<CpuSet>& sets);

    /**
     * Physical cores of the best efficiency class, counted from the CPU sets: every core of an
     * ordinary CPU, the performance cores of a hybrid one. This is what JvmFacts::performanceCores
     * wants. 0 for an empty list.
     */
    static int performanceCoreCount(const QList<CpuSet>& sets);

    /** Whether a pid may be touched at all. */
    static bool isTunable(qint64 pid, QString* why = nullptr);

    /** Sets the default CPU sets of a process (empty list clears them). The soft preference itself. */
    static bool setCpuSets(qint64 pid, const QList<quint32>& ids, QString* error = nullptr);
};

}  // namespace Runtime
