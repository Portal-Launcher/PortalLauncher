// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/runtime/ProcessTuning.h"

#include <QCoreApplication>
#include <QSet>

#include <algorithm>
#include <vector>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace Runtime {

namespace {

QString outcomeName(TuningOutcome outcome)
{
    switch (outcome) {
        case TuningOutcome::Applied:
            return QStringLiteral("applied");
        case TuningOutcome::AlreadySet:
            return QStringLiteral("already set");
        case TuningOutcome::NotApplicable:
            return QStringLiteral("not applicable");
        case TuningOutcome::Failed:
            return QStringLiteral("failed");
    }
    return QString();
}

[[maybe_unused]] QString priorityName(PriorityLevel level)
{
    switch (level) {
        case PriorityLevel::Idle:
            return QStringLiteral("idle");
        case PriorityLevel::BelowNormal:
            return QStringLiteral("below normal");
        case PriorityLevel::Normal:
            return QStringLiteral("normal");
        case PriorityLevel::AboveNormal:
            return QStringLiteral("above normal");
        case PriorityLevel::High:
            return QStringLiteral("high");
        case PriorityLevel::Realtime:
            return QStringLiteral("realtime");
        case PriorityLevel::Unknown:
            return QStringLiteral("unknown");
    }
    return QString();
}

[[maybe_unused]] int priorityRank(PriorityLevel level)
{
    switch (level) {
        case PriorityLevel::Idle:
            return 0;
        case PriorityLevel::BelowNormal:
            return 1;
        case PriorityLevel::Normal:
            return 2;
        case PriorityLevel::AboveNormal:
            return 3;
        case PriorityLevel::High:
            return 4;
        case PriorityLevel::Realtime:
            return 5;
        case PriorityLevel::Unknown:
            return 2;
    }
    return 2;
}

TuningStep step(const QString& what, TuningOutcome outcome, const QString& detail)
{
    return { what, outcome, detail };
}

}  // namespace

bool TuningReport::ok() const
{
    return std::none_of(steps.cbegin(), steps.cend(), [](const TuningStep& s) { return s.outcome == TuningOutcome::Failed; });
}

const TuningStep* TuningReport::find(const QString& what) const
{
    for (const TuningStep& s : steps) {
        if (s.what == what)
            return &s;
    }
    return nullptr;
}

QString TuningReport::summary() const
{
    QStringList lines;
    for (const TuningStep& s : steps)
        lines.append(QStringLiteral("%1: %2. %3").arg(s.what, outcomeName(s.outcome), s.detail));
    return lines.join(QLatin1Char('\n'));
}

