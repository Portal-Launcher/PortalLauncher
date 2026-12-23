// SPDX-License-Identifier: GPL-3.0-only
/*
 *  The launcher's side of settings sync, without a game: the launch hooks, the
 *  settings page's operations, and the launch step itself inside a real launch
 *  task, all against temporary instance folders.
 */
// the launcher's headers come first: the test support pulls in windows.h, whose macros break some of them
#include "QObjectPtr.h"
#include "launch/LaunchStep.h"
#include "launch/LaunchTask.h"
#include "launch/LogModel.h"

#include "SyncTestSupport.h"

#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QSignalSpy>

#include <algorithm>
#include <functional>
#include <memory>

#include "PrivateServers.h"
#include "minecraft/ServersDat.h"
#include "minecraft/sync/SyncLaunchStep.h"
#include "minecraft/sync/SyncService.h"
#include "settings/INISettingsObject.h"

using namespace Sync;
using Testing::Rig;
using Testing::setLine;
using Testing::writeFile;

namespace {

Facts toFacts(const Participant& p)
{
    return Facts{ p.id, p.name, p.gameDir, p.minecraftVersion, false };
}

QString backupRootOfInstance(const Rig& rig, const Participant& p)
{
    return rig.dir.filePath(QStringLiteral("instances/%1/backups/settings-sync").arg(p.id));
}

QStringList backupFolders(const Rig& rig, const Participant& p)
{
    return QDir(backupRootOfInstance(rig, p)).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
}

// A service over its own settings file and data folder, the way the launcher makes one.
struct Fixture {
    Rig rig;
    std::unique_ptr<INISettingsObject> settings;
    std::unique_ptr<Service> service;

    Fixture()
    {
        settings = std::make_unique<INISettingsObject>(rig.dir.filePath(QStringLiteral("prismlauncher.cfg")));
        service = std::make_unique<Service>(settings.get(), rig.dir.filePath(QStringLiteral("sync")));
    }

    void turnOn(const std::function<void(Options&)>& edit = {})
    {
        Options options = service->options();
        options.enabled = true;
        if (edit)
            edit(options);
        service->setOptions(options);
    }

    Participant instance(const QString& id, const QByteArray& options = QByteArray())
    {
        Participant p = rig.instance(id, QStringLiteral("1.21.1"));
        Rig::write(p, QStringLiteral("options.txt"), options.isEmpty() ? Testing::fixture(QStringLiteral("options-1.21.1.txt")) : options);
        return p;
    }
};

// The launcher's own launch task with nothing in it that needs an instance object or a game:
// the steps run in order and are finalized in reverse, exactly as in a real launch.
class BareLaunch : public LaunchTask {
   public:
    BareLaunch() : LaunchTask(nullptr) { m_logModel.reset(new LogModel()); }

    void executeTask() override
    {
        state = LaunchTask::Running;
        onStepFinished();
    }

    QStringList log() const
    {
        QStringList lines;
        for (int row = 0; row < m_logModel->rowCount(); ++row)
            lines.append(m_logModel->data(m_logModel->index(row), Qt::DisplayRole).toString());
        return lines;
    }

   protected:
    void emitSucceeded() override { Task::emitSucceeded(); }
    void emitFailed(QString reason) override { Task::emitFailed(reason); }
    void emitAborted() override { Task::emitAborted(); }
};

// Stands in for the step that starts the game: it does to the game folder what a session would,
// and ends the way the game ended.
class PretendGame : public LaunchStep {
   public:
    PretendGame(LaunchTask* parent, std::function<bool()> play) : LaunchStep(parent), m_play(std::move(play)) {}

    void executeTask() override
    {
        if (!m_play || m_play())
            emitSucceeded();
        else
            emitFailed(QStringLiteral("The game crashed"));
    }

   private:
    std::function<bool()> m_play;
};

struct Launched {
    bool succeeded = false;
    QString error;
    QStringList log;
};

Launched launch(Service* service, const Participant& instance, const std::function<bool()>& play = {})
{
    BareLaunch task;
    auto sync = makeShared<SyncLaunchStep>(&task);
    sync->setSubject(service, toFacts(instance));
    task.appendStep(sync);
    task.appendStep(makeShared<PretendGame>(&task, play));
    task.start();
    return { task.wasSuccessful(), task.failReason(), task.log() };
}

bool mentionsSync(const QStringList& log)
{
    return std::any_of(log.cbegin(), log.cend(), [](const QString& line) { return line.contains(QLatin1String("Settings sync")); });
}

}  // namespace

class SyncLaunchTest : public QObject {
    Q_OBJECT

   private slots:
    void off_touchesNothing()
    {
        Fixture f;
        const Participant a = f.instance(QStringLiteral("a"));
        const QByteArray before = Rig::read(a, QStringLiteral("options.txt"));

        const HookReport launch = f.service->beforeLaunch(toFacts(a));
        const HookReport exit = f.service->afterExit(toFacts(a));

        QVERIFY(!launch.ran);
        QVERIFY(!exit.ran);
        QVERIFY(launch.lines.isEmpty());
        QCOMPARE(Rig::read(a, QStringLiteral("options.txt")), before);
        QVERIFY(!QDir(f.rig.dir.filePath(QStringLiteral("sync"))).exists());
        QVERIFY(!QDir(backupRootOfInstance(f.rig, a)).exists());
    }

