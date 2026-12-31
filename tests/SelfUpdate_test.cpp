// SPDX-License-Identifier: GPL-3.0-only
// The launcher's own updates (updater/SelfUpdate): the flow against a port that stands in for the
// engine and for starting programs, the shared settings in the registry, and the stand-in engine
// itself against a feed of fake releases. Nothing here touches the real install, the real data
// folder or HKCU\Software\PortalLauncher\Update.
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>
#include <QUuid>

#include "updater/SelfUpdate.h"
#include "updater/SelfUpdateLab.h"
#include "updater/SelfUpdatePort.h"
#include "updater/UpdateSettings.h"
#include "updater/WhatsNew.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

using namespace SelfUpdate;

namespace {

// Everything the flow asks the world for, kept so a test can answer it when it likes.
class FakePort : public Port {
   public:
    void releases(bool beta, std::function<void(const QList<Release>&, const QString&)> done) override
    {
        asked++;
        askedBeta = beta;
        pendingCheck = std::move(done);
    }
    void stage(const Release& release,
               const QString& staging,
               bool background,
               std::function<void(const Progress&)> progress,
               std::function<void(const QString&, bool)> done) override
    {
        stages++;
        stagedVersion = release.version;
        stagingDir = staging;
        stagedInBackground = background;
        QDir().mkpath(staging);
        pendingProgress = std::move(progress);
        pendingStage = std::move(done);
    }
    void stop() override { stops++; }
    bool start(const QString& program, const QStringList& args) override
    {
        started.append(QStringList{ program } + args);
        return startWorks;
    }
    bool exists(const QString& path) const override { return present.contains(path); }
    void discard(const QString& path) override
    {
        discarded.append(path);
        QDir(path).removeRecursively();
    }
    void quit() override { quits++; }
    bool closeWaits() const override { return busy; }
    qint64 now() const override { return clock; }
    QString startup() const override { return startState; }
    QString language() const override { return lang; }
    int applyExit(qint64 launcherPid, const QString& to, qint64 handedAt) const override
    {
        exitAsked = QStringLiteral("%1 %2 %3").arg(launcherPid).arg(to).arg(handedAt);
        return launcherPid == exitFor ? exitCode : -1;
    }
    bool sessionEnding() const override { return ending; }
    bool installerOpen() const override { return installerRuns; }

    // Answers the check that is waiting.
    void answer(const QList<Release>& list, const QString& error = QString())
    {
        QVERIFY(pendingCheck);
        auto done = std::move(pendingCheck);
        pendingCheck = nullptr;
        done(list, error);
    }
    void finishStage(const QString& error = QString(), bool stopped = false)
    {
        QVERIFY(pendingStage);
        auto done = std::move(pendingStage);
        pendingStage = nullptr;
        pendingProgress = nullptr;
        done(error, stopped);
    }

    int asked = 0;
    bool askedBeta = false;
    int stages = 0;
    int stops = 0;
    int quits = 0;
    bool startWorks = true;
    bool stagedInBackground = false;
    QString stagedVersion;
    QString stagingDir;
    QList<QStringList> started;
    QStringList discarded;
    QSet<QString> present;
    qint64 clock = 1'800'000'000;
    // This start as StartupGuard keeps it; empty is no note, which counts as open.
    QString startState;
    QString lang;
    qint64 exitFor = 4242;
    int exitCode = -1;
    mutable QString exitAsked;
    bool ending = false;
    bool installerRuns = false;
    // A download runs: closing Portal asks first.
    bool busy = false;
    std::function<void(const QList<Release>&, const QString&)> pendingCheck;
    std::function<void(const Progress&)> pendingProgress;
    std::function<void(const QString&, bool)> pendingStage;
};

Release release(const QString& version, bool prerelease = false)
{
    return Release{ version,
                    QStringLiteral("2026-12-20T12:00:00Z"),
                    QStringLiteral("## Portal %1\n\nFaster updates, and a calmer bell.\n\n- one\n- two").arg(version),
                    QString(),
                    QString(),
                    prerelease };
}

// One install in a folder of its own: where PortalUpdate.exe, the installer and the old updater would
// be, and where staged versions and the cache go.
struct World {
    QTemporaryDir dir;
    MemoryUpdateSettings settings;
    FakePort port;
    Places places;

    explicit World(bool helper = true, bool oldUpdater = true)
    {
        places.running = QStringLiteral("2.1.0");
        places.installDir = dir.filePath(QStringLiteral("install"));
        places.dataDir = dir.filePath(QStringLiteral("data"));
        places.helper = dir.filePath(QStringLiteral("install/PortalUpdate.exe"));
        places.installer = dir.filePath(QStringLiteral("install/PortalLauncherInstaller.exe"));
        places.prismUpdater = dir.filePath(QStringLiteral("install/portallauncher_updater.exe"));
        places.stagingRoot = dir.filePath(QStringLiteral("install/.portal-update"));
        places.cacheFile = dir.filePath(QStringLiteral("data/portallauncher_update.cfg"));
        places.notesBase = QStringLiteral("https://github.com/Portal-Launcher/PortalLauncher/releases/tag/");
        places.pid = 4242;
        places.startDelayMs = 0;
        places.installerLookMs = 10;
        QDir().mkpath(places.installDir);
        QDir().mkpath(places.dataDir);
        port.present.insert(places.installer);
        if (helper)
            port.present.insert(places.helper);
        if (oldUpdater)
            port.present.insert(places.prismUpdater);
    }
};

// Hands 2.2.1 to PortalUpdate.exe at close; the start after it is still 2.1.0.
void handOverAtClose(World& w)
{
    Flow flow(&w.settings, &w.port, w.places);
    flow.begin();
    flow.check(false);
    w.port.answer({ release(QStringLiteral("2.2.1")) });
    w.port.finishStage();
    flow.closing();
    QCOMPARE(w.port.started.size(), 1);
}

}  // namespace

class SelfUpdateTest : public QObject {
    Q_OBJECT

   private slots:
    void versions_data()
    {
        QTest::addColumn<QString>("a");
        QTest::addColumn<QString>("b");
        QTest::addColumn<bool>("newer");
        QTest::newRow("patch") << "2.2.1" << "2.2.0" << true;
        QTest::newRow("older") << "2.1.9" << "2.2.0" << false;
        QTest::newRow("same") << "2.2.0" << "2.2.0" << false;
        QTest::newRow("v prefix") << "v2.3.0" << "2.2.0" << true;
        QTest::newRow("trailing zero is the same") << "2.2" << "2.2.0" << false;
        QTest::newRow("release after its beta") << "2.2.0" << "2.2.0-beta2" << true;
        QTest::newRow("beta before its release") << "2.2.0-beta2" << "2.2.0" << false;
        QTest::newRow("beta after beta") << "2.2.0-beta10" << "2.2.0-beta9" << true;
        QTest::newRow("words are never newer") << "latest" << "2.2.0" << false;
        QTest::newRow("empty") << "" << "2.2.0" << false;
    }
    void versions()
    {
        QFETCH(QString, a);
        QFETCH(QString, b);
        QFETCH(bool, newer);
        QCOMPARE(SelfUpdate::newer(a, b), newer);
    }

    void summaryIsTheFirstParagraph()
    {
        QCOMPARE(summaryOf(QStringLiteral("## Portal 2.2.1\n\nUpdates fetch **only** what changed. See [the notes](https://x).\n\nMore.")),
                 QStringLiteral("Updates fetch only what changed. See the notes."));
        QCOMPARE(summaryOf(QStringLiteral("<!--\nsha256 a.zip 00\n-->\n\n- Faster start\n- Quieter bell")),
                 QStringLiteral("Faster start Quieter bell"));
        QCOMPARE(summaryOf(QString()), QString());
    }

    void whatsNewLeadsToPortalsOwnReleases()
    {
        const QString base = QStringLiteral("https://github.com/Portal-Launcher/PortalLauncher/releases/tag/");
        QCOMPARE(pageOf(base, QStringLiteral("2.2.1")), base + QStringLiteral("2.2.1"));
        QCOMPARE(pageOf(base, QStringLiteral("2.3.0-beta.1")), base + QStringLiteral("2.3.0-beta.1"));
        for (const char* odd : { "", "../../../../evil/x", "2.2.1/../../x", "2.2.1?x=1", "2.2.1#x", "2.2.1\n", "latest" })
            QCOMPARE(pageOf(base, QString::fromLatin1(odd)), QString());
        QCOMPARE(pageOf(QStringLiteral("file://192.0.2.1/"), QStringLiteral("2.2.1")), QString());
        QCOMPARE(pageOf(QString(), QStringLiteral("2.2.1")), QString());
    }

    // Auto on: found, fetched in the background, ready, and said once.
    void autoOnFetchesInTheBackground()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        QSignalSpy said(&flow, &Flow::announce);
        flow.begin();
        flow.check(false);
        QCOMPARE(w.port.asked, 1);
        w.port.answer({ release(QStringLiteral("2.2.0")), release(QStringLiteral("2.2.1")), release(QStringLiteral("2.0.0")) });

        QCOMPARE(flow.state(), Flow::State::Fetching);
        QCOMPARE(w.port.stages, 1);
        QCOMPARE(w.port.stagedVersion, QStringLiteral("2.2.1"));
        QVERIFY(w.port.stagedInBackground);
        QCOMPARE(w.port.stagingDir, QDir(w.places.stagingRoot).filePath(QStringLiteral("2.2.1")));
        QCOMPARE(w.settings.lastCheck(), w.port.clock);
        QCOMPARE(said.count(), 0);

        w.port.pendingProgress(Progress{ 50, 100, 1000, QStringLiteral("downloading") });
        QCOMPARE(flow.progress().done, 50);
        w.port.finishStage();
        QCOMPARE(flow.state(), Flow::State::Ready);
        QCOMPARE(said.count(), 1);
        QCOMPARE(said.at(0).at(0).toString(), QStringLiteral("ready"));
        QVERIFY(QFile::exists(QDir(w.places.stagingRoot).filePath(QStringLiteral("staged.json"))));