QList<quint32> ProcessTuning::performanceCpuSetIds(const QList<CpuSet>& sets)
{
    if (sets.isEmpty())
        return {};
    int best = sets.first().efficiencyClass;
    QSet<int> classes;
    for (const CpuSet& set : sets) {
        classes.insert(set.efficiencyClass);
        best = std::max(best, set.efficiencyClass);
    }
    if (classes.size() < 2)
        return {};  // all cores alike: nothing to prefer
    QList<quint32> ids;
    for (const CpuSet& set : sets) {
        if (set.efficiencyClass == best)
            ids.append(set.id);
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

int ProcessTuning::performanceCoreCount(const QList<CpuSet>& sets)
{
    if (sets.isEmpty())
        return 0;
    int best = sets.first().efficiencyClass;
    for (const CpuSet& set : sets)
        best = std::max(best, set.efficiencyClass);
    QSet<int> cores;
    for (const CpuSet& set : sets) {
        if (set.efficiencyClass == best)
            cores.insert(set.coreIndex);
    }
    return static_cast<int>(cores.size());
}

bool ProcessTuning::isTunable(qint64 pid, QString* why)
{
    if (pid >= 0 && pid <= 4) {
        if (why)
            *why = QStringLiteral("process %1 is a system process and is never touched").arg(pid);
        return false;
    }
    if (pid < 0 || pid == QCoreApplication::applicationPid()) {
        if (why)
            *why = pid < 0 ? QStringLiteral("not a process id") : QStringLiteral("that is this program itself, which is never touched");
        return false;
    }
    return true;
}

#ifdef Q_OS_WIN

namespace {

constexpr DWORD TuneAccess = PROCESS_SET_INFORMATION | PROCESS_SET_LIMITED_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION;

class Process {
   public:
    Process(qint64 pid, DWORD access) { m_handle = OpenProcess(access, FALSE, static_cast<DWORD>(pid)); }
    ~Process()
    {
        if (m_handle)
            CloseHandle(m_handle);
    }
    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;

    bool ok() const { return m_handle != nullptr; }
    HANDLE handle() const { return m_handle; }
    bool alive() const
    {
        DWORD code = 0;
        return GetExitCodeProcess(m_handle, &code) && code == STILL_ACTIVE;
    }
    quint64 startedAt() const
    {
        FILETIME created, exited, kernel, user;
        if (!GetProcessTimes(m_handle, &created, &exited, &kernel, &user))
            return 0;
        return (static_cast<quint64>(created.dwHighDateTime) << 32) | created.dwLowDateTime;
    }

   private:
    HANDLE m_handle = nullptr;
};

PriorityLevel levelFromClass(DWORD priorityClass)
{
    switch (priorityClass) {
        case IDLE_PRIORITY_CLASS:
            return PriorityLevel::Idle;
        case BELOW_NORMAL_PRIORITY_CLASS:
            return PriorityLevel::BelowNormal;
        case NORMAL_PRIORITY_CLASS:
            return PriorityLevel::Normal;
        case ABOVE_NORMAL_PRIORITY_CLASS:
            return PriorityLevel::AboveNormal;
        case HIGH_PRIORITY_CLASS:
            return PriorityLevel::High;
        case REALTIME_PRIORITY_CLASS:
            return PriorityLevel::Realtime;
        default:
            return PriorityLevel::Unknown;
    }
}

DWORD classFromLevel(PriorityLevel level)
{
    switch (level) {
        case PriorityLevel::Idle:
            return IDLE_PRIORITY_CLASS;
        case PriorityLevel::BelowNormal:
            return BELOW_NORMAL_PRIORITY_CLASS;
        case PriorityLevel::AboveNormal:
            return ABOVE_NORMAL_PRIORITY_CLASS;
        case PriorityLevel::High:
            return HIGH_PRIORITY_CLASS;
        case PriorityLevel::Realtime:
            return REALTIME_PRIORITY_CLASS;
        case PriorityLevel::Normal:
        case PriorityLevel::Unknown:
            break;
    }
    return NORMAL_PRIORITY_CLASS;
}

bool readThrottling(HANDLE process, PROCESS_POWER_THROTTLING_STATE* state)
{
    *state = {};
    // Windows refuses the read, with an invalid parameter error, unless the version is filled in first
    state->Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    return GetProcessInformation(process, ProcessPowerThrottling, state, sizeof(*state)) != FALSE;
}

bool writeThrottling(HANDLE process, ULONG control, ULONG stateMask)
{
    PROCESS_POWER_THROTTLING_STATE state = {};
    state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    state.ControlMask = control;
    state.StateMask = stateMask;
    return SetProcessInformation(process, ProcessPowerThrottling, &state, sizeof(state)) != FALSE;
}

bool readCpuSets(HANDLE process, QList<quint32>* out, QString* error)
{
    out->clear();
    ULONG required = 0;
    const BOOL first = GetProcessDefaultCpuSets(process, nullptr, 0, &required);
    if (first && required == 0)
        return true;
    if (required == 0) {
        if (error)
            *error = QStringLiteral("Windows error %1").arg(static_cast<qlonglong>(GetLastError()));
        return false;
    }
    std::vector<ULONG> ids(required);
    ULONG count = required;
    if (!GetProcessDefaultCpuSets(process, ids.data(), count, &required)) {
        if (error)
            *error = QStringLiteral("Windows error %1").arg(static_cast<qlonglong>(GetLastError()));
        return false;
    }
    for (ULONG i = 0; i < required && i < ids.size(); ++i)
        out->append(ids[i]);
    std::sort(out->begin(), out->end());
    return true;
}

}  // namespace

QList<CpuSet> SystemCpuTopology::cpuSets()
{
    QList<CpuSet> out;
    ULONG length = 0;
    GetSystemCpuSetInformation(nullptr, 0, &length, GetCurrentProcess(), 0);
    if (length == 0)
        return out;
    std::vector<BYTE> buffer(length);
    if (!GetSystemCpuSetInformation(reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(buffer.data()), length, &length, GetCurrentProcess(), 0))
        return out;
    for (ULONG offset = 0; offset < length;) {
        const auto* info = reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION*>(buffer.data() + offset);
        if (info->Size == 0)
            break;
        if (info->Type == CpuSetInformation) {
            CpuSet set;
            set.id = info->CpuSet.Id;
            set.efficiencyClass = info->CpuSet.EfficiencyClass;
            set.coreIndex = info->CpuSet.CoreIndex;
            set.logicalIndex = info->CpuSet.LogicalProcessorIndex;
            out.append(set);
        }
        offset += info->Size;
    }
    return out;
}

ProcessState ProcessTuning::read(qint64 pid)
{
    ProcessState state;
    Process process(pid, PROCESS_QUERY_LIMITED_INFORMATION);
    if (!process.ok()) {
        state.error = QStringLiteral("could not open the process (it may have ended, or belong to someone else)");
        return state;
    }
    if (!process.alive()) {
        state.error = QStringLiteral("the process has ended");
        return state;
    }
    state.priority = levelFromClass(GetPriorityClass(process.handle()));
    PROCESS_POWER_THROTTLING_STATE throttle;
    if (readThrottling(process.handle(), &throttle)) {
        state.throttlingReadable = true;
        state.throttlingControlled = (throttle.ControlMask & PROCESS_POWER_THROTTLING_EXECUTION_SPEED) != 0;
        state.throttlingOptedOut = state.throttlingControlled && (throttle.StateMask & PROCESS_POWER_THROTTLING_EXECUTION_SPEED) == 0;
    }
    readCpuSets(process.handle(), &state.cpuSets, nullptr);
    state.valid = true;
    return state;
}

bool ProcessTuning::setCpuSets(qint64 pid, const QList<quint32>& ids, QString* error)
{
    QString why;
    if (!isTunable(pid, &why)) {
        if (error)
            *error = why;
        return false;
    }
    Process process(pid, TuneAccess);
    if (!process.ok()) {
        if (error)
            *error = QStringLiteral("could not open the process");
        return false;
    }
    std::vector<ULONG> list(ids.cbegin(), ids.cend());
    const BOOL done = SetProcessDefaultCpuSets(process.handle(), list.empty() ? nullptr : list.data(), static_cast<ULONG>(list.size()));
    if (!done && error)
        *error = QStringLiteral("Windows error %1").arg(static_cast<qlonglong>(GetLastError()));
    return done != FALSE;
}

TuningReport ProcessTuning::apply(qint64 pid, const TuningOptions& options, TuningUndo* undo, CpuTopology* topology)
{
    TuningReport report;
    report.pid = pid;
    if (undo)
        *undo = TuningUndo();

    QString why;
    if (!isTunable(pid, &why)) {
        report.steps.append(step(QStringLiteral("process"), TuningOutcome::Failed, why));
        return report;
    }
    Process process(pid, TuneAccess);
    if (!process.ok()) {
        report.steps.append(step(QStringLiteral("process"), TuningOutcome::Failed,
                                 QStringLiteral("Could not open the process. It may have ended, or it belongs to someone else.")));
        return report;
    }
    if (!process.alive()) {
        report.steps.append(
            step(QStringLiteral("process"), TuningOutcome::NotApplicable, QStringLiteral("The process has already ended.")));
        return report;
    }
    if (undo) {
        undo->pid = pid;
        undo->startedAt = process.startedAt();
    }

    if (options.priority) {
        const PriorityLevel before = levelFromClass(GetPriorityClass(process.handle()));
        if (priorityRank(before) >= priorityRank(PriorityLevel::AboveNormal)) {
            report.steps.append(
                step(QStringLiteral("priority"), TuningOutcome::AlreadySet,
                     QStringLiteral("The process already runs at %1 priority, which is left alone.").arg(priorityName(before))));
        } else if (SetPriorityClass(process.handle(), classFromLevel(PriorityLevel::AboveNormal))) {
            if (undo) {
                undo->priorityChanged = true;
                undo->previousPriority = before;
            }
            report.steps.append(step(QStringLiteral("priority"), TuningOutcome::Applied,
                                     QStringLiteral("Priority raised from %1 to above normal.").arg(priorityName(before))));
        } else {
            report.steps.append(
                step(QStringLiteral("priority"), TuningOutcome::Failed,
                     QStringLiteral("Windows refused the priority change (error %1).").arg(static_cast<qlonglong>(GetLastError()))));
        }
    }

    if (options.powerThrottling) {
        // Windows 10 1709 and later take the opt out, but only build 22000 and later will say what
        // it is set to. A refused read is therefore no reason to skip the write: on Windows 10 and
        // Server 2022 that would leave the game throttled every time.
        PROCESS_POWER_THROTTLING_STATE before;
        const bool readable = readThrottling(process.handle(), &before);
        if (!readable)
            before = {};  // a process nobody has told otherwise is left to the system
        const QString optedOut =
            QStringLiteral("The process opted out of power throttling, so Windows will not park it on slow cores to save power.");
        if (readable && (before.ControlMask & PROCESS_POWER_THROTTLING_EXECUTION_SPEED) != 0 &&
            (before.StateMask & PROCESS_POWER_THROTTLING_EXECUTION_SPEED) == 0) {
            report.steps.append(step(QStringLiteral("power throttling"), TuningOutcome::AlreadySet,
                                     QStringLiteral("The process already opted out of power throttling.")));
        } else if (writeThrottling(process.handle(), PROCESS_POWER_THROTTLING_EXECUTION_SPEED, 0)) {
            if (undo) {
                undo->throttlingChanged = true;
                undo->previousControlMask = before.ControlMask;
                undo->previousStateMask = before.StateMask;
            }
            report.steps.append(step(QStringLiteral("power throttling"), TuningOutcome::Applied,
                                     readable ? optedOut
                                              : optedOut + QStringLiteral(" This Windows cannot report the setting it had before, so "
                                                                          "undoing it hands the choice back to Windows.")));
        } else {
            const DWORD error = GetLastError();
            if (!readable && error == ERROR_INVALID_PARAMETER) {
                report.steps.append(step(QStringLiteral("power throttling"), TuningOutcome::NotApplicable,
                                         QStringLiteral("This Windows is older than Windows 10 version 1709 and has no power throttling "
                                                        "control for processes.")));
            } else {
                report.steps.append(step(
                    QStringLiteral("power throttling"), TuningOutcome::Failed,
                    QStringLiteral("Windows refused the power throttling change (error %1).").arg(static_cast<qlonglong>(error))));
            }
        }
    }

    if (options.coreSets) {
        SystemCpuTopology system;
        CpuTopology* source = topology ? topology : &system;
        const QList<quint32> wanted = performanceCpuSetIds(source->cpuSets());
        if (wanted.isEmpty()) {
            report.steps.append(step(QStringLiteral("core preference"), TuningOutcome::NotApplicable,
                                     QStringLiteral("All cores of this CPU are the same kind, so there is no faster group to prefer.")));
        } else {
            QList<quint32> before;
            QString error;
            if (!readCpuSets(process.handle(), &before, &error)) {
                report.steps.append(step(QStringLiteral("core preference"), TuningOutcome::Failed,
                                         QStringLiteral("Could not read the current CPU sets: %1.").arg(error)));
            } else if (before == wanted) {
                report.steps.append(
                    step(QStringLiteral("core preference"), TuningOutcome::AlreadySet,
                         QStringLiteral("The process already prefers these %1 performance core threads.").arg(wanted.size())));
            } else {
                std::vector<ULONG> list(wanted.cbegin(), wanted.cend());
                if (SetProcessDefaultCpuSets(process.handle(), list.data(), static_cast<ULONG>(list.size()))) {
                    if (undo) {
                        undo->cpuSetsChanged = true;
                        undo->previousCpuSets = before;
                    }
                    report.steps.append(step(
                        QStringLiteral("core preference"), TuningOutcome::Applied,
                        QStringLiteral("The process now prefers %1 performance core threads. It is a preference, not a fixed assignment.")
                            .arg(wanted.size())));
                } else {
                    report.steps.append(
                        step(QStringLiteral("core preference"), TuningOutcome::Failed,
                             QStringLiteral("Windows refused the CPU set change (error %1).").arg(static_cast<qlonglong>(GetLastError()))));
                }
            }
        }
    }
    return report;
}

TuningReport ProcessTuning::revert(const TuningUndo& undo)
{
    TuningReport report;
    report.pid = undo.pid;
    if (undo.pid == 0 || (!undo.priorityChanged && !undo.throttlingChanged && !undo.cpuSetsChanged)) {
        report.steps.append(step(QStringLiteral("process"), TuningOutcome::NotApplicable,
                                 QStringLiteral("Nothing was changed, so there is nothing to put back.")));
        return report;
    }
    QString why;
    if (!isTunable(undo.pid, &why)) {
        report.steps.append(step(QStringLiteral("process"), TuningOutcome::Failed, why));
        return report;
    }
    Process process(undo.pid, TuneAccess);
    if (!process.ok() || !process.alive()) {
        report.steps.append(
            step(QStringLiteral("process"), TuningOutcome::NotApplicable, QStringLiteral("The process has already ended.")));
        return report;
    }
    if (undo.startedAt != 0 && process.startedAt() != undo.startedAt) {
        report.steps.append(step(QStringLiteral("process"), TuningOutcome::NotApplicable,
                                 QStringLiteral("That process id belongs to a different process now, so nothing was touched.")));
        return report;
    }

    if (undo.priorityChanged) {
        if (SetPriorityClass(process.handle(), classFromLevel(undo.previousPriority)))
            report.steps.append(step(QStringLiteral("priority"), TuningOutcome::Applied,
                                     QStringLiteral("Priority is back to %1.").arg(priorityName(undo.previousPriority))));
        else
            report.steps.append(
                step(QStringLiteral("priority"), TuningOutcome::Failed, QStringLiteral("Windows refused to put the priority back.")));
    }
    if (undo.throttlingChanged) {
        if (writeThrottling(process.handle(), undo.previousControlMask, undo.previousStateMask))
            report.steps.append(step(QStringLiteral("power throttling"), TuningOutcome::Applied,
                                     QStringLiteral("Power throttling is back to what it was.")));
        else
            report.steps.append(step(QStringLiteral("power throttling"), TuningOutcome::Failed,
                                     QStringLiteral("Windows refused to put power throttling back.")));
    }
    if (undo.cpuSetsChanged) {
        std::vector<ULONG> list(undo.previousCpuSets.cbegin(), undo.previousCpuSets.cend());
        if (SetProcessDefaultCpuSets(process.handle(), list.empty() ? nullptr : list.data(), static_cast<ULONG>(list.size())))
            report.steps.append(step(QStringLiteral("core preference"), TuningOutcome::Applied,
                                     QStringLiteral("The core preference is back to what it was.")));
        else
            report.steps.append(step(QStringLiteral("core preference"), TuningOutcome::Failed,
                                     QStringLiteral("Windows refused to put the core preference back.")));
    }
    return report;
}

#else  // not Windows: nothing to tune, and every step says so

QList<CpuSet> SystemCpuTopology::cpuSets()
{
    return {};
}

ProcessState ProcessTuning::read(qint64)
{
    ProcessState state;
    state.error = QStringLiteral("process tuning only exists on Windows");
    return state;
}

bool ProcessTuning::setCpuSets(qint64, const QList<quint32>&, QString* error)
{
    if (error)
        *error = QStringLiteral("CPU sets only exist on Windows");
    return false;
}

TuningReport ProcessTuning::apply(qint64 pid, const TuningOptions&, TuningUndo* undo, CpuTopology*)
{
    TuningReport report;
    report.pid = pid;
    if (undo)
        *undo = TuningUndo();
    // A caller that names a system process or us has a bug whatever the system; say so the same way.
    QString why;
    if (!isTunable(pid, &why)) {
        report.steps.append(step(QStringLiteral("process"), TuningOutcome::Failed, why));
        return report;
    }
    report.steps.append(
        step(QStringLiteral("process"), TuningOutcome::NotApplicable, QStringLiteral("Process tuning only exists on Windows.")));
    return report;
}

TuningReport ProcessTuning::revert(const TuningUndo& undo)
{
    TuningReport report;
    report.pid = undo.pid;
    report.steps.append(
        step(QStringLiteral("process"), TuningOutcome::NotApplicable, QStringLiteral("Process tuning only exists on Windows.")));
    return report;
}

#endif

}  // namespace Runtime
