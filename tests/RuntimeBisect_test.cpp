// SPDX-License-Identifier: GPL-3.0-only
#include "RuntimeTestSupport.h"

#include <QRandomGenerator>

#include <cmath>

#include "minecraft/runtime/BisectPlanner.h"

using namespace Runtime;

namespace {

ModSet setOf(std::initializer_list<const char*> ids, const char* version = "1")
{
    ModSet set;
    for (const char* id : ids)
        set.insert(QString::fromLatin1(id), QString::fromLatin1(version));
    return set;
}

QStringList idsOf(const QList<BisectPlanner::Change>& changes)
{
    QStringList out;
    for (const BisectPlanner::Change& change : changes)
        out.append(change.id);
    out.sort();
    return out;
}

QStringList mods(int count)
{
    QStringList out;
    for (int i = 0; i < count; ++i)
        out.append(QStringLiteral("mod%1").arg(i, 2, 10, QLatin1Char('0')));
    return out;
}

/** An input where `names` are all added in the bad set on top of an empty good set. */
BisectPlanner::Input allAdded(const QStringList& names, const QMap<QString, QStringList>& requirements = {})
{
    BisectPlanner::Input input;
    for (const QString& name : names)
        input.bad.insert(name, QStringLiteral("1"));
    input.requirements = requirements;
    return input;
}

int ceilLog2(int n)
{
    return static_cast<int>(std::ceil(std::log2(static_cast<double>(n))));
}

/** Runs the search with a culprit set that makes a launch bad whenever all of it is present. */
struct Run {
    BisectPlanner::Result result;
    QList<ModSet> tested;
    bool everyTestWasConsistent = true;
    bool everyTestWasNew = true;
};

Run search(const BisectPlanner::Input& input, const QStringList& culprits)
{
    Run out;
    BisectPlanner planner(input);
    QSet<QString> seen;
    while (planner.state() == BisectPlanner::State::NeedsTest) {
        const ModSet set = planner.nextTest();
        out.tested.append(set);
        out.everyTestWasConsistent = out.everyTestWasConsistent && BisectPlanner::isConsistent(set, input.requirements);
        QStringList key;
        for (auto it = set.cbegin(); it != set.cend(); ++it)
            key.append(it.key() + QLatin1Char('=') + it.value());
        key.sort();
        out.everyTestWasNew = out.everyTestWasNew && !seen.contains(key.join(QLatin1Char(',')));
        seen.insert(key.join(QLatin1Char(',')));
        bool bad = true;
        for (const QString& culprit : culprits)
            bad = bad && set.contains(culprit) && set.value(culprit) == input.bad.value(culprit);
        planner.report(bad);
    }
    out.result = planner.result();
    return out;
}

}  // namespace

class BisectTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- trivial cases

    void identicalSetsHaveNothingToFind()
    {
        BisectPlanner::Input input;
        input.good = setOf({ "a", "b" });
        input.bad = setOf({ "a", "b" });
        BisectPlanner planner(input);
        QCOMPARE(planner.state(), BisectPlanner::State::Done);
        const BisectPlanner::Result result = planner.result();
        QCOMPARE(result.kind, BisectPlanner::Result::Kind::None);
        QCOMPARE(result.testsRun, 0);
        QVERIFY(result.summary.contains(QLatin1String("same")));
        QVERIFY(planner.changes().isEmpty());
    }

    void oneDifferenceIsTheAnswerWithoutAnyLaunch()
    {
        BisectPlanner::Input input;
        input.good = setOf({ "a", "b" });
        input.bad = setOf({ "a", "b", "c" });
        BisectPlanner planner(input);
        QCOMPARE(planner.state(), BisectPlanner::State::Done);
        const BisectPlanner::Result result = planner.result();
        QCOMPARE(result.kind, BisectPlanner::Result::Kind::Single);
        QCOMPARE(result.testsRun, 0);
        QCOMPARE(idsOf(result.culprits), QStringList{ QStringLiteral("c") });
        QCOMPARE(result.culprits.first().kind, BisectPlanner::Change::Kind::Added);
        QVERIFY(result.summary.contains(QLatin1String("\"c\" (added)")));
    }

    void differencesAreAddedRemovedOrChanged()
    {
        BisectPlanner::Input input;
        input.good = { { QStringLiteral("a"), QStringLiteral("1.0") },
                       { QStringLiteral("b"), QStringLiteral("1.0") },
                       { QStringLiteral("c"), QStringLiteral("1.0") } };
        input.bad = { { QStringLiteral("a"), QStringLiteral("2.0") },
                      { QStringLiteral("c"), QStringLiteral("1.0") },
                      { QStringLiteral("d"), QStringLiteral("3.0") } };
        BisectPlanner planner(input);
        const QList<BisectPlanner::Change> changes = planner.changes();
        QCOMPARE(changes.size(), qsizetype(3));
        QCOMPARE(changes.at(0).id, QStringLiteral("a"));
        QCOMPARE(changes.at(0).kind, BisectPlanner::Change::Kind::Changed);
        QCOMPARE(changes.at(0).fromVersion, QStringLiteral("1.0"));
        QCOMPARE(changes.at(0).toVersion, QStringLiteral("2.0"));
        QCOMPARE(changes.at(1).id, QStringLiteral("b"));
        QCOMPARE(changes.at(1).kind, BisectPlanner::Change::Kind::Removed);
        QCOMPARE(changes.at(2).id, QStringLiteral("d"));
        QCOMPARE(changes.at(2).kind, BisectPlanner::Change::Kind::Added);
    }

    // ---- finding one mod

    void everySingleCulpritIsFoundWithFewLaunches()
    {
        for (int n = 2; n <= 20; ++n) {
            const QStringList names = mods(n);
            for (const QString& culprit : names) {
                const Run run = search(allAdded(names), { culprit });
                const QByteArray who = QStringLiteral("n=%1 culprit=%2").arg(n).arg(culprit).toUtf8();
                QVERIFY2(run.result.kind == BisectPlanner::Result::Kind::Single, who.constData());
                QVERIFY2(idsOf(run.result.culprits) == QStringList{ culprit }, who.constData());
                QVERIFY2(run.result.alsoNeeded.isEmpty(), who.constData());
                QVERIFY2(run.result.testsRun <= 2 * ceilLog2(n) + 1,
                         qPrintable(QStringLiteral("%1 needed %2 launches").arg(QString::fromUtf8(who)).arg(run.result.testsRun)));
                QVERIFY2(run.everyTestWasNew, who.constData());
                QVERIFY2(run.everyTestWasConsistent, who.constData());
            }
        }
    }

    void sixteenModsTakeAtMostEightLaunches()
    {
        int worst = 0;
        const QStringList names = mods(16);
        for (const QString& culprit : names)
            worst = qMax(worst, search(allAdded(names), { culprit }).result.testsRun);
        QVERIFY2(worst <= 8, qPrintable(QString::number(worst)));
        // the unlucky ones take about log2 launches, not sixteen
        QVERIFY(worst >= 4);
    }

    void aHundredModsTakeAboutAHandfulOfLaunches()
    {
        const QStringList names = mods(100);
        int worst = 0;
        for (int i = 0; i < 100; i += 7)
            worst = qMax(worst, search(allAdded(names), { names.at(i) }).result.testsRun);
        QVERIFY2(worst <= 2 * ceilLog2(100) + 1, qPrintable(QString::number(worst)));
    }

    void theNamedModIsTheOneThatChangedVersion()
    {
        BisectPlanner::Input input;
        for (const QString& name : mods(6)) {
            input.good.insert(name, QStringLiteral("1.0"));
            input.bad.insert(name, QStringLiteral("2.0"));
        }
        // the update of mod03 is what hurts
        BisectPlanner planner(input);
        while (planner.state() == BisectPlanner::State::NeedsTest) {
            const ModSet set = planner.nextTest();
            planner.report(set.value(QStringLiteral("mod03")) == QLatin1String("2.0"));
        }
        const BisectPlanner::Result result = planner.result();
        QCOMPARE(result.kind, BisectPlanner::Result::Kind::Single);
        QCOMPARE(result.culprits.first().id, QStringLiteral("mod03"));
        QCOMPARE(result.culprits.first().kind, BisectPlanner::Change::Kind::Changed);
        QVERIFY(result.summary.contains(QLatin1String("changed from 1.0 to 2.0")));
    }

    void aModThatWasTakenOutCanBeTheCause()
    {
        BisectPlanner::Input input;
        input.good = setOf({ "a", "b", "c", "d" });
        input.bad = setOf({ "a", "c" });
        // b and d are gone in the bad set; the launch is bad whenever b is absent
        const BisectPlanner::Result result =
            BisectPlanner::run(input, [](const ModSet& set) { return !set.contains(QStringLiteral("b")); });
        QCOMPARE(result.kind, BisectPlanner::Result::Kind::Single);
        QCOMPARE(result.culprits.first().id, QStringLiteral("b"));
        QCOMPARE(result.culprits.first().kind, BisectPlanner::Change::Kind::Removed);
    }

    void mixedChangesFindTheRightOne()
    {
        BisectPlanner::Input input;
        input.good = { { QStringLiteral("a"), QStringLiteral("1") },
                       { QStringLiteral("b"), QStringLiteral("1") },
                       { QStringLiteral("c"), QStringLiteral("1") },
                       { QStringLiteral("d"), QStringLiteral("1") } };
        input.bad = { { QStringLiteral("a"), QStringLiteral("2") },
                      { QStringLiteral("c"), QStringLiteral("1") },
                      { QStringLiteral("d"), QStringLiteral("1") },
                      { QStringLiteral("e"), QStringLiteral("1") } };
        const BisectPlanner::Result result = BisectPlanner::run(input, [](const ModSet& set) { return set.contains(QStringLiteral("e")); });
        QCOMPARE(idsOf(result.culprits), QStringList{ QStringLiteral("e") });
        QCOMPARE(result.culprits.first().kind, BisectPlanner::Change::Kind::Added);
    }

    // ---- pairs and groups

    void everyPairThatOnlyFailsTogetherIsNamedAsAPair()
    {
        const QStringList names = mods(8);
        for (int i = 0; i < names.size(); ++i) {
            for (int j = i + 1; j < names.size(); ++j) {
                const Run run = search(allAdded(names), { names.at(i), names.at(j) });
                const QByteArray who = QStringLiteral("%1 + %2").arg(names.at(i), names.at(j)).toUtf8();
                QVERIFY2(run.result.kind == BisectPlanner::Result::Kind::Pair, who.constData());
                QVERIFY2(idsOf(run.result.culprits) == (QStringList{ names.at(i), names.at(j) }), who.constData());
                QVERIFY2(run.everyTestWasNew && run.everyTestWasConsistent, who.constData());
            }
        }
    }

    void aGroupOfThreeIsNamedAsAGroup()
    {
        const QStringList names = mods(10);
        const Run run = search(allAdded(names), { names.at(1), names.at(4), names.at(8) });
        QCOMPARE(run.result.kind, BisectPlanner::Result::Kind::Group);
        QCOMPARE(idsOf(run.result.culprits), (QStringList{ names.at(1), names.at(4), names.at(8) }));
        QVERIFY(run.result.summary.contains(QLatin1String("A group of 3 changes")));
    }

    void theFirstAndLastModAreNotSpecial()
    {
        const QStringList names = mods(9);
        QCOMPARE(idsOf(search(allAdded(names), { names.first() }).result.culprits), QStringList{ names.first() });
        QCOMPARE(idsOf(search(allAdded(names), { names.last() }).result.culprits), QStringList{ names.last() });
        QCOMPARE(idsOf(search(allAdded(names), { names.first(), names.last() }).result.culprits),
                 (QStringList{ names.first(), names.last() }));
    }

    // ---- mods that need each other

    void aLibraryIsNamedOnlyIfItIsTheCause()
    {
        // app needs lib, lib needs core; lib is the culprit and core only comes along
        const QMap<QString, QStringList> requirements = { { QStringLiteral("app"), { QStringLiteral("lib") } },
                                                          { QStringLiteral("lib"), { QStringLiteral("core") } } };
        const Run run = search(allAdded({ QStringLiteral("app"), QStringLiteral("core"), QStringLiteral("lib") }, requirements),
                               { QStringLiteral("lib") });
        QCOMPARE(run.result.kind, BisectPlanner::Result::Kind::Single);
        QCOMPARE(idsOf(run.result.culprits), QStringList{ QStringLiteral("lib") });
        QCOMPARE(idsOf(run.result.alsoNeeded), QStringList{ QStringLiteral("core") });
        QVERIFY(run.result.summary.contains(QLatin1String("They bring along: core.")));
        QVERIFY(run.everyTestWasConsistent);
    }

    void theTopOfAChainIsTheCulpritWhenItIsTheCause()
    {
        const QMap<QString, QStringList> requirements = { { QStringLiteral("app"), { QStringLiteral("lib") } },
                                                          { QStringLiteral("lib"), { QStringLiteral("core") } } };
        const Run run = search(allAdded({ QStringLiteral("app"), QStringLiteral("core"), QStringLiteral("lib") }, requirements),
                               { QStringLiteral("app") });
        QCOMPARE(idsOf(run.result.culprits), QStringList{ QStringLiteral("app") });
        QCOMPARE(idsOf(run.result.alsoNeeded), (QStringList{ QStringLiteral("core"), QStringLiteral("lib") }));
        QVERIFY(run.everyTestWasConsistent);
    }

    void theBottomOfAChainIsFoundAlone()
    {
        const QMap<QString, QStringList> requirements = { { QStringLiteral("app"), { QStringLiteral("lib") } },
                                                          { QStringLiteral("lib"), { QStringLiteral("core") } } };
        const Run run = search(allAdded({ QStringLiteral("app"), QStringLiteral("core"), QStringLiteral("lib") }, requirements),
                               { QStringLiteral("core") });
        QCOMPARE(idsOf(run.result.culprits), QStringList{ QStringLiteral("core") });
        QVERIFY(run.result.alsoNeeded.isEmpty());
    }

    void noLaunchIsEverTestedWithAModMissingWhatItNeeds()
    {
        // two chains of four and a few free mods
        QMap<QString, QStringList> requirements;
        QStringList names;
        for (const QString& chain : { QStringLiteral("x"), QStringLiteral("y") }) {
            for (int i = 0; i < 4; ++i) {
                const QString name = chain + QString::number(i);
                names.append(name);
                if (i > 0)
                    requirements.insert(name, { chain + QString::number(i - 1) });
            }
        }
        names += { QStringLiteral("free1"), QStringLiteral("free2"), QStringLiteral("free3") };
        for (const QString& culprit : names) {
            const Run run = search(allAdded(names, requirements), { culprit });
            QVERIFY2(run.everyTestWasConsistent, qPrintable(culprit));
            QVERIFY2(run.everyTestWasNew, qPrintable(culprit));
            // the named mod is the culprit, or at least the culprit comes along with what it needs
            QSet<QString> found;
            for (const BisectPlanner::Change& change : run.result.culprits)
                found.insert(change.id);
            for (const BisectPlanner::Change& change : run.result.alsoNeeded)
                found.insert(change.id);
            QVERIFY2(found.contains(culprit), qPrintable(culprit));
            QVERIFY2(idsOf(run.result.culprits) == QStringList{ culprit }, qPrintable(culprit));
        }
    }

    void removingAModDragsOutWhatNeedsIt()
    {
        // good has lib, app (needs lib) and other; bad has only other. Removing lib alone would break app.
        BisectPlanner::Input input;
        input.good = setOf({ "app", "lib", "other" });
        input.bad = setOf({ "other" });
        input.requirements = { { QStringLiteral("app"), { QStringLiteral("lib") } } };
        QList<ModSet> tested;
        const BisectPlanner::Result result = BisectPlanner::run(input, [&](const ModSet& set) {
            tested.append(set);
            return !set.contains(QStringLiteral("lib"));  // losing lib is what hurts
        });
        for (const ModSet& set : tested)
            QVERIFY(BisectPlanner::isConsistent(set, input.requirements));
        QCOMPARE(idsOf(result.culprits), QStringList{ QStringLiteral("lib") });
        QCOMPARE(idsOf(result.alsoNeeded), QStringList{ QStringLiteral("app") });
        QCOMPARE(result.culprits.first().kind, BisectPlanner::Change::Kind::Removed);
    }

    void updatedModsKeepWorkingWithTheirNewDependencies()
    {
        // the update of "app" brought a new library "newlib"; both are changes, and the library comes with the app
        BisectPlanner::Input input;
        input.good = { { QStringLiteral("app"), QStringLiteral("1") }, { QStringLiteral("x"), QStringLiteral("1") } };
        input.bad = { { QStringLiteral("app"), QStringLiteral("2") },
                      { QStringLiteral("newlib"), QStringLiteral("1") },
                      { QStringLiteral("x"), QStringLiteral("2") } };
        // only version 2 of the app needs the new library; the old one never did
        input.requirements = { { QStringLiteral("app@2"), { QStringLiteral("newlib") } } };
        QList<ModSet> tested;
        const BisectPlanner::Result result = BisectPlanner::run(input, [&](const ModSet& set) {
            tested.append(set);
            return set.value(QStringLiteral("app")) == QLatin1String("2");
        });
        for (const ModSet& set : tested) {
            if (set.value(QStringLiteral("app")) == QLatin1String("2"))
                QVERIFY(set.contains(QStringLiteral("newlib")));
        }
        QCOMPARE(idsOf(result.culprits), QStringList{ QStringLiteral("app") });
        QCOMPARE(idsOf(result.alsoNeeded), QStringList{ QStringLiteral("newlib") });
    }

    void requirementsCanBeSpecificToAVersion()
    {
        const QMap<QString, QStringList> requirements = { { QStringLiteral("app"), { QStringLiteral("old-lib") } },
                                                          { QStringLiteral("app@2"), { QStringLiteral("new-lib") } } };
        ModSet v1 = { { QStringLiteral("app"), QStringLiteral("1") }, { QStringLiteral("old-lib"), QStringLiteral("1") } };
        ModSet v2 = { { QStringLiteral("app"), QStringLiteral("2") }, { QStringLiteral("new-lib"), QStringLiteral("1") } };
        // the version entry wins over the plain one, which still applies to every other version
        QVERIFY(BisectPlanner::isConsistent(v1, requirements));
        QVERIFY(BisectPlanner::isConsistent(v2, requirements));
        v2.insert(QStringLiteral("old-lib"), QStringLiteral("1"));
        v2.remove(QStringLiteral("new-lib"));
        QVERIFY(!BisectPlanner::isConsistent(v2, requirements));
    }
    void aRingOfModsThatNeedEachOtherIsNamedWhole()
    {
        const QMap<QString, QStringList> requirements = { { QStringLiteral("a"), { QStringLiteral("b") } },
                                                          { QStringLiteral("b"), { QStringLiteral("a") } } };
        const Run run =
            search(allAdded({ QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("d") }, requirements),
                   { QStringLiteral("a") });
        QCOMPARE(idsOf(run.result.culprits), (QStringList{ QStringLiteral("a"), QStringLiteral("b") }));
        QVERIFY(run.everyTestWasConsistent);
    }

    // ---- the search stays honest

    void testSetsAlwaysStartFromTheGoodSet()
    {
        BisectPlanner::Input input;
        input.good = setOf({ "base1", "base2" });
        input.bad = setOf({ "base1", "base2", "n1", "n2", "n3", "n4" });
        BisectPlanner planner(input);
        while (planner.state() == BisectPlanner::State::NeedsTest) {
            const ModSet set = planner.nextTest();
            QVERIFY(set.contains(QStringLiteral("base1")) && set.contains(QStringLiteral("base2")));
            // a test is never the good set itself and never the whole bad set
            QVERIFY(set != input.good);
            QVERIFY(set != input.bad);
            QVERIFY(!planner.nextTestChanges().isEmpty());
            for (const QString& change : planner.nextTestChanges())
                QVERIFY(set.contains(change));
            planner.report(set.contains(QStringLiteral("n3")));
        }
        QCOMPARE(idsOf(planner.result().culprits), QStringList{ QStringLiteral("n3") });
    }

    void theHistoryOfTestedSetsIsKept()
    {
        const Run run = search(allAdded(mods(12)), { QStringLiteral("mod07") });
        BisectPlanner planner(allAdded(mods(12)));
        while (planner.state() == BisectPlanner::State::NeedsTest)
            planner.report(planner.nextTest().contains(QStringLiteral("mod07")));
        QCOMPARE(planner.testedSets().size(), run.tested.size());
        QCOMPARE(planner.testsRun(), planner.testedSets().size());
        QCOMPARE(planner.result().testsRun, planner.testsRun());
    }

    void reportingAfterTheEndChangesNothing()
    {
        BisectPlanner planner(allAdded(mods(4)));
        while (planner.state() == BisectPlanner::State::NeedsTest)
            planner.report(planner.nextTest().contains(QStringLiteral("mod02")));
        const int tests = planner.testsRun();
        const BisectPlanner::Result before = planner.result();
        planner.report(true);
        planner.report(false);
        QCOMPARE(planner.testsRun(), tests);
        QCOMPARE(idsOf(planner.result().culprits), idsOf(before.culprits));
    }

    void theSearchTerminatesWhateverTheOutcomes()
    {
        // an oracle that answers in a pattern with no logic behind it must still end, with a valid result
        QRandomGenerator random(20261003);
        for (int round = 0; round < 40; ++round) {
            const int n = 2 + static_cast<int>(random.bounded(14));
            BisectPlanner planner(allAdded(mods(n)));
            int guard = 0;
            while (planner.state() == BisectPlanner::State::NeedsTest && guard++ < 10000)
                planner.report(random.bounded(2) == 1);
            QVERIFY2(guard < 10000, qPrintable(QString::number(n)));
            QCOMPARE(planner.state(), BisectPlanner::State::Done);
            QVERIFY(!planner.result().culprits.isEmpty());
        }
    }

    void randomDependencyGraphsAlwaysYieldTheCulpritWithItsLibraries()
    {
        QRandomGenerator random(7102026);
        int searches = 0;
        double worstRatio = 0.0;
        for (int round = 0; round < 150; ++round) {
            const int n = 3 + static_cast<int>(random.bounded(18));
            const QStringList names = mods(n);
            // each mod may require a few lower numbered ones, so there are no cycles
            QMap<QString, QStringList> requirements;
            for (int i = 1; i < n; ++i) {
                QStringList needs;
                for (int tries = 0; tries < 2; ++tries) {
                    if (random.bounded(3) == 0)
                        needs.append(names.at(static_cast<int>(random.bounded(static_cast<quint32>(i)))));
                }
                needs.removeDuplicates();
                if (!needs.isEmpty())
                    requirements.insert(names.at(i), needs);
            }
            const QString culprit = names.at(static_cast<int>(random.bounded(static_cast<quint32>(n))));
            const Run run = search(allAdded(names, requirements), { culprit });
            ++searches;
            QVERIFY2(run.everyTestWasConsistent, qPrintable(QStringLiteral("round %1").arg(round)));
            QVERIFY2(run.everyTestWasNew, qPrintable(QStringLiteral("round %1").arg(round)));

            // what has to be present for the culprit to be present
            QSet<QString> closure{ culprit };
            QStringList work{ culprit };
            while (!work.isEmpty()) {
                const QString current = work.takeLast();
                for (const QString& need : requirements.value(current)) {
                    if (!closure.contains(need)) {
                        closure.insert(need);
                        work.append(need);
                    }
                }
            }
            QSet<QString> named;
            for (const BisectPlanner::Change& change : run.result.culprits)
                named.insert(change.id);
            for (const BisectPlanner::Change& change : run.result.alsoNeeded)
                named.insert(change.id);
            QVERIFY2(named == closure, qPrintable(QStringLiteral("round %1 culprit %2").arg(round).arg(culprit)));
            QVERIFY2(run.result.culprits.size() == 1 && run.result.culprits.first().id == culprit,
                     qPrintable(QStringLiteral("round %1 culprit %2").arg(round).arg(culprit)));
            // with libraries along, confirming the minimum can cost more than halving, but never more than two launches per mod
            QVERIFY2(run.result.testsRun <= 2 * n,
                     qPrintable(QStringLiteral("round %1 n=%2 tests=%3").arg(round).arg(n).arg(run.result.testsRun)));
            worstRatio = qMax(worstRatio, static_cast<double>(run.result.testsRun) / n);
        }
        QCOMPARE(searches, 150);
        qInfo().noquote() << QStringLiteral("worst launches per mod over 150 random graphs: %1").arg(worstRatio, 0, 'f', 2);
    }

    // ---- bad input

    void aBadSetThatIsMissingARequiredModIsRefused()
    {
        BisectPlanner::Input input;
        input.good = setOf({ "a" });
        input.bad = setOf({ "a", "app" });
        input.requirements = { { QStringLiteral("app"), { QStringLiteral("lib") } } };
        BisectPlanner planner(input);
        QCOMPARE(planner.state(), BisectPlanner::State::Invalid);
        QVERIFY(planner.error().contains(QLatin1String("bad set")));
        QVERIFY(planner.error().contains(QLatin1String("app needs lib")));
        QCOMPARE(planner.result().kind, BisectPlanner::Result::Kind::None);
        QVERIFY(planner.result().summary.contains(QLatin1String("app needs lib")));
        // reporting into an invalid planner is harmless
        planner.report(true);
        QCOMPARE(planner.testsRun(), 0);
    }

    void aGoodSetThatIsMissingARequiredModIsRefused()
    {
        BisectPlanner::Input input;
        input.good = setOf({ "app" });
        input.bad = setOf({ "app", "lib" });
        input.requirements = { { QStringLiteral("app"), { QStringLiteral("lib") } } };
        BisectPlanner planner(input);
        QCOMPARE(planner.state(), BisectPlanner::State::Invalid);
        QVERIFY(planner.error().contains(QLatin1String("good set")));
    }

    void consistencyIsCheckedOnTheSetNotTheWholeMap()
    {
        const QMap<QString, QStringList> requirements = { { QStringLiteral("app"), { QStringLiteral("lib") } },
                                                          { QStringLiteral("unrelated"), { QStringLiteral("nothing") } } };
        QVERIFY(BisectPlanner::isConsistent(setOf({ "app", "lib" }), requirements));
        QVERIFY(BisectPlanner::isConsistent(setOf({ "lib" }), requirements));
        QVERIFY(!BisectPlanner::isConsistent(setOf({ "app" }), requirements));
        QVERIFY(BisectPlanner::isConsistent(ModSet(), requirements));
    }

    void anUnfinishedSearchSaysSo()
    {
        BisectPlanner planner(allAdded(mods(4)));
        QCOMPARE(planner.state(), BisectPlanner::State::NeedsTest);
        QVERIFY(planner.result().summary.contains(QLatin1String("not finished")));
        QVERIFY(!planner.nextTest().isEmpty());
    }

    void summariesAreForPeopleAndHaveNoEmDash()
    {
        const Run single = search(allAdded(mods(8)), { QStringLiteral("mod05") });
        QVERIFY(single.result.summary.contains(QLatin1String("\"mod05\" (added)")));
        QVERIFY(single.result.summary.contains(QLatin1String("test launch")));
        QVERIFY(!single.result.summary.contains(QChar(0x2014)));
        const Run pair = search(allAdded(mods(8)), { QStringLiteral("mod01"), QStringLiteral("mod06") });
        QVERIFY(pair.result.summary.startsWith(QLatin1String("Two changes only cause it together")));
        QVERIFY(!pair.result.summary.contains(QChar(0x2014)));
    }
};

PORTAL_TEST_MAIN(BisectTest)
#include "RuntimeBisect_test.moc"