        // Closing hands it to PortalUpdate.exe, without opening Portal again.
        flow.closing();
        QCOMPARE(w.port.started.size(), 1);
        QCOMPARE(w.port.started.at(0),
                 (QStringList{ w.places.helper, QStringLiteral("--apply"), QDir::toNativeSeparators(w.port.stagingDir),
                               QStringLiteral("--pid"), QStringLiteral("4242") }));
        QCOMPARE(w.port.quits, 0);
    }

    // Auto off: Portal tells you and waits; Update fetches it now.
    void autoOffSaysOutAndWaits()
    {
        World w;
        w.settings.setAutoUpdate(false);
        Flow flow(&w.settings, &w.port, w.places);
        QSignalSpy said(&flow, &Flow::announce);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        QCOMPARE(flow.state(), Flow::State::Out);
        QCOMPARE(w.port.stages, 0);
        QCOMPARE(said.count(), 1);
        QCOMPARE(said.at(0).at(0).toString(), QStringLiteral("out"));

        // Said once in a start, however often it looks.
        flow.check(true);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        QCOMPARE(said.count(), 1);

        // The next start says it again: it is still not in.
        Flow again(&w.settings, &w.port, w.places);
        QSignalSpy saidAgain(&again, &Flow::announce);
        again.begin();
        again.check(true);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        QCOMPARE(again.state(), Flow::State::Out);
        QCOMPARE(saidAgain.count(), 1);
        QCOMPARE(saidAgain.at(0).at(0).toString(), QStringLiteral("out"));

        flow.fetch();
        QCOMPARE(w.port.stages, 1);
        QVERIFY(!w.port.stagedInBackground);
        w.port.finishStage();
        QCOMPARE(flow.state(), Flow::State::Ready);

        // Asked for, so it goes in on close even with Auto off.
        flow.closing();
        QCOMPARE(w.port.started.size(), 1);
    }

    void autoOffAfterReadyWaitsToBeAsked()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        w.port.finishStage();
        QCOMPARE(flow.state(), Flow::State::Ready);
        w.settings.setAutoUpdate(false);
        QCOMPARE(flow.state(), Flow::State::Ready);
        flow.closing();
        QVERIFY(w.port.started.isEmpty());
        // Restart now still works: it is asking.
        flow.restartNow();
        QCOMPARE(w.port.started.size(), 1);
        QCOMPARE(w.port.started.at(0).constLast(), QStringLiteral("--relaunch"));
        QCOMPARE(w.port.quits, 1);
    }

    void autoOffStopsABackgroundFetch()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        QCOMPARE(flow.state(), Flow::State::Fetching);
        w.settings.setAutoUpdate(false);
        QCOMPARE(w.port.stops, 1);
        w.port.finishStage(QString(), true);
        QCOMPARE(flow.state(), Flow::State::Out);
        // And on again: it carries on.
        w.settings.setAutoUpdate(true);
        QCOMPARE(flow.state(), Flow::State::Fetching);
        QCOMPARE(w.port.stages, 2);
    }

    void restartNowHandsOverAndCloses()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        w.port.finishStage();
        flow.restartNow();
        QCOMPARE(w.port.started.size(), 1);
        QCOMPARE(w.port.started.at(0),
                 (QStringList{ w.places.helper, QStringLiteral("--apply"), QDir::toNativeSeparators(w.port.stagingDir),
                               QStringLiteral("--pid"), QStringLiteral("4242"), QStringLiteral("--relaunch") }));
        QCOMPARE(w.port.quits, 1);
        // Once only, and not again as it closes.
        flow.restartNow();
        flow.closing();
        QCOMPARE(w.port.started.size(), 1);
    }

    // A download keeps Portal open until its question is answered, and PortalUpdate.exe waits a minute at most.
    // So nothing starts before Portal really closes, however long that takes, and then Portal opens again.
    void restartNowWaitsForTheCloseThatAsks()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        w.port.finishStage();
        w.port.busy = true;
        flow.restartNow();
        QCOMPARE(w.port.quits, 1);
        QVERIFY(w.port.started.isEmpty());
        QVERIFY(!flow.handedOver());
        QCOMPARE(flow.state(), Flow::State::Ready);
        w.port.busy = false;
        flow.closing();
        QCOMPARE(w.port.started.size(), 1);
        QCOMPARE(w.port.started.at(0).constFirst(), w.places.helper);
        QCOMPARE(w.port.started.at(0).constLast(), QStringLiteral("--relaunch"));
        QCOMPARE(w.port.quits, 1);
        flow.closing();
        QCOMPARE(w.port.started.size(), 1);
    }

    // Staying open leaves everything as it was: the button works again, and a later close puts the update in
    // without opening Portal again.
    void stayingOpenKeepsRestartNow()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        w.port.finishStage();
        w.port.busy = true;
        flow.restartNow();
        flow.stay();
        QVERIFY(!flow.handedOver());
        QCOMPARE(flow.state(), Flow::State::Ready);
        flow.restartNow();
        QCOMPARE(w.port.quits, 2);
        QVERIFY(w.port.started.isEmpty());
        flow.stay();
        w.port.busy = false;
        flow.closing();
        QCOMPARE(w.port.started.size(), 1);
        QVERIFY(!w.port.started.at(0).contains(QStringLiteral("--relaunch")));
    }

    void stayingOpenThenRestartingGoesAtOnce()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        w.port.finishStage();
        w.port.busy = true;
        flow.restartNow();
        flow.stay();
        w.port.busy = false;
        flow.restartNow();
        QCOMPARE(w.port.started.size(), 1);
        QCOMPARE(w.port.started.at(0).constLast(), QStringLiteral("--relaunch"));
        QVERIFY(flow.handedOver());
        QCOMPARE(w.port.quits, 2);
    }

    // With Update automatically off, staying open means the update waits to be asked for again.
    void stayingOpenWithAutoOffPutsNothingIn()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        w.port.finishStage();
        w.settings.setAutoUpdate(false);
        w.port.busy = true;
        flow.restartNow();
        flow.stay();
        w.port.busy = false;
        flow.closing();
        QVERIFY(w.port.started.isEmpty());
    }

    // The old updater closes Portal the same way, and is started by the same rule.
    void theOldUpdaterWaitsForTheCloseThatAsks()
    {
        World w(false);
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        w.port.busy = true;
        flow.fetch();
        QCOMPARE(w.port.quits, 1);
        QVERIFY(w.port.started.isEmpty());
        QVERIFY(!flow.handedOver());
        flow.stay();
        flow.closing();
        QVERIFY(w.port.started.isEmpty());
        flow.fetch();
        QCOMPARE(w.port.quits, 2);
        w.port.busy = false;
        flow.closing();
        QCOMPARE(w.port.started.size(), 1);
        QCOMPARE(w.port.started.at(0).constFirst(), w.places.prismUpdater);
        QCOMPARE(w.port.quits, 2);
    }

    // Windows shutting down in the meantime: it stays staged.
    void aRestartLeftForTheCloseIsNotStartedAsWindowsEnds()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        w.port.finishStage();
        w.port.busy = true;
        flow.restartNow();
        w.port.ending = true;
        flow.closing();
        QVERIFY(w.port.started.isEmpty());
        QCOMPARE(flow.state(), Flow::State::Ready);
    }

    // Nothing is handed over while Portal is still starting: Restart now waits until it is open, and
    // closing before then leaves the update for the next close.
    void nothingGoesWhileStarting()
    {
        World w;
        w.port.startState = QStringLiteral("starting");
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        w.port.finishStage();
        QCOMPARE(flow.state(), Flow::State::Ready);
        flow.closing();
        QVERIFY(w.port.started.isEmpty());
        flow.restartNow();
        QVERIFY(w.port.started.isEmpty());
        QVERIFY(flow.restartArmed());
        w.port.startState = QStringLiteral("open");
        QTRY_COMPARE_WITH_TIMEOUT(w.port.started.size(), 1, 3000);
        QCOMPARE(w.port.started.at(0).constFirst(), w.places.helper);
        QCOMPARE(w.port.started.at(0).constLast(), QStringLiteral("--relaunch"));
        QCOMPARE(w.port.quits, 1);
    }

    // After a hand-over the new version says it updated, but only once its start is open.
    void updatedIsSaidOnlyOnceOpen()
    {
        World w;
        {
            Flow flow(&w.settings, &w.port, w.places);
            flow.begin();
            flow.check(false);
            w.port.answer({ release(QStringLiteral("2.2.1")) });
            w.port.finishStage();
            flow.restartNow();
            QCOMPARE(w.port.started.size(), 1);
        }
        Places after = w.places;
        after.running = QStringLiteral("2.2.1");
        w.port.startState = QStringLiteral("starting");
        Flow next(&w.settings, &w.port, after);
        QSignalSpy said(&next, &Flow::announce);
        next.begin();
        QVERIFY(said.isEmpty());
        QTest::qWait(1200);
        QVERIFY(said.isEmpty());
        w.port.startState = QStringLiteral("open");
        QTRY_COMPARE_WITH_TIMEOUT(said.count(), 1, 3000);
        QCOMPARE(said.at(0).at(0).toString(), QStringLiteral("updated"));
        QCOMPARE(next.backTo(), QStringLiteral("2.1.0"));

        // Said once: the start after says nothing more.
        Flow third(&w.settings, &w.port, after);
        QSignalSpy saidThird(&third, &Flow::announce);
        third.begin();
        QTest::qWait(50);
        QVERIFY(saidThird.isEmpty());
        QVERIFY(third.state() != Flow::State::Unopened);
    }

    // A start of the new version that never opened: the next one offers going back, which pins the
    // version before, fetches it like an update asked for, and goes in with Restart now.
    void aStartThatNeverOpenedOffersGoingBack()
    {
        World w;
        {
            Flow flow(&w.settings, &w.port, w.places);
            flow.begin();
            flow.check(false);
            w.port.answer({ release(QStringLiteral("2.2.1")) });
            w.port.finishStage();
            flow.restartNow();
        }
        Places after = w.places;
        after.running = QStringLiteral("2.2.1");
        w.port.startState = QStringLiteral("crashed");
        {
            Flow crashed(&w.settings, &w.port, after);
            crashed.begin();
        }
        w.port.startState = QStringLiteral("open");
        Flow flow(&w.settings, &w.port, after);
        QSignalSpy said(&flow, &Flow::announce);
        flow.begin();
        QCOMPARE(flow.state(), Flow::State::Unopened);
        QCOMPARE(flow.backTo(), QStringLiteral("2.1.0"));
        QVERIFY(said.isEmpty());

        const int asked = w.port.asked;
        flow.goBack();
        QCOMPARE(w.settings.pinned(), QStringLiteral("2.1.0"));
        QVERIFY(flow.goingBack());
        QCOMPARE(w.port.asked, asked + 1);
        w.port.answer({ release(QStringLiteral("2.2.1")), release(QStringLiteral("2.1.0")), release(QStringLiteral("2.0.0")) });
        QCOMPARE(flow.state(), Flow::State::Fetching);
        QCOMPARE(w.port.stagedVersion, QStringLiteral("2.1.0"));
        QVERIFY(!w.port.stagedInBackground);
        w.port.finishStage();
        QCOMPARE(flow.state(), Flow::State::Ready);
        flow.restartNow();
        QCOMPARE(w.port.started.constLast(),
                 (QStringList{ w.places.helper, QStringLiteral("--apply"),
                               QDir::toNativeSeparators(QDir(w.places.stagingRoot).filePath(QStringLiteral("2.1.0"))),
                               QStringLiteral("--pid"), QStringLiteral("4242"), QStringLiteral("--relaunch") }));
    }

    // After going back: the old version says it is back once open, and if it too never opens, there is
    // nowhere further "back" to offer (never the version that did not open).
    void afterGoingBackNothingPingPongs()
    {
        World w;
        Places after = w.places;
        after.running = QStringLiteral("2.2.1");
        {
            Flow flow(&w.settings, &w.port, w.places);
            flow.begin();
            flow.check(false);
            w.port.answer({ release(QStringLiteral("2.2.1")) });
            w.port.finishStage();
            flow.restartNow();
        }
        w.port.startState = QStringLiteral("crashed");
        {
            Flow crashed(&w.settings, &w.port, after);
            crashed.begin();
        }
        w.port.startState = QStringLiteral("open");
        {
            Flow flow(&w.settings, &w.port, after);
            flow.begin();
            flow.goBack();
            w.port.answer({ release(QStringLiteral("2.2.1")), release(QStringLiteral("2.1.0")) });
            w.port.finishStage();
            flow.restartNow();
            QCOMPARE(w.port.started.constLast().constFirst(), w.places.helper);
        }
        // 2.1.0 starts, and never opens; the start after it offers nothing.
        w.port.startState = QStringLiteral("crashed");
        {
            Flow back(&w.settings, &w.port, w.places);
            back.begin();
            QVERIFY(back.wentBack());
        }
        w.port.startState = QStringLiteral("open");
        Flow flow(&w.settings, &w.port, w.places);
        QSignalSpy said(&flow, &Flow::announce);
        flow.begin();
        QVERIFY(flow.state() != Flow::State::Unopened);
        QCOMPARE(flow.state(), Flow::State::Pinned);
        QTRY_COMPARE_WITH_TIMEOUT(said.count(), 1, 3000);
        QCOMPARE(said.at(0).at(0).toString(), QStringLiteral("updated"));
        QVERIFY(flow.wentBack());
    }

    // Going back to a version that is not among the releases any more says so, once, and stays said.
    void goingBackToAVersionThatIsGoneSaysSo()
    {
        World w;
        Places after = w.places;
        after.running = QStringLiteral("2.2.1");
        {
            Flow flow(&w.settings, &w.port, w.places);
            flow.begin();
            flow.check(false);
            w.port.answer({ release(QStringLiteral("2.2.1")) });
            w.port.finishStage();
            flow.restartNow();
        }
        w.port.startState = QStringLiteral("crashed");
        {
            Flow crashed(&w.settings, &w.port, after);
            crashed.begin();
        }
        w.port.startState = QStringLiteral("open");
        Flow flow(&w.settings, &w.port, after);
        flow.begin();
        QCOMPARE(flow.state(), Flow::State::Unopened);
        flow.goBack();
        const int asked = w.port.asked;
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        QCOMPARE(flow.state(), Flow::State::Failed);
        QVERIFY(flow.goingBack());
        QVERIFY(!flow.error().isEmpty());
        QCOMPARE(w.port.asked, asked);
        // A retry nobody asked for that fails too leaves it said.
        flow.check(false);
        w.port.answer({}, QStringLiteral("offline"));
        QCOMPARE(flow.state(), Flow::State::Failed);
    }

    // PortalUpdate.exe's window speaks Portal's language: its words go beside the staged files.
    void theHelpersWordsGoBesideTheStagedFiles()
    {
        World w;
        w.port.lang = QStringLiteral("ar_EG");
        handOverAtClose(w);
        QFile file(QDir(w.port.stagingDir).filePath(QStringLiteral("apply-words.json")));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject words = QJsonDocument::fromJson(file.readAll()).object();
        // installer/ui/DESIGN.md's keys, the ones update_window.cpp reads; lang is BCP 47, so Arabic mirrors.
        QCOMPARE(words.value(QStringLiteral("lang")).toString(), QStringLiteral("ar-EG"));
        QCOMPARE(words.value(QStringLiteral("title.updating")).toString(), QStringLiteral("Updating Portal"));
        QVERIFY(words.value(QStringLiteral("line.swapping")).toString().contains(QStringLiteral("{version}")));
        QVERIFY(words.value(QStringLiteral("line.waiting")).toString().contains(QStringLiteral("{holder}")));
        QVERIFY(words.value(QStringLiteral("line.waitingLong")).toString().contains(QStringLiteral("{holder}")));
        for (const char* key : { "title.failed", "title.done", "line.slow", "line.opening", "line.rolledBack", "line.unchanged",
                                 "line.broken", "holder.minecraft", "holder.other", "button.cancel" })
            QVERIFY2(!words.value(QLatin1String(key)).toString().isEmpty(), key);
        // One flat object of strings and nothing else, as the helper reads it.
        for (auto it = words.begin(); it != words.end(); ++it)
            QVERIFY2(it.value().isString() && it.value().toString().size() <= 300, qPrintable(it.key()));
        QCOMPARE(words.size(), 15);
    }

    // Closing because Windows logs off or shuts down hands nothing over: it would be cut off half way. It stays
    // staged, and goes in at the next close.
    void nothingIsHandedOverWhileWindowsEndsTheSession()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        w.port.finishStage();
        w.port.ending = true;
        flow.closing();
        QCOMPARE(w.port.started.size(), 0);
        QCOMPARE(flow.state(), Flow::State::Ready);
        w.port.ending = false;
        flow.closing();
        QCOMPARE(w.port.started.size(), 1);
    }

    // The next start asks for the code of its own hand-over: its pid, the version and when.
    void theCodeAskedForIsOurOwnHandOver()
    {
        World w;
        w.port.clock = 1'900'000'000;
        handOverAtClose(w);
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        QCOMPARE(w.port.exitAsked, QStringLiteral("4242 2.2.1 1900000000"));
    }

    // 13: PortalUpdate.exe undid it. The next start says so once open, and the same version goes in again only
    // when asked: never a try at every close.
    void anUndoneUpdateIsSaidAndWaitsToBeAskedAgain()
    {
        World w;
        handOverAtClose(w);
        w.port.exitCode = 13;
        w.port.started.clear();
        Flow flow(&w.settings, &w.port, w.places);
        QSignalSpy said(&flow, &Flow::announce);
        flow.begin();
        QCOMPARE(flow.notIn(), QStringLiteral("2.2.1"));
        QVERIFY(!flow.repaired());
        QCOMPARE(flow.state(), Flow::State::Ready);
        QVERIFY(said.contains(QVariantList{ QStringLiteral("notin") }));
        flow.closing();
        QCOMPARE(w.port.started.size(), 0);
        flow.restartNow();
        QCOMPARE(w.port.started.size(), 1);
        QCOMPARE(w.port.started.at(0).constFirst(), w.places.helper);
        QVERIFY(flow.notIn().isEmpty());
    }

    // 14: it could not be undone, and the installer repaired Portal. 3: closed while it waited, and 4: the installer
    // was at work, so nothing was tried: nothing to say, and it goes in at the next close.
    void aRepairIsSaidAndAClosedWaitIsNot()
    {
        {
            World w;
            handOverAtClose(w);
            w.port.exitCode = 14;
            Flow flow(&w.settings, &w.port, w.places);
            flow.begin();
            QCOMPARE(flow.notIn(), QStringLiteral("2.2.1"));
            QVERIFY(flow.repaired());
            // Said until that version goes in.
            Flow again(&w.settings, &w.port, w.places);
            again.begin();
            QCOMPARE(again.notIn(), QStringLiteral("2.2.1"));
            Places after = w.places;
            after.running = QStringLiteral("2.2.1");
            Flow in(&w.settings, &w.port, after);
            in.begin();
            QVERIFY(in.notIn().isEmpty());
        }
        for (const int code : { 3, 4 }) {
            World w;
            handOverAtClose(w);
            w.port.exitCode = code;
            w.port.started.clear();
            Flow flow(&w.settings, &w.port, w.places);
            flow.begin();
            QVERIFY(flow.notIn().isEmpty());
            QCOMPARE(flow.state(), Flow::State::Ready);
            flow.closing();
            QCOMPARE(w.port.started.size(), 1);
        }
    }