    void launchAndExit_carryAChangeToAnotherInstance()
    {
        Fixture f;
        f.turnOn();
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));

        // the first launch of each only learns what it looks like
        QVERIFY(f.service->beforeLaunch(toFacts(a)).ran);
        QVERIFY(f.service->beforeLaunch(toFacts(b)).ran);
        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 0);

        // the player changes the field of view and the jump key in a
        QByteArray played = Rig::read(a, QStringLiteral("options.txt"));
        played = setLine(played, "fov", "0.25");
        played = setLine(played, "key_key.jump", "key.keyboard.left.shift");
        QVERIFY(Rig::write(a, QStringLiteral("options.txt"), played));
        const HookReport exit = f.service->afterExit(toFacts(a));
        QVERIFY(exit.ran);
        QCOMPARE(exit.changed, 2);

        // b is launched next and gets exactly those two lines
        const QByteArray bBefore = Rig::read(b, QStringLiteral("options.txt"));
        const HookReport launch = f.service->beforeLaunch(toFacts(b));
        QCOMPARE(launch.changed, 2);
        QVERIFY(!launch.lines.isEmpty());
        QVERIFY(!launch.lines.first().warning);
        const QByteArray bAfter = Rig::read(b, QStringLiteral("options.txt"));
        QCOMPARE(Testing::changedKeys(bBefore, bAfter), QStringList({ QStringLiteral("fov"), QStringLiteral("key_key.jump") }));
        QCOMPARE(Testing::valueOf(bAfter, QStringLiteral("fov")), QStringLiteral("0.25"));
        QCOMPARE(Testing::valueOf(bAfter, QStringLiteral("key_key.jump")), QStringLiteral("key.keyboard.left.shift"));

        // the replaced file is in b's own backups folder, byte for byte
        const QStringList folders = backupFolders(f.rig, b);
        QCOMPARE(folders.size(), 1);
        QCOMPARE(Testing::readFile(QDir(backupRootOfInstance(f.rig, b)).filePath(folders.first() + QStringLiteral("/options.txt"))), bBefore);
        QVERIFY(backupFolders(f.rig, a).isEmpty());

        // a launch with nothing to carry writes nothing and makes no backup
        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 0);
        QCOMPARE(backupFolders(f.rig, b).size(), 1);

        // the page's history has it as one automatic copy
        const QList<Batch> batches = f.service->batches();
        QCOMPARE(batches.size(), 1);
        QVERIFY(batches.first().automatic);
        QVERIFY(batches.first().canUndo);
        QCOMPARE(batches.first().changes, 2);
        QCOMPARE(batches.first().source, QStringLiteral("a (name)"));

        // undoing puts b back to the very same bytes, and the next launch does not copy the values again
        const UndoOutcome undone = f.service->undo(batches.first().syncId);
        QCOMPARE(undone.restored, 1);
        QVERIFY(undone.problems.isEmpty());
        QCOMPARE(Rig::read(b, QStringLiteral("options.txt")), bBefore);
        QVERIFY(f.service->batches().first().undone);
        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 0);
        QCOMPARE(Rig::read(b, QStringLiteral("options.txt")), bBefore);
    }

    void aSettingChangedAfterTheCopyIsKeptByUndo()
    {
        Fixture f;
        f.turnOn();
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));
        f.service->beforeLaunch(toFacts(a));
        f.service->beforeLaunch(toFacts(b));
        Rig::write(a, QStringLiteral("options.txt"), setLine(Rig::read(a, QStringLiteral("options.txt")), "fov", "0.25"));
        f.service->afterExit(toFacts(a));
        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 1);

        // the game saved options.txt again after the copy, with a change of the player's in it
        Rig::write(b, QStringLiteral("options.txt"), setLine(Rig::read(b, QStringLiteral("options.txt")), "guiScale", "2"));
        const QByteArray saved = Rig::read(b, QStringLiteral("options.txt"));
        const UndoOutcome undone = f.service->undo(f.service->batches().first().syncId);
        QCOMPARE(undone.restored, 1);
        QVERIFY(!undone.conflict);
        QVERIFY(undone.problems.isEmpty());
        QCOMPARE(Rig::read(b, QStringLiteral("options.txt")), setLine(saved, "fov", "0.5"));
        // the copied value is not brought back, and the player's own change is passed on
        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 0);
        QCOMPARE(f.service->beforeLaunch(toFacts(a)).changed, 1);
        QCOMPARE(Testing::valueOf(Rig::read(a, QStringLiteral("options.txt")), QStringLiteral("guiScale")), QStringLiteral("2"));
    }

    // The game would write its own settings over the old ones when it closes.
    void anUndoIsRefusedWhileTheGameRuns()
    {
        Fixture f;
        f.turnOn();
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));
        f.service->beforeLaunch(toFacts(a));
        f.service->beforeLaunch(toFacts(b));
        const QByteArray bBefore = Rig::read(b, QStringLiteral("options.txt"));
        Rig::write(a, QStringLiteral("options.txt"), setLine(Rig::read(a, QStringLiteral("options.txt")), "fov", "0.25"));
        f.service->afterExit(toFacts(a));
        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 1);
        const QByteArray copied = Rig::read(b, QStringLiteral("options.txt"));

        f.service->setInUse(b.id, true);
        const UndoOutcome refused = f.service->undo(f.service->batches().first().syncId);
        QCOMPARE(refused.restored, 0);
        QCOMPARE(refused.problems.size(), 1);
        QCOMPARE(Rig::read(b, QStringLiteral("options.txt")), copied);
        QVERIFY(f.service->batches().first().canUndo);

        // a copy leaves it alone as well, and says so
        const SyncOutcome copy = f.service->syncNow({ toFacts(a), toFacts(b) }, {});
        QCOMPARE(copy.problems.size(), 1);
        QVERIFY(copy.problems.first().contains(b.name));

        f.service->setInUse(b.id, false);
        QCOMPARE(f.service->undo(f.service->batches().first().syncId).restored, 1);
        QCOMPARE(Rig::read(b, QStringLiteral("options.txt")), bBefore);
    }

    void aNewInstanceWithTheNameOfADeletedOneStartsOver()
    {
        Fixture f;
        f.turnOn();
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));
        f.service->beforeLaunch(toFacts(a));
        f.service->beforeLaunch(toFacts(b));

        f.service->forget(b.id);
        // the new one's first start has written what the game thinks best, before anybody looked
        Rig::write(b, QStringLiteral("options.txt"), setLine(Rig::read(b, QStringLiteral("options.txt")), "fov", "0.0"));
        QVERIFY(f.service->beforeLaunch(toFacts(b)).ran);
        QCOMPARE(f.service->beforeLaunch(toFacts(a)).changed, 0);
        QCOMPARE(Testing::valueOf(Rig::read(a, QStringLiteral("options.txt")), QStringLiteral("fov")), QStringLiteral("0.5"));
    }

    void whatWasChosenForADeletedInstanceIsNotAboutANewOneOfItsName()
    {
        Fixture f;
        f.turnOn([](Options& o) {
            o.scope = QStringLiteral("chosen");
            o.chosen = { QStringLiteral("a"), QStringLiteral("b") };
            o.optOuts.insert(QStringLiteral("b"), Category::Chat);
        });
        // deleted, which can still be undone
        f.service->forget(QStringLiteral("b"));
        QVERIFY(f.service->options().takesPart(QStringLiteral("b")));
        f.service->made(QStringLiteral("b"));
        QCOMPARE(f.service->options().chosen, QStringList{ QStringLiteral("a") });
        QVERIFY(!f.service->options().optOuts.contains(QStringLiteral("b")));

        // the same for one that takes over the name
        f.turnOn([](Options& o) { o.chosen = { QStringLiteral("a"), QStringLiteral("gone") }; });
        f.service->renamed(QStringLiteral("c"), QStringLiteral("gone"), f.rig.dir.filePath(QStringLiteral("c")), f.rig.dir.filePath(QStringLiteral("gone")));
        QCOMPARE(f.service->options().chosen, QStringList{ QStringLiteral("a") });
    }

    void theInstanceToCopyFromStaysTheOneWhenItIsRenamed()
    {
        Fixture f;
        const Participant a = f.instance(QStringLiteral("a"), setLine(Testing::fixture(QStringLiteral("options-1.21.1.txt")), "fov", "0.25"));
        const Participant b = f.instance(QStringLiteral("b"));
        f.turnOn([&](Options& o) {
            o.rule = QStringLiteral("fixed");
            o.fixedSource = a.id;
            o.optOuts.insert(a.id, Category::Chat);
        });
        f.service->beforeLaunch(toFacts(a));

        const QString oldRoot = f.rig.dir.filePath(QStringLiteral("instances/a"));
        const QString newRoot = f.rig.dir.filePath(QStringLiteral("instances/a2"));
        QVERIFY(QDir().rename(oldRoot, newRoot));
        f.service->renamed(a.id, QStringLiteral("a2"), oldRoot, newRoot);
        QCOMPARE(f.service->options().fixedSource, QStringLiteral("a2"));
        QVERIFY(f.service->options().optOuts.contains(QStringLiteral("a2")));

        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 1);
        QCOMPARE(Testing::valueOf(Rig::read(b, QStringLiteral("options.txt")), QStringLiteral("fov")), QStringLiteral("0.25"));
    }

    void nothingIsCopiedFromAnInstanceThatIsGone()
    {
        Fixture f;
        const Participant a = f.instance(QStringLiteral("a"), setLine(Testing::fixture(QStringLiteral("options-1.21.1.txt")), "fov", "0.25"));
        const Participant b = f.instance(QStringLiteral("b"));
        f.turnOn([&](Options& o) {
            o.rule = QStringLiteral("fixed");
            o.fixedSource = a.id;
        });
        f.service->beforeLaunch(toFacts(a));
        f.service->setExists([&](const QString& id) { return id != a.id; });

        const QByteArray before = Rig::read(b, QStringLiteral("options.txt"));
        const HookReport launch = f.service->beforeLaunch(toFacts(b));
        QCOMPARE(launch.changed, 0);
        QCOMPARE(launch.lines.size(), 1);
        QVERIFY(launch.lines.first().warning);
        QCOMPARE(Rig::read(b, QStringLiteral("options.txt")), before);

        const Review review = f.service->check({ toFacts(b) });
        QVERIFY(review.sourceFailed);
        QVERIFY(review.groups.isEmpty());
    }

    // Its game writes what it thinks best, and nobody has picked that for all the others.
    void aNewInstanceWithTheNameOfTheOneToCopyFromIsNotCopiedFrom()
    {
        Fixture f;
        const QString file = QStringLiteral("options.txt");
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));
        f.turnOn([&](Options& o) {
            o.rule = QStringLiteral("fixed");
            o.fixedSource = a.id;
        });
        f.service->setExists([](const QString& id) { return id == QLatin1String("a") || id == QLatin1String("b"); });
        f.service->beforeLaunch(toFacts(a));
        f.service->beforeLaunch(toFacts(b));

        f.service->forget(a.id);
        // taken back, it is still the one
        QCOMPARE(f.service->options().fixedSource, a.id);
        f.service->made(a.id);
        Rig::write(a, file, setLine(Rig::read(a, file), "fov", "0.0"));
        QCOMPARE(f.service->afterExit(toFacts(a)).changed, 0);

        const QByteArray before = Rig::read(b, file);
        const HookReport launch = f.service->beforeLaunch(toFacts(b));
        QCOMPARE(launch.changed, 0);
        QCOMPARE(launch.lines.size(), 1);
        QVERIFY(launch.lines.first().warning);
        QCOMPARE(Rig::read(b, file), before);
        // the page asks for another one
        QVERIFY(!f.service->options().fixedSource.isEmpty());
        QVERIFY(f.service->check({ toFacts(a), toFacts(b) }).sourceFailed);

        // the new one can be picked like any other
        f.turnOn([&](Options& o) { o.fixedSource = a.id; });
        f.service->afterExit(toFacts(a));
        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 1);
        QCOMPARE(Testing::valueOf(Rig::read(b, file), QStringLiteral("fov")), QStringLiteral("0.0"));

        // the same for one that takes over the name
        f.turnOn([](Options& o) { o.fixedSource = QStringLiteral("gone"); });
        f.service->renamed(QStringLiteral("c"), QStringLiteral("gone"), f.rig.dir.filePath(QStringLiteral("c")), f.rig.dir.filePath(QStringLiteral("gone")));
        QCOMPARE(f.service->options().fixedSource, LostSource);
        // while the instance played last has the say, nothing is asked for
        f.turnOn([&](Options& o) {
            o.rule = QStringLiteral("lastPlayed");
            o.fixedSource = a.id;
        });
        f.service->made(a.id);
        QVERIFY(f.service->options().fixedSource.isEmpty());
    }

    void whatWasTurnedDownForADeletedInstanceIsNotAboutANewOneOfItsName()
    {
        Fixture f;
        f.turnOn();
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));
        f.service->beforeLaunch(toFacts(a));
        f.service->beforeLaunch(toFacts(b));
        Rig::write(a, QStringLiteral("options.txt"), setLine(Rig::read(a, QStringLiteral("options.txt")), "fov", "0.25"));
        f.service->afterExit(toFacts(a));
        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 1);
        QCOMPARE(f.service->undo(f.service->batches().first().syncId).restored, 1);

        // deleted and taken back: still turned down
        f.service->forget(b.id);
        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 0);
        f.service->forget(b.id);
        f.service->made(b.id);
        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 1);
    }

    // Values from before sync was switched off would come back in where the source has nothing to say.
    void aFirstCopyDoesNotMixInWhatWasSharedBefore()
    {
        Fixture f;
        f.turnOn();
        const QString file = QStringLiteral("options.txt");
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));
        f.service->beforeLaunch(toFacts(a));
        Rig::write(a, file, setLine(Rig::read(a, file), "fov", "0.25"));
        QCOMPARE(f.service->afterExit(toFacts(a)).changed, 1);

        QByteArray withoutFov;
        for (const QByteArray& line : Testing::splitKeepingEnds(Testing::fixture(QStringLiteral("options-1.21.1.txt")))) {
            if (!line.startsWith("fov:"))
                withoutFov += line;
        }
        const Participant c = f.instance(QStringLiteral("c"), withoutFov);
        f.turnOn([&](Options& o) { o.firstSource = c.id; });
        const QByteArray before = Rig::read(b, file);
        const SyncOutcome outcome = f.service->syncNow({ toFacts(b), toFacts(c) }, {});
        QVERIFY(outcome.firstDone);
        QVERIFY(outcome.problems.isEmpty());
        f.turnOn([](Options& o) { o.firstSource.clear(); });
        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 0);
        QCOMPARE(Rig::read(b, file), before);
    }

    // Off and on again, the values from before must not go over what was changed in between.
    void aKindSwitchedOnAgainStartsFromTheLastPlayedInstanceAndWaitsForALook()
    {
        Fixture f;
        f.turnOn();
        const QString file = QStringLiteral("options.txt");
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));
        f.service->beforeLaunch(toFacts(a));
        f.service->beforeLaunch(toFacts(b));
        Rig::write(a, file, setLine(Rig::read(a, file), "fov", "0.25"));
        QCOMPARE(f.service->afterExit(toFacts(a)).changed, 1);
        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 1);

        f.turnOn([](Options& o) { o.categories.setFlag(Category::Video, false); });
        Rig::write(a, file, setLine(Rig::read(a, file), "fov", "0.75"));
        QCOMPARE(f.service->afterExit(toFacts(a)).changed, 0);

        f.service->switchOn(Category::Video, toFacts(a));
        QVERIFY(f.service->options().categories.testFlag(Category::Video));
        QCOMPARE(f.service->options().unseen, Categories(Category::Video));
        // nothing goes back in a, and b waits for the list
        QCOMPARE(f.service->beforeLaunch(toFacts(a)).changed, 0);
        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 0);
        QCOMPARE(Testing::valueOf(Rig::read(a, file), QStringLiteral("fov")), QStringLiteral("0.75"));

        // Collected all the same.
        Rig::write(a, file, setLine(Rig::read(a, file), "fov", "0.5"));
        QCOMPARE(f.service->afterExit(toFacts(a)).changed, 1);

        const QList<Facts> all = { toFacts(a), toFacts(b) };
        const Review review = f.service->check(all);
        QCOMPARE(review.seen, Categories(Category::Video));
        QCOMPARE(review.groups.size(), 1);
        QCOMPARE(review.groups.first().instance.id, b.id);
        QCOMPARE(review.groups.first().changes.size(), 1);

        const SyncOutcome outcome = f.service->syncNow(all, {});
        QCOMPARE(outcome.seen, Categories(Category::Video));
        QCOMPARE(outcome.changes, 1);
        QCOMPARE(Testing::valueOf(Rig::read(b, file), QStringLiteral("fov")), QStringLiteral("0.5"));
    }

    // Its next launch would write what was never in the list.
    void aKindSwitchedOnWaitsForAnInstanceThatIsRunning()
    {
        Fixture f;
        f.turnOn([](Options& o) { o.categories.setFlag(Category::Video, false); });
        const QString file = QStringLiteral("options.txt");
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));
        f.service->beforeLaunch(toFacts(a));
        f.service->beforeLaunch(toFacts(b));
        Rig::write(a, file, setLine(Rig::read(a, file), "fov", "0.25"));
        f.service->switchOn(Category::Video, toFacts(a));

        Facts running = toFacts(b);
        running.busy = true;
        const Review withoutB = f.service->check({ toFacts(a), running });
        QVERIFY(withoutB.groups.isEmpty());
        QCOMPARE(withoutB.seen, Categories());
        QCOMPARE(f.service->syncNow({ toFacts(a), running }, {}).seen, Categories());

        // the same while its pack is being updated
        const QList<Facts> all = { toFacts(a), toFacts(b) };
        f.service->setInUse(b.id, true);
        QCOMPARE(f.service->check(all).seen, Categories());
        QCOMPARE(f.service->syncNow(all, {}).seen, Categories());
        f.service->setInUse(b.id, false);
        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 0);

        const Review whole = f.service->check(all);
        QCOMPARE(whole.groups.size(), 1);
        QCOMPARE(whole.seen, Categories(Category::Video));

        // the one instance everything comes from is not one that gets anything
        f.turnOn([&](Options& o) {
            o.rule = QStringLiteral("fixed");
            o.fixedSource = a.id;
        });
        Facts source = toFacts(a);
        source.busy = true;
        QCOMPARE(f.service->check({ source, toFacts(b) }).seen, Categories(Category::Video));
    }

    // One instance nobody can read right now is no reason to give up on the others.
    void aFirstLookTellsTheSourceFromAnotherInstanceThatCannotBeRead()
    {
        Fixture f;
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));
        const Participant locked = f.rig.instance(QStringLiteral("locked"), QStringLiteral("1.21.1"));
        QVERIFY(QDir().mkpath(Rig::path(locked, QStringLiteral("options.txt"))));
        const QList<Facts> all = { toFacts(a), toFacts(b), toFacts(locked) };

        f.turnOn([&](Options& o) { o.firstSource = a.id; });
        const Review review = f.service->check(all);
        QVERIFY(!review.sourceFailed);
        QCOMPARE(review.unseen, QStringList{ locked.id });
        QCOMPARE(review.problems.size(), 1);

        f.turnOn([&](Options& o) { o.firstSource = locked.id; });
        QVERIFY(f.service->check(all).sourceFailed);
    }

    void whatThePlayerChangedIsCollectedBeforeAnUpdateOfThePack()
    {
        Fixture f;
        f.turnOn();
        const QString file = QStringLiteral("options.txt");
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));
        f.service->beforeLaunch(toFacts(a));
        f.service->beforeLaunch(toFacts(b));
        Rig::write(a, file, setLine(Rig::read(a, file), "fov", "0.25"));

        f.service->beforeUpdate(toFacts(a));
        QVERIFY(f.service->inUse(a.id));
        f.service->afterUpdate(toFacts(a), true);
        QVERIFY(!f.service->inUse(a.id));

        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 1);
        QCOMPARE(Testing::valueOf(Rig::read(b, file), QStringLiteral("fov")), QStringLiteral("0.25"));
        QCOMPARE(f.service->beforeLaunch(toFacts(a)).changed, 0);
    }

    void aSettingStaysWhereItIsWhenTheInstanceSitsOut()
    {
        Fixture f;
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));
        f.turnOn([&](Options& o) {
            o.scope = QStringLiteral("chosen");
            o.chosen = { a.id };
        });
        f.service->beforeLaunch(toFacts(a));
        Rig::write(a, QStringLiteral("options.txt"), setLine(Rig::read(a, QStringLiteral("options.txt")), "fov", "0.25"));
        f.service->afterExit(toFacts(a));

        const QByteArray bBefore = Rig::read(b, QStringLiteral("options.txt"));
        const HookReport launch = f.service->beforeLaunch(toFacts(b));
        QVERIFY(!launch.ran);
        QCOMPARE(Rig::read(b, QStringLiteral("options.txt")), bBefore);
        QVERIFY(!QDir(backupRootOfInstance(f.rig, b)).exists());

        // leaving the game it sat out makes the engine forget it, without writing any game file
        const HookReport exit = f.service->afterExit(toFacts(b));
        QVERIFY(exit.ran);
        QCOMPARE(Rig::read(b, QStringLiteral("options.txt")), bBefore);
    }

    void leavingOneInstanceOutLeavesTheOthersIn()
    {
        const QStringList everybody = { QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c") };
        Options options;
        // chosen once, and back to all of them since
        options.chosen = { QStringLiteral("a") };
        options.leaveOut(QStringLiteral("a"), everybody);
        QVERIFY(!options.takesPart(QStringLiteral("a")));
        QVERIFY(options.takesPart(QStringLiteral("b")));
        QVERIFY(options.takesPart(QStringLiteral("c")));
        // from a list that is in use, only the one goes
        options.leaveOut(QStringLiteral("b"), everybody);
        QCOMPARE(options.chosen, QStringList{ QStringLiteral("c") });
    }

    void theInstanceToCopyFromGivesAlsoWhenItIsLeftOutItself()
    {
        Fixture f;
        const QString file = QStringLiteral("options.txt");
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));
        const Participant c = f.instance(QStringLiteral("c"));
        f.turnOn([&](Options& o) {
            o.scope = QStringLiteral("chosen");
            o.chosen = { b.id };
            o.rule = QStringLiteral("fixed");
            o.fixedSource = a.id;
        });
        const QList<Facts> all = { toFacts(a), toFacts(b), toFacts(c) };
        const auto fov = [&](const Participant& p) { return Testing::valueOf(Rig::read(p, file), QStringLiteral("fov")); };
        f.service->beforeLaunch(toFacts(a));
        f.service->beforeLaunch(toFacts(b));

        // changed in a session
        Rig::write(a, file, setLine(Rig::read(a, file), "fov", "0.25"));
        QCOMPARE(f.service->afterExit(toFacts(a)).changed, 1);
        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 1);
        QCOMPARE(fov(b), QStringLiteral("0.25"));

        // in one nobody collected, found at its next launch
        Rig::write(a, file, setLine(Rig::read(a, file), "fov", "0.75"));
        QCOMPARE(f.service->beforeLaunch(toFacts(a)).changed, 0);
        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 1);
        QCOMPARE(fov(b), QStringLiteral("0.75"));

        // the page finds what a copy would bring
        Rig::write(a, file, setLine(Rig::read(a, file), "fov", "0.1"));
        const Review review = f.service->check(all);
        QCOMPARE(review.groups.size(), 1);
        QCOMPARE(review.groups.first().instance.id, b.id);
        QCOMPARE(f.service->syncNow(all, {}).changes, 1);
        QCOMPARE(fov(b), QStringLiteral("0.1"));

        // after an update has replaced its files it keeps what it has, as it is left out
        Rig::write(a, file, setLine(Rig::read(a, file), "fov", "0.5"));
        f.service->filesReplaced(toFacts(a));
        QVERIFY(f.service->check(all).groups.isEmpty());
        QCOMPARE(f.service->beforeLaunch(toFacts(a)).changed, 0);
        QCOMPARE(fov(a), QStringLiteral("0.5"));
        QCOMPARE(fov(c), QStringLiteral("0.5"));
    }

    void aKindOfSettingCanBeLeftOutPerInstance()
    {
        Fixture f;
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));
        f.turnOn([&](Options& o) { o.optOuts.insert(b.id, Category::Video); });
        f.service->beforeLaunch(toFacts(a));
        f.service->beforeLaunch(toFacts(b));
        QByteArray played = Rig::read(a, QStringLiteral("options.txt"));
        played = setLine(played, "fov", "0.25");                          // video
        played = setLine(played, "key_key.jump", "key.keyboard.left.shift");  // controls
        Rig::write(a, QStringLiteral("options.txt"), played);
        f.service->afterExit(toFacts(a));

        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 1);
        const QByteArray after = Rig::read(b, QStringLiteral("options.txt"));
        QCOMPARE(Testing::valueOf(after, QStringLiteral("key_key.jump")), QStringLiteral("key.keyboard.left.shift"));
        QCOMPARE(Testing::valueOf(after, QStringLiteral("fov")), QStringLiteral("0.5"));
    }

    void copyingOnRequestOnly_leavesLaunchesAlone()
    {
        Fixture f;
        f.turnOn([](Options& o) { o.automatic = false; });
        const Participant a = f.instance(QStringLiteral("a"));
        const QByteArray before = Rig::read(a, QStringLiteral("options.txt"));
        QVERIFY(!f.service->beforeLaunch(toFacts(a)).ran);
        QVERIFY(!f.service->afterExit(toFacts(a)).ran);
        QCOMPARE(Rig::read(a, QStringLiteral("options.txt")), before);
        QVERIFY(!QDir(f.rig.dir.filePath(QStringLiteral("sync"))).exists());
    }

    void aFailureIsReportedAndNeverThrown()
    {
        Rig rig;
        // the data folder is a file, so nothing can be stored
        const QString blocker = rig.dir.filePath(QStringLiteral("sync"));
        QVERIFY(writeFile(blocker, "in the way"));
        INISettingsObject settings(rig.dir.filePath(QStringLiteral("prismlauncher.cfg")));
        Service service(&settings, blocker);
        Options options;
        options.enabled = true;
        service.setOptions(options);

        Participant a = rig.instance(QStringLiteral("a"), QStringLiteral("1.21.1"));
        Rig::write(a, QStringLiteral("options.txt"), Testing::fixture(QStringLiteral("options-1.21.1.txt")));
        const QByteArray before = Rig::read(a, QStringLiteral("options.txt"));

        HookReport launch;
        HookReport exit;
        QVERIFY_THROWS_NO_EXCEPTION(launch = service.beforeLaunch(toFacts(a)));
        QVERIFY_THROWS_NO_EXCEPTION(exit = service.afterExit(toFacts(a)));
        QVERIFY(launch.ran);
        QVERIFY(!launch.lines.isEmpty());
        QVERIFY(launch.lines.first().warning);
        QCOMPARE(Rig::read(a, QStringLiteral("options.txt")), before);
    }

    void aGameFileThatCannotBeReadIsReported()
    {
        Fixture f;
        f.turnOn();
        Participant a = f.rig.instance(QStringLiteral("a"), QStringLiteral("1.21.1"));
        // options.txt is a folder: there is no way to read it, and no way to write over it
        QVERIFY(QDir().mkpath(Rig::path(a, QStringLiteral("options.txt"))));
        HookReport launch;
        QVERIFY_THROWS_NO_EXCEPTION(launch = f.service->beforeLaunch(toFacts(a)));
        QVERIFY(QDir(Rig::path(a, QStringLiteral("options.txt"))).exists());
    }

    void aLaunchDuringACopyFromTheSettingsPageIsSkippedNotBlocked()
    {
        Fixture f;
        f.turnOn();
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));
        f.service->beforeLaunch(toFacts(a));
        f.service->beforeLaunch(toFacts(b));

        // the copy holds the engine while it reports progress; a launch at that moment must come straight back
        HookReport during;
        bool called = false;
        f.service->syncNow({ toFacts(a), toFacts(b) }, {}, [&](double) {
            called = true;
            during = f.service->beforeLaunch(toFacts(a));
        });
        QVERIFY(called);
        QVERIFY(!during.ran);
        QCOMPARE(during.lines.size(), 1);
        QVERIFY(during.lines.first().warning);
    }

    // A server that is kept private stays in the one list it is in, also when the shared copy already had it.
    void aServerKeptPrivateIsNotSharedBetweenInstances()
    {
        Fixture f;
        f.turnOn();
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));
        const QString serversA = Rig::path(a, QStringLiteral("servers.dat"));
        const QString serversB = Rig::path(b, QStringLiteral("servers.dat"));
        QCOMPARE(ServersDat::mergeAppend(serversA, { { QStringLiteral("First"), QStringLiteral("play.example.org") } }), 1);
        QCOMPARE(ServersDat::mergeAppend(serversB, { { QStringLiteral("Mine"), QStringLiteral("mine.example.org") } }), 1);

        // The launcher's own list is kept in the folder the process works in.
        const QString oldFolder = QDir::currentPath();
        QVERIFY(QDir::setCurrent(f.rig.dir.path()));
        PrivateServers::Store& kept = PrivateServers::Store::get();
        const auto putBack = qScopeGuard([&] {
            kept.set(QStringLiteral("home.example.org"), false);
            kept.set(QStringLiteral("late.example.org"), false);
            QDir::setCurrent(oldFolder);
        });
        QVERIFY(kept.set(QStringLiteral("home.example.org"), true));

        f.service->beforeLaunch(toFacts(a));
        f.service->beforeLaunch(toFacts(b));
        QCOMPARE(ServersDat::mergeAppend(serversA, { { QStringLiteral("Home"), QStringLiteral("home.example.org") },
                                                     { QStringLiteral("Late"), QStringLiteral("late.example.org") },
                                                     { QStringLiteral("Third"), QStringLiteral("third.example.org") } }),
                 3);
        f.service->afterExit(toFacts(a));
        // Made private after the list was already shared.
        QVERIFY(kept.set(QStringLiteral("late.example.org"), true));
        f.service->beforeLaunch(toFacts(b));

        const auto addresses = [](const QString& file) {
            QStringList out;
            for (const ServersDat::Entry& entry : ServersDat::read(file))
                out.append(entry.address);
            return out;
        };
        QCOMPARE(addresses(serversB), (QStringList{ QStringLiteral("mine.example.org"), QStringLiteral("play.example.org"),
                                                    QStringLiteral("third.example.org") }));
        // Nothing went out of the instance they are in.
        QCOMPARE(addresses(serversA).size(), 4);
    }

    void serverListsAreMergedWithoutLosingAnything()
    {
        Fixture f;
        f.turnOn();
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));
        const QString serversA = Rig::path(a, QStringLiteral("servers.dat"));
        const QString serversB = Rig::path(b, QStringLiteral("servers.dat"));
        QCOMPARE(ServersDat::mergeAppend(serversA, { { QStringLiteral("Home"), QStringLiteral("play.example.org") } }), 1);
        QCOMPARE(ServersDat::mergeAppend(serversB, { { QStringLiteral("Mine"), QStringLiteral("mine.example.org") } }), 1);

        f.service->beforeLaunch(toFacts(a));
        f.service->beforeLaunch(toFacts(b));
        // a gains a server while it is played
        QCOMPARE(ServersDat::mergeAppend(serversA, { { QStringLiteral("Third"), QStringLiteral("third.example.org") } }), 1);
        f.service->afterExit(toFacts(a));

        const QByteArray bBefore = Testing::readFile(serversB);
        const HookReport launch = f.service->beforeLaunch(toFacts(b));
        QVERIFY(launch.changed >= 1);
        const QList<ServersDat::Entry> servers = ServersDat::read(serversB);
        QStringList addresses;
        for (const ServersDat::Entry& entry : servers)
            addresses.append(entry.address);
        // what b had stays first, and what it lacked is added after it
        QCOMPARE(addresses.first(), QStringLiteral("mine.example.org"));
        QVERIFY(addresses.contains(QStringLiteral("play.example.org")));
        QVERIFY(addresses.contains(QStringLiteral("third.example.org")));
        QCOMPARE(addresses.size(), 3);

        // and undo gives the original file back
        const UndoOutcome undone = f.service->undo(f.service->batches().first().syncId);
        QCOMPARE(undone.restored, 1);
        QCOMPARE(Testing::readFile(serversB), bBefore);
    }

    void firstCopy_isLookedAtBeforeAnythingIsWritten()
    {
        Fixture f;
        const Participant a = f.instance(QStringLiteral("a"));
        QByteArray source = Rig::read(a, QStringLiteral("options.txt"));
        source = setLine(source, "fov", "0.25");
        source = setLine(source, "renderDistance", "20");
        source = setLine(source, "key_key.jump", "key.keyboard.left.shift");
        Rig::write(a, QStringLiteral("options.txt"), source);
        const Participant b = f.instance(QStringLiteral("b"));
        const Participant c = f.instance(QStringLiteral("c"));
        const QList<Facts> all = { toFacts(a), toFacts(b), toFacts(c) };
        const QByteArray bBefore = Rig::read(b, QStringLiteral("options.txt"));
        const QByteArray cBefore = Rig::read(c, QStringLiteral("options.txt"));

        f.turnOn([&](Options& o) { o.firstSource = a.id; });

        // nothing happens by itself while the first copy waits
        QVERIFY(!f.service->beforeLaunch(toFacts(b)).ran);

        const Review review = f.service->check(all);
        QVERIFY(review.first);
        QCOMPARE(review.groups.size(), 2);
        for (const ReviewGroup& group : review.groups) {
            QCOMPARE(group.changes.size(), 3);
            QVERIFY(group.instance.id != a.id);
        }
        // looking wrote no game file and left no shared values behind
        QCOMPARE(Rig::read(b, QStringLiteral("options.txt")), bBefore);
        QCOMPARE(Rig::read(c, QStringLiteral("options.txt")), cBefore);
        QVERIFY(!QFile::exists(f.rig.dir.filePath(QStringLiteral("sync/settings-sync.json"))));

        // copy all of it except one change in b, then look at what was written
        const Change jump = [&] {
            for (const ReviewGroup& group : review.groups) {
                for (const Change& change : group.changes) {
                    if (change.key == QLatin1String("key_key.jump"))
                        return change;
                }
            }
            return Change();
        }();
        const QString skipId = Service::changeId(b.id, jump);
        QList<double> progress;
        const SyncOutcome outcome = f.service->syncNow(all, { skipId }, [&](double done) { progress.append(done); });
        QVERIFY(outcome.problems.isEmpty());
        QVERIFY(outcome.firstDone);
        QCOMPARE(outcome.instances, 2);
        QCOMPARE(outcome.changes, 5);
        QVERIFY(!progress.isEmpty());
        QCOMPARE(progress.last(), 1.0);

        const QByteArray bAfter = Rig::read(b, QStringLiteral("options.txt"));
        QCOMPARE(Testing::changedKeys(bBefore, bAfter), QStringList({ QStringLiteral("fov"), QStringLiteral("renderDistance") }));
        const QByteArray cAfter = Rig::read(c, QStringLiteral("options.txt"));
        QCOMPARE(Testing::changedKeys(cBefore, cAfter), QStringList({ QStringLiteral("fov"), QStringLiteral("renderDistance"), QStringLiteral("key_key.jump") }));

        // the first copy is over; the declined change is still declined at the next launch of b
        Options options = f.service->options();
        options.firstSource.clear();
        f.service->setOptions(options);
        QCOMPARE(f.service->beforeLaunch(toFacts(b)).changed, 0);
        QCOMPARE(Rig::read(b, QStringLiteral("options.txt")), bAfter);
        // and a review shows it again, as declined
        const Review again = f.service->check(all);
        QCOMPARE(again.groups.size(), 1);
        QVERIFY(again.held.contains(skipId));

        // undo of the whole copy: both instances are the bytes they were
        const QList<Batch> batches = f.service->batches();
        QVERIFY(batches.first().first);
        QCOMPARE(batches.first().instances, 2);
        const UndoOutcome undone = f.service->undo(batches.first().syncId);
        QCOMPARE(undone.restored, 2);
        QVERIFY(undone.problems.isEmpty());
        QCOMPARE(Rig::read(b, QStringLiteral("options.txt")), bBefore);
        QCOMPARE(Rig::read(c, QStringLiteral("options.txt")), cBefore);
        QVERIFY(f.service->batches().first().undone);
        // the launch that follows does not bring the values back
        QCOMPARE(f.service->beforeLaunch(toFacts(c)).changed, 0);
        QCOMPARE(Rig::read(c, QStringLiteral("options.txt")), cBefore);
    }

    void options_surviveARestart()
    {
        Rig rig;
        const QString cfg = rig.dir.filePath(QStringLiteral("prismlauncher.cfg"));
        Options chosen;
        chosen.enabled = true;
        chosen.categories = Category::Controls | Category::ResourcePacks;
        chosen.scope = QStringLiteral("chosen");
        chosen.chosen = { QStringLiteral("plain"), QStringLiteral("odd, name=1%"), QStringLiteral("Ünïcode folder") };
        chosen.rule = QStringLiteral("fixed");
        chosen.fixedSource = QStringLiteral("odd, name=1%");
        chosen.firstSource = QStringLiteral("plain");
        chosen.automatic = false;
        chosen.optOuts.insert(QStringLiteral("odd, name=1%"), Category::Video | Category::Audio);
        {
            INISettingsObject settings(cfg);
            Service service(&settings, rig.dir.filePath(QStringLiteral("sync")));
            QCOMPARE(service.options().enabled, false);
            QCOMPARE(service.options().categories, defaultCategories());
            QSignalSpy spy(&service, &Service::optionsChanged);
            service.setOptions(chosen);
            QCOMPARE(spy.count(), 1);
            service.setOptions(chosen);
            QCOMPARE(spy.count(), 1);
        }
        INISettingsObject settings(cfg);
        Service service(&settings, rig.dir.filePath(QStringLiteral("sync")));
        QCOMPARE(service.options(), chosen);
        QVERIFY(service.options().takesPart(QStringLiteral("Ünïcode folder")));
        QVERIFY(!service.options().takesPart(QStringLiteral("other")));
    }

    void historyAndDeclinesSurviveARestart()
    {
        Rig rig;
        const QString cfg = rig.dir.filePath(QStringLiteral("prismlauncher.cfg"));
        const QString data = rig.dir.filePath(QStringLiteral("sync"));
        Participant a = rig.instance(QStringLiteral("a"), QStringLiteral("1.21.1"));
        Participant b = rig.instance(QStringLiteral("b"), QStringLiteral("1.21.1"));
        Rig::write(a, QStringLiteral("options.txt"), Testing::fixture(QStringLiteral("options-1.21.1.txt")));
        Rig::write(b, QStringLiteral("options.txt"), Testing::fixture(QStringLiteral("options-1.21.1.txt")));
        QString syncId;
        {
            INISettingsObject settings(cfg);
            Service service(&settings, data);
            Options options;
            options.enabled = true;
            service.setOptions(options);
            service.beforeLaunch(toFacts(a));
            service.beforeLaunch(toFacts(b));
            Rig::write(a, QStringLiteral("options.txt"), setLine(Rig::read(a, QStringLiteral("options.txt")), "fov", "0.25"));
            service.afterExit(toFacts(a));
            QCOMPARE(service.beforeLaunch(toFacts(b)).changed, 1);
            syncId = service.batches().first().syncId;
            QVERIFY(service.undo(syncId).restored == 1);
        }
        INISettingsObject settings(cfg);
        Service service(&settings, data);
        const QList<Batch> batches = service.batches();
        QCOMPARE(batches.size(), 1);
        QCOMPARE(batches.first().syncId, syncId);
        QVERIFY(batches.first().undone);
        QVERIFY(batches.first().automatic);
        // the undone value is still held back after a restart
        QCOMPARE(service.beforeLaunch(toFacts(b)).changed, 0);
    }

    // ---- the launch step itself, inside the launcher's launch task ------------------------

    void step_copiesBeforeTheGameStartsAndCollectsAfterItExits()
    {
        Fixture f;
        f.turnOn();
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));
        const QString file = QStringLiteral("options.txt");
        // one session each in which nothing is changed: sync only learns what they look like
        QVERIFY(launch(f.service.get(), a).succeeded);
        QVERIFY(launch(f.service.get(), b).succeeded);
        QCOMPARE(Rig::read(b, file), Testing::fixture(QStringLiteral("options-1.21.1.txt")));

        // the player changes the field of view while a runs
        const Launched first = launch(f.service.get(), a, [&] { return Rig::write(a, file, setLine(Rig::read(a, file), "fov", "0.25")); });
        QVERIFY(first.succeeded);
        QVERIFY(mentionsSync(first.log));

        // b then starts with that value already in its file, and with the old file in its own backups
        const QByteArray bBefore = Rig::read(b, file);
        QByteArray seenByTheGame;
        bool inUse = false;
        const Launched second = launch(f.service.get(), b, [&] {
            seenByTheGame = Rig::read(b, file);
            inUse = f.service->inUse(b.id);
            return true;
        });
        QVERIFY(second.succeeded);
        QVERIFY(inUse);
        QVERIFY(!f.service->inUse(b.id));
        QCOMPARE(Testing::valueOf(seenByTheGame, QStringLiteral("fov")), QStringLiteral("0.25"));
        QCOMPARE(Testing::changedKeys(bBefore, seenByTheGame), QStringList({ QStringLiteral("fov") }));
        QVERIFY(mentionsSync(second.log));
        QCOMPARE(backupFolders(f.rig, b).size(), 1);
        QVERIFY(backupFolders(f.rig, a).isEmpty());
    }

    void step_collectsWhatACrashedGameSaved()
    {
        Fixture f;
        f.turnOn();
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));
        const QString file = QStringLiteral("options.txt");
        QVERIFY(launch(f.service.get(), a).succeeded);
        QVERIFY(launch(f.service.get(), b).succeeded);

        const Launched crashed = launch(f.service.get(), a, [&] {
            Rig::write(a, file, setLine(Rig::read(a, file), "fov", "0.25"));
            return false;
        });
        // the launch fails for the game's reason, not for anything sync did
        QVERIFY(!crashed.succeeded);
        QCOMPARE(crashed.error, QStringLiteral("The game crashed"));

        QVERIFY(launch(f.service.get(), b).succeeded);
        QCOMPARE(Testing::valueOf(Rig::read(b, file), QStringLiteral("fov")), QStringLiteral("0.25"));
    }

    void step_doesNothingWhileSyncIsOffOrTheInstanceSitsOut()
    {
        Fixture f;
        const Participant a = f.instance(QStringLiteral("a"));
        const Participant b = f.instance(QStringLiteral("b"));
        const QString file = QStringLiteral("options.txt");
        const QByteArray before = Rig::read(b, file);

        bool played = false;
        const Launched off = launch(f.service.get(), a, [&] {
            played = true;
            return Rig::write(a, file, setLine(Rig::read(a, file), "fov", "0.25"));
        });
        QVERIFY(off.succeeded);
        QVERIFY(played);
        QVERIFY(off.log.isEmpty());
        QVERIFY(!QDir(f.rig.dir.filePath(QStringLiteral("sync"))).exists());

        // on, but only for a: b is launched and left exactly as it is
        f.turnOn([&](Options& o) {
            o.scope = QStringLiteral("chosen");
            o.chosen = { a.id };
        });
        QVERIFY(launch(f.service.get(), a).succeeded);
        QVERIFY(launch(f.service.get(), a, [&] { return Rig::write(a, file, setLine(Rig::read(a, file), "fov", "0.75")); }).succeeded);
        const Launched out = launch(f.service.get(), b);
        QVERIFY(out.succeeded);
        QVERIFY(out.log.isEmpty());
        QCOMPARE(Rig::read(b, file), before);
        QVERIFY(!QDir(backupRootOfInstance(f.rig, b)).exists());
    }

    void step_letsTheGameStartWhenSyncCannotWork()
    {
        Rig rig;
        // the data folder is a file, so nothing can be stored
        const QString blocker = rig.dir.filePath(QStringLiteral("sync"));
        QVERIFY(writeFile(blocker, "in the way"));
        INISettingsObject settings(rig.dir.filePath(QStringLiteral("prismlauncher.cfg")));
        Service service(&settings, blocker);
        Options options;
        options.enabled = true;
        service.setOptions(options);
        Participant a = rig.instance(QStringLiteral("a"), QStringLiteral("1.21.1"));
        Rig::write(a, QStringLiteral("options.txt"), Testing::fixture(QStringLiteral("options-1.21.1.txt")));
        const QByteArray before = Rig::read(a, QStringLiteral("options.txt"));

        bool played = false;
        const Launched result = launch(&service, a, [&] {
            played = true;
            return true;
        });
        QVERIFY(result.succeeded);
        QVERIFY(played);
        QVERIFY(mentionsSync(result.log));
        QCOMPARE(Rig::read(a, QStringLiteral("options.txt")), before);

        // an instance with no game folder to speak of is launched all the same
        Participant nowhere;
        nowhere.id = QStringLiteral("nowhere");
        QVERIFY(launch(&service, nowhere).succeeded);
    }
};

PORTAL_TEST_MAIN(SyncLaunchTest)
#include "SyncLaunch_test.moc"
