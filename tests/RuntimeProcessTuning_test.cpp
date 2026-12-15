// SPDX-License-Identifier: GPL-3.0-only
#include "RuntimeTestSupport.h"

#include <QOperatingSystemVersion>
#include <QProcess>

#include <algorithm>
#include <memory>

#include "minecraft/runtime/ProcessTuning.h"

using namespace Runtime;

namespace {

CpuSet cpu(quint32 id, int efficiencyClass)
{
    CpuSet set;
    set.id = id;
    set.efficiencyClass = efficiencyClass;
    set.coreIndex = static_cast<int>(id);
    set.logicalIndex = static_cast<int>(id);
    return set;
}

#ifdef Q_OS_WIN

/**
 * A harmless child: ping waits about a minute and prints to nowhere. It is started without a console
 * window, and it is the only process any test here changes.
 */
class Child {
   public:
    Child()
    {
        m_process.setProgram(QStringLiteral("ping.exe"));
        m_process.setArguments({ QStringLiteral("-n"), QStringLiteral("60"), QStringLiteral("127.0.0.1") });
        m_process.setStandardOutputFile(QProcess::nullDevice());
        m_process.setStandardErrorFile(QProcess::nullDevice());
        m_process.setCreateProcessArgumentsModifier(
            [](QProcess::CreateProcessArguments* arguments) { arguments->flags |= CREATE_NO_WINDOW; });
        m_process.start();
        m_started = m_process.waitForStarted(10000);
    }
    ~Child()
    {
        if (m_process.state() != QProcess::NotRunning) {
            m_process.kill();
            m_process.waitForFinished(10000);
        }
    }
    Child(const Child&) = delete;
    Child& operator=(const Child&) = delete;

    bool started() const { return m_started; }
    qint64 pid() const { return m_process.processId(); }
    void end()
    {
        m_process.kill();
        m_process.waitForFinished(10000);
    }

    /** The test's own way of putting the child at a priority, for arranging a case. */
    bool setPriorityClass(unsigned long priorityClass)
    {
        HANDLE handle = OpenProcess(PROCESS_SET_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid()));
        if (!handle)
            return false;
        const bool ok = SetPriorityClass(handle, priorityClass) != FALSE;
        CloseHandle(handle);
        return ok;
    }

   private:
    QProcess m_process;
    bool m_started = false;
};

/** A made-up hybrid layout built from the real ids, so that setting it is valid on this PC. */
QList<CpuSet> halfAndHalf(const QList<CpuSet>& real)
{
    QList<CpuSet> sorted = real;
    std::sort(sorted.begin(), sorted.end(), [](const CpuSet& a, const CpuSet& b) { return a.id < b.id; });
    QList<CpuSet> out;
    for (qsizetype i = 0; i < sorted.size(); ++i) {
        CpuSet set = sorted.at(i);
        set.efficiencyClass = i < sorted.size() / 2 ? 1 : 0;
        out.append(set);
    }
    return out;
}

#endif

}  // namespace

class ProcessTuningTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- which cores count as the fast ones

    void anOrdinaryCpuHasNothingToPrefer()
    {
        QCOMPARE(ProcessTuning::performanceCpuSetIds({ cpu(0, 0), cpu(1, 0), cpu(2, 0), cpu(3, 0) }), QList<quint32>());
        QCOMPARE(ProcessTuning::performanceCpuSetIds({ cpu(0, 1), cpu(1, 1) }), QList<quint32>());
        QCOMPARE(ProcessTuning::performanceCpuSetIds({}), QList<quint32>());
        QCOMPARE(ProcessTuning::performanceCpuSetIds({ cpu(7, 0) }), QList<quint32>());
    }

    void aHybridCpuPrefersTheHighestClass()
    {
        // 4 performance threads and 4 efficiency cores, in the order Windows lists them
        const QList<CpuSet> sets = { cpu(0, 1), cpu(2, 1), cpu(4, 1), cpu(6, 1), cpu(8, 0), cpu(9, 0), cpu(10, 0), cpu(11, 0) };
        QCOMPARE(ProcessTuning::performanceCpuSetIds(sets), (QList<quint32>{ 0, 2, 4, 6 }));
    }

    void moreThanTwoClassesPickOnlyTheTop()
    {
        const QList<CpuSet> sets = { cpu(1, 0), cpu(2, 1), cpu(3, 1), cpu(4, 2), cpu(5, 2) };
        QCOMPARE(ProcessTuning::performanceCpuSetIds(sets), (QList<quint32>{ 4, 5 }));
    }

    void theIdsComeBackSorted()
    {
        const QList<CpuSet> sets = { cpu(9, 3), cpu(2, 3), cpu(5, 3), cpu(1, 0) };
        QCOMPARE(ProcessTuning::performanceCpuSetIds(sets), (QList<quint32>{ 2, 5, 9 }));
    }

    void coresAreCountedPerPhysicalCoreOfTheBestClass()
    {
        // 4 cores with two threads each, all alike: an ordinary CPU
        QList<CpuSet> ordinary;
        for (int i = 0; i < 8; ++i) {
            CpuSet set = cpu(static_cast<quint32>(i), 0);
            set.coreIndex = i / 2;
            ordinary.append(set);
        }
        QCOMPARE(ProcessTuning::performanceCoreCount(ordinary), 4);
        // 2 performance cores with two threads each, 4 efficiency cores with one
        QList<CpuSet> hybrid;
        for (int i = 0; i < 4; ++i) {
            CpuSet set = cpu(static_cast<quint32>(i), 1);
            set.coreIndex = i / 2;
            hybrid.append(set);
        }
        for (int i = 4; i < 8; ++i) {
            CpuSet set = cpu(static_cast<quint32>(i), 0);
            set.coreIndex = i - 2;
            hybrid.append(set);
        }
        QCOMPARE(ProcessTuning::performanceCoreCount(hybrid), 2);
        QCOMPARE(ProcessTuning::performanceCoreCount({}), 0);
        // the two counts together tell JvmPolicy this is a hybrid CPU: 8 threads, 2 fast cores
        QVERIFY(hybrid.size() > 2 * ProcessTuning::performanceCoreCount(hybrid));
        QVERIFY(!(ordinary.size() > 2 * ProcessTuning::performanceCoreCount(ordinary)));
    }
    // ---- what may be touched at all

    void systemProcessesAndOurselvesAreRefused()
    {
        QString why;
        for (qint64 pid : { qint64(0), qint64(1), qint64(4) }) {
            QVERIFY2(!ProcessTuning::isTunable(pid, &why), qPrintable(QString::number(pid)));
            QVERIFY(why.contains(QLatin1String("system process")));
        }
        QVERIFY(!ProcessTuning::isTunable(-1, &why));
        QVERIFY(!ProcessTuning::isTunable(QCoreApplication::applicationPid(), &why));
        QVERIFY(why.contains(QLatin1String("this program itself")));
        QVERIFY(ProcessTuning::isTunable(QCoreApplication::applicationPid() + 1000, &why));
    }

    void tuningOurOwnProcessIsRefusedAndChangesNothing()
    {
        const ProcessState before = ProcessTuning::read(QCoreApplication::applicationPid());
        const TuningReport report = ProcessTuning::apply(QCoreApplication::applicationPid(), TuningOptions(), nullptr);
        QVERIFY(!report.ok());
        QCOMPARE(report.steps.size(), qsizetype(1));
        QCOMPARE(report.steps.first().outcome, TuningOutcome::Failed);
        QVERIFY(report.steps.first().detail.contains(QLatin1String("itself")));
        const ProcessState after = ProcessTuning::read(QCoreApplication::applicationPid());
#ifdef Q_OS_WIN
        QVERIFY(before.valid);
        QCOMPARE(after.priority, before.priority);
        QCOMPARE(after.throttlingControlled, before.throttlingControlled);
        QCOMPARE(after.cpuSets, before.cpuSets);
#endif
    }

    void systemProcessesAreRefusedByApply()
    {
        const TuningReport report = ProcessTuning::apply(4, TuningOptions(), nullptr);
        QVERIFY(!report.ok());
        QVERIFY(report.steps.first().detail.contains(QLatin1String("system process")));
        QVERIFY(!ProcessTuning::setCpuSets(4, { 0 }));
    }

    void aReportSaysWhatHappened()
    {
        TuningReport report;
        report.steps = { { QStringLiteral("priority"), TuningOutcome::Applied, QStringLiteral("raised") },
                         { QStringLiteral("power throttling"), TuningOutcome::AlreadySet, QStringLiteral("was off") },
                         { QStringLiteral("core preference"), TuningOutcome::NotApplicable, QStringLiteral("not hybrid") } };
        QVERIFY(report.ok());
        QVERIFY(report.find(QStringLiteral("priority")) != nullptr);
        QVERIFY(report.find(QStringLiteral("nothing")) == nullptr);
        const QString summary = report.summary();
        QVERIFY(summary.contains(QLatin1String("priority: applied. raised")));
        QVERIFY(summary.contains(QLatin1String("already set")));
        QVERIFY(summary.contains(QLatin1String("not applicable")));
        QCOMPARE(summary.count(QLatin1Char('\n')), 2);
        report.steps.append({ QStringLiteral("x"), TuningOutcome::Failed, QStringLiteral("no") });
        QVERIFY(!report.ok());
    }