#ifdef Q_OS_WIN
    // The code comes from PortalUpdate.exe's log in %TEMP%: the run this launcher started, the last one.
    void theHelpersCodeIsReadFromItsLog()
    {
        QTemporaryDir temp;
        const QByteArray before = qgetenv("TMP");
        qputenv("TMP", QDir::toNativeSeparators(temp.path()).toUtf8());
        QFile log(QDir(temp.path()).filePath(QStringLiteral("PortalUpdate.log")));
        QVERIFY(log.open(QIODevice::WriteOnly));
        log.write(
            "2026-12-19 10:00:00.000 [500] started: \"C:\\Portal\\PortalUpdate.exe\" --apply x --pid 4242 --relaunch\r\n"
            "2026-12-19 10:00:01.000 [600] started: \"C:\\Portal\\PortalUpdate.exe\" --apply x --pid 42420\r\n"
            "2026-12-19 10:00:02.000 [500] apply: engine.rollback: undone\r\n"
            "2026-12-19 10:00:02.000 [600] exit 0\r\n"
            "2026-12-19 10:00:03.000 [500] exit 13\r\n"
            "2026-12-19 10:01:00.000 [700] started: \"C:\\Portal\\PortalUpdate.exe\" --apply y --pid 777\r\n");
        log.close();
        EnginePort port(temp.path(), temp.filePath(QStringLiteral("PortalUpdate.exe")), QString(), temp.path());

        QCOMPARE(port.applyExit(4242, QStringLiteral("2.2.1"), 0), 13);
        QCOMPARE(port.applyExit(42420, QStringLiteral("2.2.1"), 0), 0);
        QCOMPARE(port.applyExit(777, QStringLiteral("2.2.1"), 0), -1);  // still going
        QCOMPARE(port.applyExit(1, QStringLiteral("2.2.1"), 0), -1);
        // A run from before this launcher handed over is another launcher's with the same pid.
        const qint64 later =
            QDateTime::fromString(QStringLiteral("2026-12-19 11:00:00.000"), QStringLiteral("yyyy-MM-dd hh:mm:ss.zzz")).toSecsSinceEpoch();
        QCOMPARE(port.applyExit(4242, QStringLiteral("2.2.1"), later), -1);
        qputenv("TMP", before);
    }

    // First the result PortalUpdate.exe writes as the last thing it does: ours only when the pid, the version and the
    // time agree.
    void theHelpersResultFileComesFirst()
    {
        QTemporaryDir local;
        QTemporaryDir temp;
        const QByteArray beforeLocal = qgetenv("LOCALAPPDATA");
        const QByteArray beforeTemp = qgetenv("TMP");
        qputenv("LOCALAPPDATA", QDir::toNativeSeparators(local.path()).toUtf8());
        qputenv("TMP", QDir::toNativeSeparators(temp.path()).toUtf8());
        QDir().mkpath(local.filePath(QStringLiteral("PortalLauncher")));
        const QString file = local.filePath(QStringLiteral("PortalLauncher/result-4242.json"));
        const qint64 handed = 1'900'000'000;
        const auto write = [&](const QString& to, int code, qint64 finished,
                               const QString& error = QStringLiteral("apply.rolledBack")) {
            QFile out(file);
            QVERIFY(out.open(QIODevice::WriteOnly));
            out.write(QJsonDocument(QJsonObject{ { QStringLiteral("format"), 1 },
                                                 { QStringLiteral("pid"), 4242 },
                                                 { QStringLiteral("to"), to },
                                                 { QStringLiteral("exit"), code },
                                                 { QStringLiteral("finished"),
                                                   QDateTime::fromSecsSinceEpoch(finished, QTimeZone::UTC).toString(Qt::ISODate) },
                                                 { QStringLiteral("error"), error } })
                          .toJson());
        };
        EnginePort port(temp.path(), temp.filePath(QStringLiteral("PortalUpdate.exe")), QString(), temp.path());

        write(QStringLiteral("2.3.0"), 14, handed + 40);  // another version
        QCOMPARE(port.applyExit(4242, QStringLiteral("2.2.1"), handed), -1);
        write(QStringLiteral("2.2.1"), 14, handed + 40);
        QCOMPARE(port.applyExit(4242, QStringLiteral("2.2.1"), handed), 14);
        QVERIFY(!QFile::exists(file));  // said once
        QCOMPARE(port.applyExit(4242, QStringLiteral("2.2.1"), handed), -1);

        // 7 because Portal was open tried nothing, like a cancelled wait; 7 because of a held file was undone.
        write(QStringLiteral("2.2.1"), 7, handed + 40, QStringLiteral("launcher.running"));
        QCOMPARE(port.applyExit(4242, QStringLiteral("2.2.1"), handed), 3);
        write(QStringLiteral("2.2.1"), 7, handed + 40, QStringLiteral("file.locked"));
        QCOMPARE(port.applyExit(4242, QStringLiteral("2.2.1"), handed), 7);

        // Finished before this launcher handed over: another launcher's with the same pid, and swept.
        write(QStringLiteral("2.2.1"), 13, handed - 3600);
        QCOMPARE(port.applyExit(4242, QStringLiteral("2.2.1"), handed), -1);
        QVERIFY(!QFile::exists(file));
        qputenv("LOCALAPPDATA", beforeLocal);
        qputenv("TMP", beforeTemp);
    }

    // RUNASINVOKER is for the installer and the old updater only; Portal does not pass it on.
    void theInheritedCompatLayerGoes()
    {
        const QByteArray before = qgetenv("__COMPAT_LAYER");
        qputenv("__COMPAT_LAYER", "RUNASINVOKER");
        forgetInheritedCompatLayer();
        QVERIFY(!qEnvironmentVariableIsSet("__COMPAT_LAYER"));
        qputenv("__COMPAT_LAYER", "HighDpiAware RUNASINVOKER");
        forgetInheritedCompatLayer();
        QCOMPARE(qEnvironmentVariable("__COMPAT_LAYER"), QStringLiteral("HighDpiAware"));
        qputenv("__COMPAT_LAYER", "HighDpiAware");
        forgetInheritedCompatLayer();
        QCOMPARE(qEnvironmentVariable("__COMPAT_LAYER"), QStringLiteral("HighDpiAware"));
        if (before.isEmpty())
            qunsetenv("__COMPAT_LAYER");
        else
            qputenv("__COMPAT_LAYER", before);
    }
#endif

    void keepingTheNewVersionSaysNoMore()
    {
        World w;
        {
            Flow flow(&w.settings, &w.port, w.places);
            flow.begin();
            flow.check(false);
            w.port.answer({ release(QStringLiteral("2.2.1")) });
            w.port.finishStage();
            flow.restartNow();
        }
        Places after = w.places;
        after.running = QStringLiteral("2.2.1");
        w.port.startState = QStringLiteral("stuck");
        {
            Flow stuck(&w.settings, &w.port, after);
            stuck.begin();
        }
        w.port.startState.clear();
        Flow flow(&w.settings, &w.port, after);
        flow.begin();
        QCOMPARE(flow.state(), Flow::State::Unopened);
        flow.keep();
        QVERIFY(flow.state() != Flow::State::Unopened);
        QVERIFY(w.settings.pinned().isEmpty());
        Flow again(&w.settings, &w.port, after);
        again.begin();
        QVERIFY(again.state() != Flow::State::Unopened);
    }

    // Another version, or a repair, in the installer: nothing staged goes in as Portal closes for it.
    void theInstallerTakingOverLeavesTheUpdate()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        w.port.finishStage();
        flow.leave();
        flow.closing();
        flow.restartNow();
        QVERIFY(w.port.started.isEmpty());
    }

    // The installer closed again without a change, or it never came up: the update that waits goes in from here again.
    void theInstallerClosedAgainGivesTheUpdateBack()
    {
        for (const bool cameUp : { true, false }) {
            World w;
            Flow flow(&w.settings, &w.port, w.places);
            flow.begin();
            flow.check(false);
            w.port.answer({ release(QStringLiteral("2.2.1")) });
            w.port.finishStage();
            w.port.installerRuns = cameUp;
            flow.leave();
            if (cameUp) {
                QTest::qWait(300);
                QVERIFY(flow.leftToInstaller());
                w.port.installerRuns = false;
            }
            QTRY_VERIFY(!flow.leftToInstaller());
            QVERIFY(!flow.handedOver());
            flow.closing();
            QCOMPARE(w.port.started.size(), 1);
        }
    }

    // The installer had nothing to change, took the staged files away and closed: the update is fetched again, never
    // handed over as an empty folder. The same when it was opened by hand and only Restart now or the close finds out.
    void stagedFilesTheInstallerTookAreFetchedAgain()
    {
        for (const bool fromPortal : { true, false }) {
            World w;
            Flow flow(&w.settings, &w.port, w.places);
            flow.begin();
            flow.check(false);
            w.port.answer({ release(QStringLiteral("2.2.1")) });
            w.port.finishStage();
            if (fromPortal)
                flow.leave();
            QVERIFY(QDir(QDir(w.places.stagingRoot).filePath(QStringLiteral("2.2.1"))).removeRecursively());
            if (fromPortal) {
                QTRY_VERIFY(!flow.leftToInstaller());
            } else {
                flow.restartNow();
            }
            QVERIFY(w.port.started.isEmpty());
            QCOMPARE(w.port.quits, 0);
            QCOMPARE(w.port.asked, 2);
            w.port.answer({ release(QStringLiteral("2.2.1")) });
            QCOMPARE(w.port.stages, 2);
            w.port.finishStage();
            QCOMPARE(flow.state(), Flow::State::Ready);
            QVERIFY(QDir(QDir(w.places.stagingRoot).filePath(QStringLiteral("2.2.1"))).removeRecursively());
            flow.closing();
            QVERIFY(w.port.started.isEmpty());
        }
    }

    // The installer was opened by hand (from Start): a close starts nothing beside it, and the update waits. After Restart
    // now it is started all the same, since that opens Portal again.
    void nothingGoesInWhileTheInstallerIsOpen()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        w.port.finishStage();
        w.port.installerRuns = true;
        flow.closing();
        QVERIFY(w.port.started.isEmpty());
        QCOMPARE(flow.state(), Flow::State::Ready);
        w.port.busy = true;
        flow.restartNow();
        QVERIFY(w.port.started.isEmpty());
        flow.closing();
        QCOMPARE(w.port.started.size(), 1);
        QCOMPARE(w.port.started.at(0).constLast(), QStringLiteral("--relaunch"));
    }

    // A fetch held for a game goes on after it, even when the check that waited for the game fails.
    void aHeldFetchGoesOnAfterAFailedCheck()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        QCOMPARE(w.port.stages, 1);
        flow.setGame(Flow::Game::Running);
        w.port.finishStage(QString(), true);
        QVERIFY(flow.paused());
        flow.check(false);
        flow.setGame(Flow::Game::None);
        w.port.answer({}, QStringLiteral("offline"));
        QVERIFY(!flow.paused());
        QCOMPARE(flow.state(), Flow::State::Fetching);
        QCOMPARE(w.port.stages, 2);
    }

    // Stop, on a fetch asked for with Auto off: it waits for Update again.
    void anAskedFetchCanBeStopped()
    {
        World w;
        w.settings.setAutoUpdate(false);
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        flow.fetch();
        QCOMPARE(flow.state(), Flow::State::Fetching);
        flow.stopFetch();
        QCOMPARE(w.port.stops, 1);
        w.port.finishStage(QString(), true);
        QCOMPARE(flow.state(), Flow::State::Out);
        QVERIFY(!flow.requested());
    }

    // Auto off while a background fetch waits for a game: it is no longer held, and Portal says it is out.
    void autoOffWhileHeldSaysOut()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.setGame(Flow::Game::Running);
        flow.check(true);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        QVERIFY(flow.paused());
        w.settings.setAutoUpdate(false);
        QVERIFY(!flow.paused());
        QCOMPARE(flow.state(), Flow::State::Out);
    }

    void aFailedStartStaysReady()
    {
        World w;
        w.port.startWorks = false;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        w.port.finishStage();
        flow.restartNow();
        QCOMPARE(w.port.quits, 0);
        QCOMPARE(flow.state(), Flow::State::Ready);
        QVERIFY(!flow.error().isEmpty());
    }

    // Pinned: no fetch, says so, and Go back to updates looks again.
    void pinnedHoldsEverything()
    {
        World w;
        w.settings.setPinned(QStringLiteral("2.1.0"));
        Flow flow(&w.settings, &w.port, w.places);
        QSignalSpy said(&flow, &Flow::announce);
        flow.begin();
        QCOMPARE(flow.state(), Flow::State::Pinned);
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        QCOMPARE(flow.state(), Flow::State::Pinned);
        QCOMPARE(flow.release().version, QStringLiteral("2.2.1"));
        QCOMPARE(w.port.stages, 0);
        QCOMPARE(said.count(), 0);

        flow.unpin();
        QVERIFY(w.settings.pinned().isEmpty());
        QCOMPARE(flow.state(), Flow::State::Checking);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        QCOMPARE(flow.state(), Flow::State::Fetching);
        QCOMPARE(w.port.stages, 1);
    }

    void pinningFromTheInstallerDropsWhatWaits()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        w.port.finishStage();
        QCOMPARE(flow.state(), Flow::State::Ready);
        w.settings.changeFromOutside(true, QStringLiteral("stable"), QStringLiteral("2.1.0"));
        QCOMPARE(flow.state(), Flow::State::Pinned);
        QVERIFY(w.port.discarded.contains(QDir(w.places.stagingRoot).filePath(QStringLiteral("2.2.1"))));
        flow.closing();
        flow.restartNow();
        QVERIFY(w.port.started.isEmpty());
    }

    // A game: no check by itself, no background fetch, and Restart now waits for it.
    void aGameHoldsTheUpdate()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.setGame(Flow::Game::Launching);
        flow.check(true);
        QCOMPARE(w.port.asked, 0);
        flow.setGame(Flow::Game::Running);
        flow.check(false);
        QCOMPARE(w.port.asked, 0);
        flow.setGame(Flow::Game::None);
        QCOMPARE(w.port.asked, 1);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        QCOMPARE(w.port.stages, 1);

        // A game starts half way: the fetch stops, and carries on when it closes.
        flow.setGame(Flow::Game::Launching);
        QCOMPARE(w.port.stops, 1);
        w.port.finishStage(QString(), true);
        QCOMPARE(flow.state(), Flow::State::Fetching);
        QVERIFY(flow.paused());
        flow.setGame(Flow::Game::Running);
        QCOMPARE(w.port.stages, 1);
        flow.setGame(Flow::Game::None);
        QCOMPARE(w.port.stages, 2);
        QVERIFY(!flow.paused());
        w.port.finishStage();
        QCOMPARE(flow.state(), Flow::State::Ready);

        flow.setGame(Flow::Game::Running);
        flow.restartNow();
        QVERIFY(w.port.started.isEmpty());
        QVERIFY(flow.restartArmed());
        // Nothing goes in on close while the game runs either.
        flow.closing();
        QVERIFY(w.port.started.isEmpty());
        flow.setGame(Flow::Game::None);
        QCOMPARE(w.port.started.size(), 1);
        QCOMPARE(w.port.quits, 1);
    }

    void aRestartWaitingCanBeCalledOff()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        w.port.finishStage();
        flow.setGame(Flow::Game::Running);
        flow.restartNow();
        flow.cancelRestart();
        flow.setGame(Flow::Game::None);
        QVERIFY(w.port.started.isEmpty());
    }

    void anAskedFetchKeepsGoingWhileAGameRuns()
    {
        World w;
        w.settings.setAutoUpdate(false);
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        flow.fetch();
        flow.setGame(Flow::Game::Running);
        QCOMPARE(w.port.stops, 0);
        w.port.finishStage();
        QCOMPARE(flow.state(), Flow::State::Ready);
    }

    // What was fetched waits through a restart, and is cleared once it went in.
    void aStagedUpdateSurvivesARestart()
    {
        World w;
        {
            Flow first(&w.settings, &w.port, w.places);
            first.begin();
            first.check(false);
            w.port.answer({ release(QStringLiteral("2.2.1")) });
            w.port.finishStage();
            QCOMPARE(first.state(), Flow::State::Ready);
        }
        const int asked = w.port.asked;
        Flow second(&w.settings, &w.port, w.places);
        second.begin();
        QCOMPARE(second.state(), Flow::State::Ready);
        QCOMPARE(second.release().version, QStringLiteral("2.2.1"));
        QCOMPARE(w.port.asked, asked);
        second.restartNow();
        QCOMPARE(w.port.started.size(), 1);
        QCOMPARE(w.port.started.at(0).at(2), QDir::toNativeSeparators(QDir(w.places.stagingRoot).filePath(QStringLiteral("2.2.1"))));

        // The installer put 2.2.1 in: the folder is old news.
        Places after = w.places;
        after.running = QStringLiteral("2.2.1");
        Flow third(&w.settings, &w.port, after);
        third.begin();
        QVERIFY(third.state() != Flow::State::Ready);
        QVERIFY(w.port.discarded.contains(QDir(w.places.stagingRoot).filePath(QStringLiteral("2.2.1"))));
        QVERIFY(!QFile::exists(QDir(w.places.stagingRoot).filePath(QStringLiteral("staged.json"))));
    }

    // The installer stages a version of its own beside Portal's when you choose another one:
    // dropping what Portal fetched leaves that alone.
    void theInstallersOwnStagingIsLeftAlone()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        w.port.finishStage();
        QCOMPARE(flow.state(), Flow::State::Ready);
        const QString theirs = QDir(w.places.stagingRoot).filePath(QStringLiteral("2.0.2"));
        QVERIFY(QDir().mkpath(theirs));
        w.settings.changeFromOutside(true, QStringLiteral("stable"), QStringLiteral("2.0.2"));
        QCOMPARE(flow.state(), Flow::State::Pinned);
        QVERIFY(!w.port.discarded.contains(w.places.stagingRoot));
        QVERIFY(!w.port.discarded.contains(theirs));
        QVERIFY(QFileInfo(theirs).isDir());
    }

    void aStagedUpdateWhoseFolderIsGoneIsNotReady()
    {
        World w;
        {
            Flow first(&w.settings, &w.port, w.places);
            first.begin();
            first.check(false);
            w.port.answer({ release(QStringLiteral("2.2.1")) });
            w.port.finishStage();
        }
        QDir(QDir(w.places.stagingRoot).filePath(QStringLiteral("2.2.1"))).removeRecursively();
        Flow second(&w.settings, &w.port, w.places);
        second.begin();
        QVERIFY(second.state() != Flow::State::Ready);
    }

    // No PortalUpdate.exe (an install older than 2.2.0): the old updater checks and installs, the whole
    // version, with Portal closed.
    void theOldUpdaterWhenPortalUpdateIsMissing()
    {
        World w(false, true);
        Flow flow(&w.settings, &w.port, w.places);
        QCOMPARE(flow.way(), Flow::Way::OldUpdater);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        // Auto on cannot fetch in the background without PortalUpdate.exe.
        QCOMPARE(flow.state(), Flow::State::Out);
        QCOMPARE(w.port.stages, 0);

        flow.setGame(Flow::Game::Running);
        flow.fetch();
        QVERIFY(w.port.started.isEmpty());
        QVERIFY(flow.restartArmed());
        flow.setGame(Flow::Game::None);
        QCOMPARE(w.port.started.size(), 1);
        QCOMPARE(w.port.started.at(0),
                 (QStringList{ w.places.prismUpdater, QStringLiteral("--dir"), QDir::toNativeSeparators(w.places.dataDir),
                               QStringLiteral("--install-version"), QStringLiteral("2.2.1") }));
        QCOMPARE(w.port.quits, 1);
    }

    void theOldUpdaterOnBeta()
    {
        World w(false, true);
        w.places.tester = true;
        w.settings.setChannel(QStringLiteral("beta"));
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        QVERIFY(w.port.askedBeta);
        w.port.answer({ release(QStringLiteral("2.2.1-beta1"), true) });
        flow.fetch();
        QCOMPARE(w.port.started.at(0).constLast(), QStringLiteral("--pre-release"));
    }

    void nothingWithoutAWay()
    {
        World w(false, false);
        Flow flow(&w.settings, &w.port, w.places);
        QCOMPARE(flow.way(), Flow::Way::None);
        flow.begin();
        flow.check(true);
        QCOMPARE(w.port.asked, 0);
        QCOMPARE(flow.state(), Flow::State::Idle);
    }

    // LastCheck is shared: right after the installer looked, Portal does not look again.
    void aRecentCheckByTheInstallerIsTrusted()
    {
        World w;
        w.settings.setLastCheck(w.port.clock - 300);
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        QCOMPARE(flow.state(), Flow::State::Current);
        QTest::qWait(50);
        QCOMPARE(w.port.asked, 0);
    }

    // 2.3.0 came out half an hour after a look, and Portal opened again without noticing it.
    void everyStartLooksAgain()
    {
        World w;
        w.settings.setLastCheck(w.port.clock - 1800);
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        QTRY_COMPARE_WITH_TIMEOUT(w.port.asked, 1, 3000);
    }

    void aRecentCheckOfOurOwnIsRemembered()
    {
        World w;
        w.settings.setAutoUpdate(false);
        {
            Flow first(&w.settings, &w.port, w.places);
            first.begin();
            first.check(false);
            w.port.answer({ release(QStringLiteral("2.2.1")) });
            QCOMPARE(first.state(), Flow::State::Out);
        }
        w.port.clock += 300;
        Flow second(&w.settings, &w.port, w.places);
        second.begin();
        QCOMPARE(second.state(), Flow::State::Out);
        QCOMPARE(second.release().version, QStringLiteral("2.2.1"));
        QCOMPARE(w.port.asked, 1);
    }

    // Fetched in an earlier start that ended without putting it in, as when Windows shut down.
    void whatWaitsIsSaidAtStart()
    {
        World w;
        {
            Flow first(&w.settings, &w.port, w.places);
            first.begin();
            first.check(false);
            w.port.answer({ release(QStringLiteral("2.2.1")) });
            w.port.finishStage();
        }
        Flow next(&w.settings, &w.port, w.places);
        QSignalSpy said(&next, &Flow::announce);
        w.port.startState = QStringLiteral("starting");
        next.begin();
        QCOMPARE(next.state(), Flow::State::Ready);
        QCOMPARE(said.count(), 0);
        w.port.startState = QStringLiteral("open");
        QTRY_COMPARE_WITH_TIMEOUT(said.count(), 1, 3000);
        QCOMPARE(said.at(0).at(0).toString(), QStringLiteral("ready"));
    }

    void stableNeverTakesAPreview()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(true);
        QVERIFY(!w.port.askedBeta);
        w.port.answer({ release(QStringLiteral("2.3.0-beta1"), true) });
        QCOMPARE(flow.state(), Flow::State::Current);
    }

    // The channel can be left on beta from before there were testers, or be set by hand.
    void withoutTheBadgeThereAreNoEarlyVersions()
    {
        World w;
        w.settings.setChannel(QStringLiteral("beta"));
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(true);
        QVERIFY(!w.port.askedBeta);
        w.port.answer({ release(QStringLiteral("2.3.0-beta.1"), true), release(QStringLiteral("2.3.0-worlds.1"), true) });
        QCOMPARE(flow.state(), Flow::State::Current);
        QVERIFY(flow.tests().isEmpty());
    }

    // The suffix decides, also when nobody marked the release as an early one.
    void anUnmarkedEarlyVersionIsOneToo()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(true);
        w.port.answer({ release(QStringLiteral("2.3.0-worlds.1"), false) });
        QCOMPARE(flow.state(), Flow::State::Current);
    }

    void aTesterSeesWhichTestsThereAre()
    {
        World w;
        w.places.tester = true;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(true);
        QVERIFY(w.port.askedBeta);
        w.port.answer({ release(QStringLiteral("2.4.0-worlds.1"), true), release(QStringLiteral("2.4.0-worlds.2"), true),
                        release(QStringLiteral("2.4.0-beta.1"), true), release(QStringLiteral("2.2.0-old.4"), true), release(QStringLiteral("2.2.1")) });
        // Nothing is chosen, so only the finished version comes; a test that ended with it is not listed.
        QCOMPARE(flow.release().version, QStringLiteral("2.2.1"));
        QStringList names;
        for (const Release& one : flow.tests())
            names.append(one.version);
        names.sort();
        QCOMPARE(names, (QStringList{ QStringLiteral("2.4.0-beta.1"), QStringLiteral("2.4.0-worlds.2") }));
    }

    // What was found a moment ago is kept, the list of tests is not.
    void aTesterLooksAtEveryStart()
    {
        for (const bool tester : { false, true }) {
            World w;
            w.places.tester = tester;
            w.settings.setLastCheck(w.port.clock - 60);
            Flow flow(&w.settings, &w.port, w.places);
            flow.begin();
            if (tester) {
                QTRY_COMPARE_WITH_TIMEOUT(w.port.asked, 1, 3000);
            } else {
                QTest::qWait(50);
                QCOMPARE(w.port.asked, 0);
            }
        }
    }

    void onlyTheChosenTestComes()
    {
        World w;
        w.places.tester = true;
        w.places.picked = { QStringLiteral("worlds") };
        w.settings.setChannel(QStringLiteral("beta"));
        w.settings.setAutoUpdate(false);
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(true);
        w.port.answer({ release(QStringLiteral("2.5.0-beta.3"), true), release(QStringLiteral("2.4.0-worlds.2"), true), release(QStringLiteral("2.2.1")) });
        QCOMPARE(flow.release().version, QStringLiteral("2.4.0-worlds.2"));
        // Every early version: the newest of all.
        flow.follow({});
        w.port.answer({ release(QStringLiteral("2.5.0-beta.3"), true), release(QStringLiteral("2.4.0-worlds.2"), true), release(QStringLiteral("2.2.1")) });
        QCOMPARE(flow.release().version, QStringLiteral("2.5.0-beta.3"));
    }

    // From one test to another of the same version, whichever name comes first in the alphabet; and out of it with the finished one.
    void aTesterMovesBetweenTests()
    {
        World w;
        w.places.tester = true;
        w.places.running = QStringLiteral("2.4.0-worlds.2");
        w.places.picked = { QStringLiteral("beta") };
        w.settings.setChannel(QStringLiteral("beta"));
        w.settings.setAutoUpdate(false);
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(true);
        w.port.answer({ release(QStringLiteral("2.4.0-beta.1"), true), release(QStringLiteral("2.4.0-worlds.3"), true) });
        QCOMPARE(flow.release().version, QStringLiteral("2.4.0-beta.1"));
        flow.check(true);
        w.port.answer({ release(QStringLiteral("2.4.0-beta.1"), true), release(QStringLiteral("2.4.0")) });
        QCOMPARE(flow.release().version, QStringLiteral("2.4.0"));
        // An older version is never put over a newer one.
        flow.check(true);
        w.port.answer({ release(QStringLiteral("2.3.0-beta.9"), true) });
        QCOMPARE(flow.state(), Flow::State::Current);
    }

    // The names of two tests say nothing about which is newer: the day they came out does.
    void ofTwoTestsTheLastOneOutComes()
    {
        const auto out = [](const char* version, const char* day) {
            Release one = release(QString::fromLatin1(version), true);
            one.published = QString::fromLatin1(day) + QStringLiteral("T12:00:00Z");
            return one;
        };
        for (const bool every : { true, false }) {
            World w;
            w.places.tester = true;
            w.places.running = QStringLiteral("2.4.0-worlds.1");
            if (!every)
                w.places.picked = { QStringLiteral("beta"), QStringLiteral("worlds") };
            w.settings.setChannel(QStringLiteral("beta"));
            w.settings.setAutoUpdate(false);
            Flow flow(&w.settings, &w.port, w.places);
            flow.begin();
            flow.check(true);
            w.port.answer({ out("2.4.0-beta.6", "2026-12-22"), out("2.4.0-worlds.1", "2026-12-20"), out("2.4.0-skins.9", "2026-12-23") });
            QCOMPARE(flow.release().version, every ? QStringLiteral("2.4.0-skins.9") : QStringLiteral("2.4.0-beta.6"));
            // Nothing goes back to a test that came out before the one that runs.
            flow.check(true);
            w.port.answer({ out("2.4.0-beta.6", "2026-12-19"), out("2.4.0-worlds.1", "2026-12-20") });
            QCOMPARE(flow.state(), Flow::State::Current);
        }
    }

    // The badge came while the first look, for finished versions, was under way.
    void theBadgeDuringALookIsNotMissed()
    {
        World w;
        w.settings.setChannel(QStringLiteral("beta"));
        w.settings.setAutoUpdate(false);
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        QVERIFY(!w.port.askedBeta);
        flow.setTester(true);
        QCOMPARE(w.port.asked, 1);
        w.port.answer({ release(QStringLiteral("2.4.0-beta.1"), true) });
        QCOMPARE(w.port.asked, 2);
        QVERIFY(w.port.askedBeta);
        w.port.answer({ release(QStringLiteral("2.4.0-beta.1"), true) });
        QCOMPARE(flow.release().version, QStringLiteral("2.4.0-beta.1"));
    }

    // Somebody on finished versions sees what there is to test as soon as they have the badge, and with an update waiting.
    void aNewTesterSeesTheTests()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        w.port.finishStage();
        QCOMPARE(flow.state(), Flow::State::Ready);
        flow.setTester(true);
        w.port.answer({ release(QStringLiteral("2.2.1")), release(QStringLiteral("2.4.0-worlds.1"), true) });
        QCOMPARE(flow.tests().size(), 1);
        QCOMPARE(flow.state(), Flow::State::Ready);
        QCOMPARE(flow.release().version, QStringLiteral("2.2.1"));
    }

    void losingTheBadgeDropsTheEarlyVersion()
    {
        World w;
        w.places.tester = true;
        w.settings.setChannel(QStringLiteral("beta"));
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.4.0-beta.1"), true) });
        w.port.finishStage();
        QCOMPARE(flow.state(), Flow::State::Ready);
        flow.setTester(false);
        QVERIFY(!w.port.askedBeta);
        w.port.answer({ release(QStringLiteral("2.4.0-beta.1"), true) });
        QCOMPARE(flow.state(), Flow::State::Current);
        flow.closing();
        QVERIFY(w.port.started.isEmpty());
    }

    void aTestIsNamedByItsSuffix()
    {
        QCOMPARE(testOf(QStringLiteral("2.4.0-worlds.3")), QStringLiteral("worlds"));
        QCOMPARE(testOf(QStringLiteral("v2.4.0-beta.1")), QStringLiteral("beta"));
        QCOMPARE(testOf(QStringLiteral("2.2.1-beta1")), QStringLiteral("beta"));
        QVERIFY(testOf(QStringLiteral("2.4.0")).isEmpty());
        QVERIFY(testOf(QStringLiteral("nonsense")).isEmpty());
    }

    void switchingChannelLooksAgain()
    {
        World w;
        w.places.tester = true;
        w.settings.setAutoUpdate(false);
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(true);
        w.port.answer({});
        QCOMPARE(flow.state(), Flow::State::Current);
        w.settings.setChannel(QStringLiteral("beta"));
        QCOMPARE(w.port.asked, 2);
        QVERIFY(w.port.askedBeta);
        w.port.answer({ release(QStringLiteral("2.3.0-beta1"), true) });
        QCOMPARE(flow.state(), Flow::State::Out);
    }

    void aFailedCheckByHandSaysWhy()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(true);
        w.port.answer({}, QStringLiteral("GitHub could not be reached."));
        QCOMPARE(flow.state(), Flow::State::Failed);
        QCOMPARE(flow.error(), QStringLiteral("GitHub could not be reached."));
        QCOMPARE(w.settings.lastCheck(), 0);
        // A quiet failure says nothing.
        World quiet;
        Flow other(&quiet.settings, &quiet.port, quiet.places);
        other.begin();
        other.check(false);
        quiet.port.answer({}, QStringLiteral("offline"));
        QCOMPARE(other.state(), Flow::State::Idle);
    }

    // An update that waits still goes in when a check by hand has no answer yet, or fails.
    void aCheckByHandKeepsTheStagedUpdate()
    {
        {
            World w;
            Flow flow(&w.settings, &w.port, w.places);
            flow.begin();
            flow.check(false);
            w.port.answer({ release(QStringLiteral("2.2.1")) });
            w.port.finishStage();
            flow.check(true);
            QCOMPARE(flow.state(), Flow::State::Checking);
            flow.closing();
            QCOMPARE(w.port.started.size(), 1);
        }
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        w.port.finishStage();
        flow.check(true);
        w.port.answer({}, QStringLiteral("GitHub could not be reached."));
        QCOMPARE(flow.state(), Flow::State::Ready);
        QCOMPARE(flow.error(), QStringLiteral("GitHub could not be reached."));
        flow.closing();
        QCOMPARE(w.port.started.size(), 1);
    }

    void aFailedBackgroundFetchOffersUpdate()
    {
        World w;
        Flow flow(&w.settings, &w.port, w.places);
        flow.begin();
        flow.check(false);
        w.port.answer({ release(QStringLiteral("2.2.1")) });
        w.port.finishStage(QStringLiteral("A file did not match the release."));
        QCOMPARE(flow.state(), Flow::State::Out);
        flow.fetch();
        QCOMPARE(w.port.stages, 2);
        QVERIFY(!w.port.stagedInBackground);
        w.port.finishStage(QStringLiteral("A file did not match the release."));
        QCOMPARE(flow.state(), Flow::State::Failed);
    }

    // ---- the shared switch

    void releaseNotesAreReadAsWords()
    {
        const Notes notes = readNotes(QStringLiteral("Biggest update so far. You get a *profile*.\r\n\r\n## Added\r\n\r\n- **Profiles** with your skin\r\n  and hours. <!-- go:friends -->\r\n"
                                                     "- A [link](https://example.com/a) and `code`.\r\n- Space. <!-- go:settings/storage -->\r\n\r\n## Fixed\r\n\r\n- One.\r\n\r\nI haven't tested the Mac.\r\n\r\n"
                                                     "<!--\r\n  Release notes go above this comment\r\n-->\r\n\r\n## Download and install\r\n\r\nPick one.\r\n\r\n<!--\r\nsha256 a b\r\n-->\r\n"));
        QCOMPARE(notes.intro, QStringLiteral("Biggest update so far. You get a profile."));
        QCOMPARE(notes.sections.size(), 2);
        QCOMPARE(notes.sections.at(0).title, QStringLiteral("Added"));
        const QList<NoteLine>& added = notes.sections.at(0).lines;
        QCOMPARE(added.size(), 3);
        QCOMPARE(added.at(0).lead, QStringLiteral("Profiles"));
        QCOMPARE(added.at(0).text, QStringLiteral("with your skin and hours."));
        QCOMPARE(added.at(0).go, QStringLiteral("friends"));
        QVERIFY(added.at(0).item);
        QCOMPARE(added.at(1).text, QStringLiteral("A link and code."));
        QVERIFY(added.at(1).go.isEmpty());
        QCOMPARE(added.at(2).go, QStringLiteral("settings/storage"));
        QCOMPARE(notes.sections.at(1).lines.size(), 2);
        QVERIFY(!notes.sections.at(1).lines.at(1).item);
        QVERIFY(readNotes(QStringLiteral("## Download and install\n\nPick one.")).empty());
        QVERIFY(readNotes(QString()).empty());
    }

    void whatsNewCoversEveryVersionSkipped()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("whatsnew.json"));
        const auto release = [](const char* version, const char* words, bool prerelease = false) {
            Release r;
            r.version = QString::fromLatin1(version);
            r.notes = QString::fromLatin1(words);
            r.prerelease = prerelease;
            return r;
        };
        const auto versions = [](const QList<KeptNotes>& all) {
            QStringList out;
            for (const KeptNotes& one : all)
                out.append(one.version);
            return out.join(QLatin1Char(' '));
        };
        {
            WhatsNew kept(file);
            // The very first start says nothing.
            kept.ran(QStringLiteral("2.1.0"), true);
            QVERIFY(!kept.waiting(QStringLiteral("2.1.0")));
            kept.learn({ release("2.1.0", "one"), release("2.3.0", "four"), release("2.2.0", "two"), release("2.2.1", "three"), release("2.4.0-beta1", "five", true), release("2.0.0", "zero"), release("2.0.1", "") }, false);
            QCOMPARE(versions(kept.between(QStringLiteral("2.1.0"), QStringLiteral("2.3.0"))), QStringLiteral("2.3.0 2.2.1 2.2.0"));
            QVERIFY(kept.between(QStringLiteral("2.1.0"), QStringLiteral("2.5.0")).isEmpty());
            QCOMPARE(versions(kept.upTo(QStringLiteral("2.1.0"))), QStringLiteral("2.1.0 2.0.0"));
        }
        {
            // Another start, now on the new version.
            WhatsNew kept(file);
            kept.ran(QStringLiteral("2.3.0"), true);
            QVERIFY(kept.waiting(QStringLiteral("2.3.0")));
            QCOMPARE(kept.from(), QStringLiteral("2.1.0"));
            QCOMPARE(versions(kept.since(QStringLiteral("2.3.0"))), QStringLiteral("2.3.0 2.2.1 2.2.0"));
            kept.said();
        }
        {
            WhatsNew kept(file);
            kept.ran(QStringLiteral("2.3.0"), true);
            QVERIFY(!kept.waiting(QStringLiteral("2.3.0")));
            QCOMPARE(kept.since(QStringLiteral("2.3.0")).size(), 3);
            // Going back is no news, and what the newer one brought is out of the way.
            kept.ran(QStringLiteral("2.2.0"), true);
            QVERIFY(!kept.waiting(QStringLiteral("2.2.0")));
            QVERIFY(kept.since(QStringLiteral("2.2.0")).isEmpty());
        }
        {
            // An update whose notes are not known yet waits for them.
            WhatsNew kept(dir.filePath(QStringLiteral("other.json")));
            kept.went(QStringLiteral("2.3.0"), QStringLiteral("2.4.0"));
            QVERIFY(!kept.waiting(QStringLiteral("2.4.0")));
            kept.learn({ release("2.4.0", "six") }, false);
            QVERIFY(kept.waiting(QStringLiteral("2.4.0")));
        }
        {
            // A file from a newer Portal is read and left alone.
            const QString newerFile = dir.filePath(QStringLiteral("newer.json"));
            const QByteArray bytes(R"({"v":2,"ran":"2.3.0","notes":[{"version":"2.3.0","notes":"x"}],"more":1})");
            QFile out(newerFile);
            QVERIFY(out.open(QIODevice::WriteOnly));
            out.write(bytes);
            out.close();
            WhatsNew kept(newerFile);
            QCOMPARE(kept.upTo(QStringLiteral("2.3.0")).size(), 1);
            kept.learn({ release("2.4.0", "six") }, false);
            QVERIFY(out.open(QIODevice::ReadOnly));
            QCOMPARE(out.readAll(), bytes);
        }
    }

    void theOldSwitchMovesOnce()
    {
        QTemporaryDir dir;
        const QString cfg = dir.filePath(QStringLiteral("portallauncher_update.cfg"));
        {
            QSettings old(cfg, QSettings::IniFormat);
            old.setValue(QStringLiteral("auto_check"), false);
        }
        MemoryUpdateSettings settings;
        QVERIFY(moveOldSwitch(settings, cfg, true));
        QVERIFY(!settings.autoUpdate());
        QCOMPARE(settings.channel(), QStringLiteral("beta"));
        settings.setAutoUpdate(true);
        QVERIFY(!moveOldSwitch(settings, cfg, true));
        QVERIFY(settings.autoUpdate());

        // Whatever the installer wrote stands.
        QTemporaryDir other;
        const QString cfg2 = other.filePath(QStringLiteral("portallauncher_update.cfg"));
        {
            QSettings old(cfg2, QSettings::IniFormat);
            old.setValue(QStringLiteral("auto_check"), false);
        }
        MemoryUpdateSettings written;
        written.setAutoUpdate(true);
        QVERIFY(!moveOldSwitch(written, cfg2, false));
        QVERIFY(written.autoUpdate());
        // A fresh data folder has nothing to move.
        MemoryUpdateSettings fresh;
        QVERIFY(!moveOldSwitch(fresh, dir.filePath(QStringLiteral("none.cfg")), true));
        QVERIFY(fresh.autoUpdate());
    }

    // Without a registry the choices are in a file, and are still there at the next start.
    void theFileKeepsWhatWasChosen()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("portallauncher_update.cfg"));
        {
            FileUpdateSettings settings(file);
            QVERIFY(settings.autoUpdate());
            QVERIFY(!settings.autoWritten());
            QCOMPARE(settings.channel(), QStringLiteral("stable"));
            settings.setChannel(QStringLiteral("beta"));
            settings.setLastCheck(1790000000);
        }
        {
            FileUpdateSettings settings(file);
            QCOMPARE(settings.channel(), QStringLiteral("beta"));
            QCOMPARE(settings.lastCheck(), qint64(1790000000));
            QVERIFY(!settings.autoWritten());
            settings.setAutoUpdate(false);
            settings.setPinned(QStringLiteral("2.2.0"));
        }
        FileUpdateSettings settings(file);
        QVERIFY(!settings.autoUpdate());
        QVERIFY(settings.autoWritten());
        QCOMPARE(settings.pinned(), QStringLiteral("2.2.0"));
    }