#ifdef Q_OS_WIN

    // ---- a real child process

    void theStateOfAChildCanBeRead()
    {
        Child child;
        QVERIFY(child.started());
        const ProcessState state = ProcessTuning::read(child.pid());
        QVERIFY2(state.valid, qPrintable(state.error));
        QVERIFY(state.priority != PriorityLevel::Unknown);
        QVERIFY(state.priority != PriorityLevel::Realtime);
        QVERIFY(!state.throttlingOptedOut);
    }

    void priorityGoesToAboveNormalAndComesBack()
    {
        Child child;
        QVERIFY(child.started());
        QVERIFY(child.setPriorityClass(NORMAL_PRIORITY_CLASS));
        TuningOptions only;
        only.powerThrottling = false;
        only.coreSets = false;
        TuningUndo undo;
        const TuningReport report = ProcessTuning::apply(child.pid(), only, &undo);
        QVERIFY2(report.ok(), qPrintable(report.summary()));
        QCOMPARE(report.steps.size(), qsizetype(1));
        QCOMPARE(report.steps.first().outcome, TuningOutcome::Applied);
        QCOMPARE(ProcessTuning::read(child.pid()).priority, PriorityLevel::AboveNormal);
        QVERIFY(undo.priorityChanged);
        QVERIFY(!undo.throttlingChanged);
        QVERIFY(!undo.cpuSetsChanged);
        QCOMPARE(undo.previousPriority, PriorityLevel::Normal);

        const TuningReport back = ProcessTuning::revert(undo);
        QVERIFY2(back.ok(), qPrintable(back.summary()));
        QCOMPARE(ProcessTuning::read(child.pid()).priority, PriorityLevel::Normal);
    }

    void applyingAgainChangesNothingNew()
    {
        Child child;
        QVERIFY(child.started());
        QVERIFY(child.setPriorityClass(NORMAL_PRIORITY_CLASS));
        TuningOptions only;
        only.powerThrottling = false;
        only.coreSets = false;
        TuningUndo first;
        QCOMPARE(ProcessTuning::apply(child.pid(), only, &first).steps.first().outcome, TuningOutcome::Applied);
        TuningUndo second;
        const TuningReport again = ProcessTuning::apply(child.pid(), only, &second);
        QCOMPARE(again.steps.first().outcome, TuningOutcome::AlreadySet);
        QVERIFY(!second.priorityChanged);
        // reverting the first still works, reverting the second would do nothing
        QVERIFY(ProcessTuning::revert(first).ok());
        QCOMPARE(ProcessTuning::read(child.pid()).priority, PriorityLevel::Normal);
        QCOMPARE(ProcessTuning::revert(second).steps.first().outcome, TuningOutcome::NotApplicable);
    }

    void aProcessThatRunsHigherIsNeverLowered()
    {
        Child child;
        QVERIFY(child.started());
        QVERIFY(child.setPriorityClass(HIGH_PRIORITY_CLASS));
        TuningOptions only;
        only.powerThrottling = false;
        only.coreSets = false;
        TuningUndo undo;
        const TuningReport report = ProcessTuning::apply(child.pid(), only, &undo);
        QCOMPARE(report.steps.first().outcome, TuningOutcome::AlreadySet);
        QVERIFY(report.steps.first().detail.contains(QLatin1String("high")));
        QCOMPARE(ProcessTuning::read(child.pid()).priority, PriorityLevel::High);
        QVERIFY(!undo.priorityChanged);
        QCOMPARE(ProcessTuning::revert(undo).steps.first().outcome, TuningOutcome::NotApplicable);
        QCOMPARE(ProcessTuning::read(child.pid()).priority, PriorityLevel::High);
    }

    void priorityIsNeverRaisedBeyondAboveNormal()
    {
        for (unsigned long start :
             { static_cast<unsigned long>(IDLE_PRIORITY_CLASS), static_cast<unsigned long>(BELOW_NORMAL_PRIORITY_CLASS),
               static_cast<unsigned long>(NORMAL_PRIORITY_CLASS) }) {
            Child child;
            QVERIFY(child.started());
            QVERIFY(child.setPriorityClass(start));
            const TuningReport report = ProcessTuning::apply(child.pid(), TuningOptions(), nullptr);
            QVERIFY2(report.ok(), qPrintable(report.summary()));
            const PriorityLevel level = ProcessTuning::read(child.pid()).priority;
            QCOMPARE(level, PriorityLevel::AboveNormal);
            QVERIFY(level != PriorityLevel::High && level != PriorityLevel::Realtime);
        }
    }

    void powerThrottlingIsOptedOutOfAndRestored()
    {
        Child child;
        QVERIFY(child.started());
        TuningOptions only;
        only.priority = false;
        only.coreSets = false;
        TuningUndo undo;
        const TuningReport report = ProcessTuning::apply(child.pid(), only, &undo);
        // Every supported Windows (10 version 1709 and later, Server 2019 and later) takes the
        // opt out. A skip here once hid a bug, and a refused read once skipped the write.
        QVERIFY2(report.steps.first().outcome != TuningOutcome::NotApplicable, qPrintable(report.summary()));
        QVERIFY2(report.ok(), qPrintable(report.summary()));
        QCOMPARE(report.steps.first().outcome, TuningOutcome::Applied);
        QVERIFY(undo.throttlingChanged);

        // Reading it back is documented from build 22000 (Windows 11, Server 2025). Windows 10 and
        // Server 2019 and 2022 refuse the read, and then the undo can only hand it back to Windows.
        const int build = QOperatingSystemVersion::current().microVersion();
        const ProcessState tuned = ProcessTuning::read(child.pid());
        QVERIFY(tuned.valid);
        if (build >= 22000)
            QVERIFY2(tuned.throttlingReadable, qPrintable(QStringLiteral("build %1 should report the setting").arg(build)));
        qInfo().noquote() << QStringLiteral("Windows build %1: the setting %2 be read back")
                                 .arg(build)
                                 .arg(tuned.throttlingReadable ? QStringLiteral("can") : QStringLiteral("cannot"));
        if (tuned.throttlingReadable) {
            QVERIFY(tuned.throttlingControlled);
            QVERIFY(tuned.throttlingOptedOut);
        } else {
            QVERIFY(!tuned.throttlingControlled);
            QVERIFY(!tuned.throttlingOptedOut);
            QCOMPARE(undo.previousControlMask, 0u);
            QCOMPARE(undo.previousStateMask, 0u);
            QVERIFY(report.steps.first().detail.contains(QLatin1String("hands the choice back to Windows")));
        }

        QVERIFY2(ProcessTuning::revert(undo).ok(), "revert failed");
        const ProcessState back = ProcessTuning::read(child.pid());
        QVERIFY(!back.throttlingOptedOut);
        QVERIFY(!back.throttlingControlled);

        TuningUndo again;
        QVERIFY(ProcessTuning::apply(child.pid(), only, &again).ok());
        TuningUndo third;
        const TuningReport repeat = ProcessTuning::apply(child.pid(), only, &third);
        QVERIFY2(repeat.ok(), qPrintable(repeat.summary()));
        if (tuned.throttlingReadable) {
            // already opted out is recognised
            QCOMPARE(repeat.steps.first().outcome, TuningOutcome::AlreadySet);
            QVERIFY(!third.throttlingChanged);
        } else {
            // nothing to recognise it by, and saying it again is harmless
            QCOMPARE(repeat.steps.first().outcome, TuningOutcome::Applied);
        }
    }
    void aSoftCorePreferenceIsSetAndRemoved()
    {
        SystemCpuTopology system;
        const QList<CpuSet> real = system.cpuSets();
        if (real.size() < 2)
            QSKIP("needs at least two logical processors");
        Child child;
        QVERIFY(child.started());

        const QList<CpuSet> pretend = halfAndHalf(real);
        const QList<quint32> wanted = ProcessTuning::performanceCpuSetIds(pretend);
        QVERIFY(!wanted.isEmpty());
        QVERIFY(wanted.size() < real.size());
        StaticCpuTopology topology(pretend);

        TuningOptions only;
        only.priority = false;
        only.powerThrottling = false;
        TuningUndo undo;
        const TuningReport report = ProcessTuning::apply(child.pid(), only, &undo, &topology);
        QVERIFY2(report.ok(), qPrintable(report.summary()));
        QCOMPARE(report.steps.first().outcome, TuningOutcome::Applied);
        QCOMPARE(ProcessTuning::read(child.pid()).cpuSets, wanted);
        QVERIFY(undo.cpuSetsChanged);
        QVERIFY(undo.previousCpuSets.isEmpty());
        // a preference only: no affinity mask was set on the process
        // (the CPU set API is the only thing this library calls for cores)

        TuningUndo again;
        QCOMPARE(ProcessTuning::apply(child.pid(), only, &again, &topology).steps.first().outcome, TuningOutcome::AlreadySet);

        QVERIFY2(ProcessTuning::revert(undo).ok(), "revert failed");
        QVERIFY(ProcessTuning::read(child.pid()).cpuSets.isEmpty());
    }

    void anOrdinaryCpuReportsNotApplicable()
    {
        Child child;
        QVERIFY(child.started());
        QList<CpuSet> flat;
        for (quint32 i = 0; i < 8; ++i)
            flat.append(cpu(i, 0));
        StaticCpuTopology topology(flat);
        TuningOptions only;
        only.priority = false;
        only.powerThrottling = false;
        TuningUndo undo;
        const TuningReport report = ProcessTuning::apply(child.pid(), only, &undo, &topology);
        QCOMPARE(report.steps.first().outcome, TuningOutcome::NotApplicable);
        QVERIFY(report.steps.first().detail.contains(QLatin1String("same kind")));
        QVERIFY(!undo.cpuSetsChanged);
        QVERIFY(ProcessTuning::read(child.pid()).cpuSets.isEmpty());
    }

    void theRealTopologyEitherAppliesOrSaysItDoesNot()
    {
        Child child;
        QVERIFY(child.started());
        TuningOptions only;
        only.priority = false;
        only.powerThrottling = false;
        TuningUndo undo;
        const TuningReport report = ProcessTuning::apply(child.pid(), only, &undo);
        QVERIFY2(report.ok(), qPrintable(report.summary()));
        const TuningOutcome outcome = report.steps.first().outcome;
        QVERIFY(outcome == TuningOutcome::Applied || outcome == TuningOutcome::NotApplicable);
        qInfo().noquote() << QStringLiteral("core preference on this PC: %1").arg(report.summary());
        QVERIFY(ProcessTuning::revert(undo).ok());
        QVERIFY(ProcessTuning::read(child.pid()).cpuSets.isEmpty());
    }

    void theLowLevelCpuSetCallsRoundTrip()
    {
        SystemCpuTopology system;
        const QList<CpuSet> real = system.cpuSets();
        if (real.isEmpty())
            QSKIP("no CPU sets reported");
        Child child;
        QVERIFY(child.started());
        QList<quint32> ids;
        for (const CpuSet& set : real)
            ids.append(set.id);
        std::sort(ids.begin(), ids.end());
        QString error;
        QVERIFY2(ProcessTuning::setCpuSets(child.pid(), ids, &error), qPrintable(error));
        QCOMPARE(ProcessTuning::read(child.pid()).cpuSets, ids);
        QVERIFY2(ProcessTuning::setCpuSets(child.pid(), {}, &error), qPrintable(error));
        QVERIFY(ProcessTuning::read(child.pid()).cpuSets.isEmpty());
        // an id that is not a CPU set is refused by Windows, and nothing changes
        QVERIFY(!ProcessTuning::setCpuSets(child.pid(), { 0x7FFFFFF0u }, &error));
        QVERIFY(!error.isEmpty());
    }

    void everythingAtOnceIsOneUndo()
    {
        SystemCpuTopology system;
        const QList<CpuSet> real = system.cpuSets();
        Child child;
        QVERIFY(child.started());
        QVERIFY(child.setPriorityClass(NORMAL_PRIORITY_CLASS));
        const QList<CpuSet> pretend = real.size() >= 2 ? halfAndHalf(real) : real;
        StaticCpuTopology topology(pretend);
        TuningUndo undo;
        const TuningReport report = ProcessTuning::apply(child.pid(), TuningOptions(), &undo, &topology);
        QVERIFY2(report.ok(), qPrintable(report.summary()));
        QCOMPARE(report.steps.size(), qsizetype(3));
        const TuningReport back = ProcessTuning::revert(undo);
        QVERIFY2(back.ok(), qPrintable(back.summary()));
        const ProcessState state = ProcessTuning::read(child.pid());
        QCOMPARE(state.priority, PriorityLevel::Normal);
        QVERIFY(!state.throttlingOptedOut);
        QVERIFY(state.cpuSets.isEmpty());
    }

    void anUndoNeverHitsAProcessThatReusedTheId()
    {
        Child child;
        QVERIFY(child.started());
        QVERIFY(child.setPriorityClass(NORMAL_PRIORITY_CLASS));
        TuningOptions only;
        only.powerThrottling = false;
        only.coreSets = false;
        TuningUndo undo;
        QVERIFY(ProcessTuning::apply(child.pid(), only, &undo).ok());
        QVERIFY(undo.startedAt != 0);
        // pretend the process we tuned ended and another one got its id
        undo.startedAt += 12345;
        undo.previousPriority = PriorityLevel::Idle;
        const TuningReport report = ProcessTuning::revert(undo);
        QCOMPARE(report.steps.first().outcome, TuningOutcome::NotApplicable);
        QVERIFY(report.steps.first().detail.contains(QLatin1String("different process")));
        QCOMPARE(ProcessTuning::read(child.pid()).priority, PriorityLevel::AboveNormal);
    }

    void aProcessThatHasEndedIsReportedNotCrashedOn()
    {
        Child child;
        QVERIFY(child.started());
        const qint64 pid = child.pid();
        TuningUndo undo;
        QVERIFY(ProcessTuning::apply(pid, TuningOptions(), &undo).ok());
        child.end();
        // Only the guarded calls are made on an id that may be handed to a stranger any moment:
        // reading, and undoing, which checks when the process started before it touches anything.
        const TuningReport back = ProcessTuning::revert(undo);
        QVERIFY(!back.steps.isEmpty());
        QVERIFY(back.steps.first().outcome == TuningOutcome::NotApplicable || back.steps.first().outcome == TuningOutcome::Failed);
        QVERIFY(!back.steps.first().detail.isEmpty());
    }
    void anEmptyUndoDoesNothing()
    {
        const TuningReport report = ProcessTuning::revert(TuningUndo());
        QCOMPARE(report.steps.first().outcome, TuningOutcome::NotApplicable);
        QVERIFY(report.ok());
    }

#else

    void notOnWindowsEveryStepSaysSo()
    {
        const TuningReport report = ProcessTuning::apply(QCoreApplication::applicationPid() + 1000, TuningOptions(), nullptr);
        QCOMPARE(report.steps.first().outcome, TuningOutcome::NotApplicable);
    }

#endif
};

PORTAL_TEST_MAIN(ProcessTuningTest)
#include "RuntimeProcessTuning_test.moc"