#ifdef Q_OS_WIN
    // The real registry, under a key of the test's own.
    void theRegistryIsOneTruth()
    {
        const QString key = QStringLiteral("Software\\PortalLauncherTest\\") + QUuid::createUuid().toString(QUuid::WithoutBraces);
        // The installer makes the key; the launcher only ever opens it to watch.
        HKEY made = nullptr;
        QCOMPARE(RegCreateKeyExW(HKEY_CURRENT_USER, key.toStdWString().c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &made, nullptr),
                 LSTATUS(ERROR_SUCCESS));
        RegCloseKey(made);
        {
            RegistryUpdateSettings here(key);
            QVERIFY(here.watching());
            QVERIFY(here.autoUpdate());
            QVERIFY(!here.autoWritten());
            QCOMPARE(here.channel(), QStringLiteral("stable"));
            QVERIFY(here.pinned().isEmpty());

            RegistryUpdateSettings installer(key);
            QSignalSpy moved(&here, &UpdateSettings::changed);
            installer.setAutoUpdate(false);
            installer.setPinned(QStringLiteral("2.1.0"));
            installer.setLastCheck(1'800'000'123);
            // Windows says so to the other one, without anybody asking it to read again.
            QTRY_VERIFY_WITH_TIMEOUT(!here.autoUpdate() && here.pinned() == QStringLiteral("2.1.0"), 5000);
            QVERIFY(moved.count() >= 1);
            QVERIFY(here.autoWritten());
            QCOMPARE(here.lastCheck(), qint64(1'800'000'123));

            installer.setPinned(QString());
            QTRY_VERIFY_WITH_TIMEOUT(here.pinned().isEmpty(), 5000);

            // A value the installer writes as text for the channel, and anything odd, reads as stable.
            const std::wstring sub = key.toStdWString();
            const wchar_t beta[] = L"beta";
            RegSetKeyValueW(HKEY_CURRENT_USER, sub.c_str(), L"Channel", REG_SZ, beta, sizeof(beta));
            QTRY_COMPARE_WITH_TIMEOUT(here.channel(), QStringLiteral("beta"), 5000);
            const wchar_t odd[] = L"nightly";
            RegSetKeyValueW(HKEY_CURRENT_USER, sub.c_str(), L"Channel", REG_SZ, odd, sizeof(odd));
            QTRY_COMPARE_WITH_TIMEOUT(here.channel(), QStringLiteral("stable"), 5000);

            // An uninstall takes the key away: watching it never makes it again.
            QSignalSpy gone(&here, &UpdateSettings::changed);
            QCOMPARE(RegDeleteTreeW(HKEY_CURRENT_USER, sub.c_str()), LSTATUS(ERROR_SUCCESS));  // the key and all in it
            QTRY_VERIFY_WITH_TIMEOUT(gone.count() >= 1, 5000);
            QTest::qWait(300);
            HKEY back = nullptr;
            QCOMPARE(RegOpenKeyExW(HKEY_CURRENT_USER, sub.c_str(), 0, KEY_READ, &back), LSTATUS(ERROR_FILE_NOT_FOUND));
        }
        RegDeleteTreeW(HKEY_CURRENT_USER, key.toStdWString().c_str());
    }
#endif

    // ---- the lab's feed of fake releases (SelfUpdateLab.h), through the port the lab uses

    void theLabFeedStagesAFakeRelease()
    {
        QTemporaryDir dir;
        const QString feed = dir.filePath(QStringLiteral("feed"));
        const QString install = dir.filePath(QStringLiteral("install"));
        QDir().mkpath(feed + QStringLiteral("/2.2.1/files/bin"));
        QDir().mkpath(install);
        QFile helper(install + QStringLiteral("/PortalUpdate.exe"));
        QVERIFY(helper.open(QIODevice::WriteOnly));
        helper.close();

        // Two files: one the install already has, one it does not.
        const QByteArray same(4096, 'a');
        const QByteArray fresh(600 * 1024, 'b');
        const auto put = [](const QString& path, const QByteArray& bytes) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(bytes);
        };
        put(feed + QStringLiteral("/2.2.1/files/same.txt"), same);
        put(install + QStringLiteral("/same.txt"), same);
        put(feed + QStringLiteral("/2.2.1/files/bin/fresh.bin"), fresh);
        const auto sha = [](const QByteArray& bytes) {
            return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        };
        const QJsonObject manifest{ { QStringLiteral("version"), QStringLiteral("2.2.1") },
                                    { QStringLiteral("files"),
                                      QJsonArray{ QJsonObject{ { QStringLiteral("path"), QStringLiteral("same.txt") },
                                                               { QStringLiteral("size"), same.size() },
                                                               { QStringLiteral("sha256"), sha(same) } },
                                                  QJsonObject{ { QStringLiteral("path"), QStringLiteral("bin/fresh.bin") },
                                                               { QStringLiteral("size"), fresh.size() },
                                                               { QStringLiteral("sha256"), sha(fresh) } } } } };
        put(feed + QStringLiteral("/2.2.1/portal-files.json"), QJsonDocument(manifest).toJson());
        const QJsonArray releases{ QJsonObject{ { QStringLiteral("version"), QStringLiteral("2.2.1") },
                                                { QStringLiteral("published"), QStringLiteral("2026-12-20T12:00:00Z") },
                                                { QStringLiteral("notes"), QStringLiteral("Fake.") } },
                                   QJsonObject{ { QStringLiteral("version"), QStringLiteral("2.3.0-beta1") },
                                                { QStringLiteral("prerelease"), true } } };
        put(feed + QStringLiteral("/releases.json"), QJsonDocument(releases).toJson());
        // Slow enough to be stopped half way: 600 KB at 1 MB a second.
        qputenv("PORTAL_UPDATE_FEED_SPEED", "1048576");

        FeedPort port(install, install + QStringLiteral("/PortalUpdate.exe"), QString(), dir.filePath(QStringLiteral("data")), feed);
        QList<Release> found;
        bool answered = false;
        port.releases(false, [&](const QList<Release>& list, const QString& error) {
            QVERIFY2(error.isEmpty(), qPrintable(error));
            found = list;
            answered = true;
        });
        QTRY_VERIFY_WITH_TIMEOUT(answered, 5000);
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.at(0).version, QStringLiteral("2.2.1"));

        const QString staging = dir.filePath(QStringLiteral("install/.portal-update/2.2.1"));
        bool finished = false;
        bool wasStopped = false;
        QString problem;
        qint64 seen = 0;
        const auto run = [&] {
            finished = false;
            port.stage(
                found.at(0), staging, true, [&](const Progress& p) { seen = p.done; },
                [&](const QString& error, bool stopped) {
                    problem = error;
                    wasStopped = stopped;
                    finished = true;
                });
        };
        run();
        QTRY_VERIFY_WITH_TIMEOUT(seen > 0, 5000);
        port.stop();
        QTRY_VERIFY_WITH_TIMEOUT(finished, 5000);
        QVERIFY(wasStopped);
        QVERIFY(!port.complete(staging));

        // Picked up where it stopped, and finished.
        qputenv("PORTAL_UPDATE_FEED_SPEED", "104857600");
        run();
        QTRY_VERIFY_WITH_TIMEOUT(finished, 10000);
        QVERIFY2(problem.isEmpty(), qPrintable(problem));
        QVERIFY(!wasStopped);
        QVERIFY(port.complete(staging));
        // Laid out the way the engine lays out a staging folder: stage.json, and files/<path>.
        QFile staged(staging + QStringLiteral("/files/bin/fresh.bin"));
        QVERIFY(staged.open(QIODevice::ReadOnly));
        QCOMPARE(staged.readAll(), fresh);
        // What the install already had is not fetched.
        QVERIFY(!QFile::exists(staging + QStringLiteral("/files/same.txt")));
        qunsetenv("PORTAL_UPDATE_FEED_SPEED");
    }
};

QTEST_GUILESS_MAIN(SelfUpdateTest)

#include "SelfUpdate_test.moc"
