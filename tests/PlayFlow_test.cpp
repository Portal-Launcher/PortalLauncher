// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTest>

#include "LaunchController.h"
#include "playflow/GameWindow.h"
#include "playflow/LaunchCheck.h"
#include "playflow/PastedThing.h"
#include "playflow/PlayRun.h"
#include "playflow/ProtocolKey.h"
#include "tasks/Task.h"
#include "ui/shell/ShellLibrary.h"

using namespace PlayFlow;

namespace {

// A task the test finishes by hand. Abort ends it at once, the way a download does.
class HandTask : public Task {
    Q_OBJECT
   public:
    bool stoppable = true;
    void succeed() { emitSucceeded(); }
    void fail(const QString& why, const QString& fix = {})
    {
        m_failFix = fix;
        emitFailed(why);
    }
    bool abort() override
    {
        if (!stoppable || !isRunning())
            return false;
        emitAborted();
        return true;
    }

   protected:
    void executeTask() override {}
};

Facts fine()
{
    Facts facts;
    facts.account = QStringLiteral("ready");
    facts.accountName = QStringLiteral("Steve");
    facts.maxMemory = 4096;
    facts.availableMemory = 16000;
    facts.totalMemory = 32000;
    return facts;
}

// Everything a run can be given, with the counts a test looks at afterwards.
struct Rig {
    Facts facts = fine();
    QVariantList people;
    HandTask* shared = nullptr;
    QStringList sharedLog;
    QString sharedWhy;
    QString sharedStop;
    QString sharedRefused;
    PlayRun::Asker asker;
    HandTask* push = nullptr;
    HandTask* signIn = nullptr;
    std::function<void()> afterSignIn;
    HandTask* game = nullptr;
    QString startWhy;
    int starts = 0;
    QString startedWith;

    PlayRun::Hooks hooks()
    {
        PlayRun::Hooks out;
        out.facts = [this] { return facts; };
        out.accounts = [this] { return people; };
        out.sharedUpdate = [this](const PlayRun::Asker& ask) {
            asker = ask;
            PlayRun::Shared result;
            result.task = shared;
            result.changes = [this] { return sharedLog; };
            result.trouble = [this] { return sharedWhy; };
            result.mustNotPlay = [this] { return sharedStop; };
            result.refused = sharedRefused;
            return result;
        };
        out.sharedPush = [this]() -> Task* { return push; };
        out.signIn = [this](const QString&) -> Task* {
            Task* check = signIn;
            signIn = nullptr;
            return check;
        };
        out.start = [this](const QString& accountId, QString* why) -> Task* {
            starts++;
            startedWith = accountId;
            if (!game) {
                *why = startWhy;
                return nullptr;
            }
            game->start();
            return game;
        };
        return out;
    }
};

QString choiceKeys(const QVariantMap& question)
{
    QStringList keys;
    for (const QVariant& choice : question.value("choices").toList())
        keys.append(choice.toMap().value("key").toString());
    return keys.join(',');
}

}  // namespace

class PlayFlowTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- what a launch asks before it starts ----

    void aHealthyStartGoesStraightThrough()
    {
        QVERIFY(firstStop(fine()).go());
        QVERIFY(accountStop(fine()).go());
    }

    void noAccountSaysSignInToPlay()
    {
        Facts facts = fine();
        facts.account = QStringLiteral("none");
        const Stop stop = firstStop(facts);
        QCOMPARE(stop.kind, Stop::Kind::Block);
        QCOMPARE(stop.word, QStringLiteral("Sign in to play"));
        QCOMPARE(stop.fix, QStringLiteral("signIn"));
        QCOMPARE(accountStop(facts).what, QStringLiteral("signIn"));
        // Offline play needs no account.
        facts.offline = true;
        QVERIFY(firstStop(facts).go());
    }

    void anExpiredSignInIsSaidBeforeThePress()
    {
        Facts facts = fine();
        facts.account = QStringLiteral("expired");
        const Stop stop = accountStop(facts);
        QCOMPARE(stop.kind, Stop::Kind::Block);
        QCOMPARE(stop.word, QStringLiteral("Sign in again"));
        QCOMPARE(stop.fix, QStringLiteral("signInAgain"));
        QVERIFY(stop.detail.contains(QStringLiteral("Steve")));
    }

    void anAccountWithoutTheGameCannotPlay()
    {
        Facts facts = fine();
        facts.account = QStringLiteral("noGame");
        QCOMPARE(firstStop(facts).what, QStringLiteral("noGame"));
    }

    void theChecksComeInOrder()
    {
        Facts facts = fine();
        facts.account = QStringLiteral("none");
        facts.javaChosenByHand = true;
        facts.javaFound = false;
        facts.runningElsewhere = true;
        QCOMPARE(firstStop(facts).what, QStringLiteral("running"));
        facts.runningElsewhere = false;
        QCOMPARE(firstStop(facts).what, QStringLiteral("signIn"));
        facts.account = QStringLiteral("ready");
        QCOMPARE(firstStop(facts).what, QStringLiteral("java"));
        QCOMPARE(firstStop(facts).fix, QStringLiteral("java"));
        facts.javaFound = true;
        facts.maxMemory = 16384;
        facts.availableMemory = 2048;
        QCOMPARE(firstStop(facts).what, QStringLiteral("memory"));
        QCOMPARE(firstStop(facts).kind, Stop::Kind::Ask);
        facts.packUpdateWaiting = true;
        facts.packUpdateOnPlay = true;
        facts.packTo = QStringLiteral("2.0");
        QCOMPARE(firstStop(facts, { QStringLiteral("memory") }).what, QStringLiteral("packUpdate"));
        QVERIFY(firstStop(facts, { QStringLiteral("memory"), QStringLiteral("packUpdate") }).go());
        // A pack that did not ask to be offered its update on Play starts as it is.
        facts.packUpdateOnPlay = false;
        QVERIFY(firstStop(facts, { QStringLiteral("memory") }).go());
    }

    void javaThatTheLauncherFindsItselfIsNotChecked()
    {
        Facts facts = fine();
        facts.javaChosenByHand = false;
        facts.javaFound = false;
        QVERIFY(firstStop(facts).go());
    }

    void memoryFollowsTheLaunchStepsRule()
    {
        QVERIFY(!lowMemory(4096, 0));
        QVERIFY(!lowMemory(4096, 3000));
        QVERIFY(lowMemory(4096, 2800));
        Facts facts = fine();
        facts.maxMemory = 8192;
        facts.availableMemory = 1024;
        facts.warnLowMemory = false;
        QVERIFY(firstStop(facts).go());
    }

    void aChoiceOfAccountIsAsked()
    {
        Facts facts = fine();
        facts.account = QStringLiteral("choose");
        QCOMPARE(firstStop(facts).what, QStringLiteral("chooseAccount"));
        QVERIFY(firstStop(facts, { QStringLiteral("chooseAccount") }).go());
    }

    void failuresPointAtTheirFix()
    {
        QCOMPARE(fixForReason(QStringLiteral("Java path is not valid.")), QStringLiteral("java"));
        // What LaunchController says when the sign-in is what is missing.
        QCOMPARE(fixForReason(QStringLiteral("The sign-in for Steve has run out. Sign in again to play.")), QStringLiteral("signInAgain"));
        QCOMPARE(fixForReason(QStringLiteral("The sign-in for Steve was made for another launcher. Sign in again to play.")), QStringLiteral("signInAgain"));
        QCOMPARE(fixForReason(QStringLiteral("Not enough RAM available to launch this instance")), QStringLiteral("memory"));
        // A file's own name can hold any of the other words.
        QCOMPARE(fixForReason(QStringLiteral("Some game files are damaged: java-objc-bridge-1.1.jar.")), QStringLiteral("files"));
        QCOMPARE(fixForReason(QStringLiteral("Failed to download assets:\nHost not found")), QStringLiteral("files"));
        QCOMPARE(fixForReason(QStringLiteral("The program could not be found")), QString());
        QCOMPARE(fixForReason(QString()), QString());
    }

    // ---- the link and code recogniser ----

    void readsInviteLinks()
    {
        for (const QString& text : { QStringLiteral("https://modrinth.com/share/Abc123"), QStringLiteral("modrinth.com/share/Abc123"),
                                     QStringLiteral("  \"portal://pack/Abc123\"  "), QStringLiteral("portal:pack/Abc123") }) {
            const Pasted read = readPasted(text);
            QCOMPARE(read.kind, Pasted::Kind::Invite);
            QCOMPARE(read.id, QStringLiteral("Abc123"));
        }
    }

    void readsPortalLinks()
    {
        QCOMPARE(readPasted(QStringLiteral("portal://friend/ZambieD")).kind, Pasted::Kind::Friend);
        const Pasted instance = readPasted(QStringLiteral("portal://instance/All%20the%20Mods"));
        QCOMPARE(instance.kind, Pasted::Kind::Instance);
        QCOMPARE(instance.id, QStringLiteral("All the Mods"));
        QCOMPARE(readPasted(QStringLiteral("portal://instance/..")).kind, Pasted::Kind::None);
    }

    void readsModrinthLinks()
    {
        Pasted read = readPasted(QStringLiteral("modrinth://modpack/fabulously-optimized"));
        QCOMPARE(read.kind, Pasted::Kind::Modpack);
        QCOMPARE(read.id, QStringLiteral("fabulously-optimized"));
        QCOMPARE(readPasted(QStringLiteral("modrinth://mod/sodium")).kind, Pasted::Kind::Project);
        read = readPasted(QStringLiteral("modrinth://version/AbCd1234"));
        QCOMPARE(read.kind, Pasted::Kind::Version);
        QCOMPARE(read.id, QStringLiteral("AbCd1234"));

        read = readPasted(QStringLiteral("https://modrinth.com/modpack/cobblemon-fabric"));
        QCOMPARE(read.kind, Pasted::Kind::Modpack);
        read = readPasted(QStringLiteral("modrinth.com/mod/jade"));
        QCOMPARE(read.kind, Pasted::Kind::Project);
        QCOMPARE(read.type, QStringLiteral("mod"));
        read = readPasted(QStringLiteral("https://modrinth.com/shader/complementary-reimagined"));
        QCOMPARE(read.kind, Pasted::Kind::Project);
        QCOMPARE(read.type, QStringLiteral("shader"));
        read = readPasted(QStringLiteral("https://modrinth.com/mod/sodium/version/mc1.21.1-0.6.0"));
        QCOMPARE(read.kind, Pasted::Kind::Version);
        QCOMPARE(read.project, QStringLiteral("sodium"));
        QCOMPARE(read.id, QStringLiteral("mc1.21.1-0.6.0"));
        // Pages that are not a project.
        QCOMPARE(readPasted(QStringLiteral("https://modrinth.com/news")).kind, Pasted::Kind::None);
        QCOMPARE(readPasted(QStringLiteral("https://modrinth.com/user/ZambieD")).kind, Pasted::Kind::None);
    }

    void readsCurseForgePagesAndCodes()
    {
        Pasted read = readPasted(QStringLiteral("https://www.curseforge.com/minecraft/modpacks/all-the-mods-10"));
        QCOMPARE(read.kind, Pasted::Kind::CurseForge);
        QCOMPARE(read.type, QStringLiteral("modpack"));
        QCOMPARE(read.searchWords(), QStringLiteral("all the mods 10"));
        QCOMPARE(readPasted(QStringLiteral("curseforge.com/minecraft/mc-mods/jei")).type, QStringLiteral("mod"));

        // The site's Install button, and the launcher's own import link.
        read = readPasted(QStringLiteral("curseforge://install?addonId=925200&fileId=5864393"));
        QCOMPARE(read.kind, Pasted::Kind::CurseForgeId);
        QCOMPARE(read.id, QStringLiteral("925200"));
        QCOMPARE(read.file, QStringLiteral("5864393"));
        QCOMPARE(readPasted(QStringLiteral("prismlauncher://install?platform=curseforge&addonId=925200&fileId=1")).kind, Pasted::Kind::CurseForgeId);
        QCOMPARE(readPasted(QStringLiteral("curseforge://install?addonId=abc")).kind, Pasted::Kind::None);
        read = readPasted(QStringLiteral("prismlauncher://import?url=https%3A%2F%2Fexample.com%2Fpack.mrpack"));
        QCOMPARE(read.kind, Pasted::Kind::PackUrl);
        QCOMPARE(read.id, QStringLiteral("https://example.com/pack.mrpack"));
        // A sign-in coming back on the launcher's scheme is not something to open.
        QCOMPARE(readPasted(QStringLiteral("prismlauncher://oauth?code=abc")).kind, Pasted::Kind::None);

        read = readPasted(QStringLiteral("_Gqc7Mp8"));
        QCOMPARE(read.kind, Pasted::Kind::ShareCode);
        QVERIFY(read.inviteToo.isEmpty());
        read = readPasted(QStringLiteral("Abc123XY9"));
        QCOMPARE(read.kind, Pasted::Kind::ShareCode);
        // A token of only letters and digits could be either; the other reading comes along.
        QCOMPARE(read.inviteToo, QStringLiteral("Abc123XY9"));
        QVERIFY(shareCodeDownload(QStringLiteral("_Gqc7Mp8")).endsWith(QStringLiteral("/shared-profile/_Gqc7Mp8")));
    }

    void plainWordsAreNotCodes()
    {
        QVERIFY(!looksLikeShareCode(QStringLiteral("something")));
        QVERIFY(!looksLikeShareCode(QStringLiteral("shaders")));
        QVERIFY(!looksLikeShareCode(QStringLiteral("12345678")));
        QVERIFY(!looksLikeShareCode(QStringLiteral("_Gqc7")));
        QCOMPARE(readPasted(QStringLiteral("sodium")).kind, Pasted::Kind::None);
        QCOMPARE(readPasted(QStringLiteral("all the mods")).kind, Pasted::Kind::None);
        QCOMPARE(readPasted(QString()).kind, Pasted::Kind::None);
        QCOMPARE(readPasted(QStringLiteral("two\nlines")).kind, Pasted::Kind::None);
    }

    void readsFilesAndPackAddresses()
    {
#ifdef Q_OS_WIN
        Pasted read = readPasted(QStringLiteral("C:/Users/me/Downloads/Fabulously Optimized.mrpack"));
        QCOMPARE(read.kind, Pasted::Kind::PackFile);
        QCOMPARE(read.id, QStringLiteral("C:\\Users\\me\\Downloads\\Fabulously Optimized.mrpack"));
        QCOMPARE(readPasted(QStringLiteral("C:\\notes\\todo.txt")).kind, Pasted::Kind::None);
        QCOMPARE(readUrl(QUrl::fromLocalFile(QStringLiteral("C:/packs/pack.zip"))).kind, Pasted::Kind::PackFile);
        QCOMPARE(readUrl(QUrl::fromLocalFile(QStringLiteral("C:/packs/picture.png"))).kind, Pasted::Kind::None);
#else
        Pasted read = readPasted(QStringLiteral("/home/me/Downloads/Fabulously Optimized.mrpack"));
        QCOMPARE(read.kind, Pasted::Kind::PackFile);
        QCOMPARE(read.id, QStringLiteral("/home/me/Downloads/Fabulously Optimized.mrpack"));
        // The home folder the way a terminal writes it.
        read = readPasted(QStringLiteral("~/Downloads/pack.zip"));
        QCOMPARE(read.kind, Pasted::Kind::PackFile);
        QCOMPARE(read.id, QDir::home().filePath(QStringLiteral("Downloads/pack.zip")));
        QCOMPARE(readPasted(QStringLiteral("/home/me/notes/todo.txt")).kind, Pasted::Kind::None);
        // A drive letter is no path here.
        QCOMPARE(readPasted(QStringLiteral("C:/Users/me/Downloads/pack.mrpack")).kind, Pasted::Kind::None);
        QCOMPARE(readUrl(QUrl::fromLocalFile(QStringLiteral("/packs/pack.zip"))).kind, Pasted::Kind::PackFile);
        QCOMPARE(readUrl(QUrl::fromLocalFile(QStringLiteral("/packs/picture.png"))).kind, Pasted::Kind::None);
#endif
        read = readPasted(QStringLiteral("https://example.com/files/pack.mrpack"));
        QCOMPARE(read.kind, Pasted::Kind::PackUrl);
        QCOMPARE(readPasted(QStringLiteral("https://example.com/")).kind, Pasted::Kind::None);
        QCOMPARE(readPasted(QStringLiteral("ftp://example.com/pack.zip")).kind, Pasted::Kind::None);
    }

    // ---- the link handler, against a scratch key ----

    void writesTheLinkHandlerWhereItIsTold()
    {
#ifdef Q_OS_WIN
        const QString scratch = QStringLiteral("Software\\PortalLauncherTests\\run%1").arg(QRandomGenerator::global()->generate());
        const QString classes = scratch + QStringLiteral("\\Classes");
        const QString exe = QStringLiteral("C:\\Games\\Portal\\prismlauncher.exe");
        const QString other = QStringLiteral("D:\\Old copy\\prismlauncher.exe");

        QCOMPARE(ProtocolKey::state(classes, QStringLiteral("portal"), exe), ProtocolKey::State::Missing);
        QString error;
        QVERIFY2(ProtocolKey::ensure(classes, QStringLiteral("portal"), QStringLiteral("URL:Portal Launcher link"), exe, &error), qPrintable(error));
        QCOMPARE(ProtocolKey::state(classes, QStringLiteral("portal"), exe), ProtocolKey::State::Ours);
        // Case and slashes do not make it someone else's.
        QCOMPARE(ProtocolKey::state(classes, QStringLiteral("portal"), QStringLiteral("c:/games/portal/PRISMLAUNCHER.exe")), ProtocolKey::State::Ours);
        // Already right: nothing is written.
        QVERIFY(!ProtocolKey::ensure(classes, QStringLiteral("portal"), QStringLiteral("URL:Portal Launcher link"), exe));

        // Another copy took it: the running one takes it back.
        QCOMPARE(ProtocolKey::state(classes, QStringLiteral("portal"), other), ProtocolKey::State::Elsewhere);
        QVERIFY(ProtocolKey::ensure(classes, QStringLiteral("portal"), QStringLiteral("URL:Portal Launcher link"), other));
        QCOMPARE(ProtocolKey::state(classes, QStringLiteral("portal"), other), ProtocolKey::State::Ours);

        // Another scheme is left alone.
        QCOMPARE(ProtocolKey::state(classes, QStringLiteral("modrinth"), other), ProtocolKey::State::Missing);

        // Lent for a while: it opens this one, and then the one it opened before.
        const QString modrinth = QStringLiteral("modrinth");
        QVERIFY(ProtocolKey::write(classes, modrinth, QStringLiteral("URL:Modrinth link"), other));
        {
            const ProtocolKey::Loan loan(classes, modrinth, QStringLiteral("URL:Modrinth link"), exe);
            QCOMPARE(ProtocolKey::state(classes, modrinth, exe), ProtocolKey::State::Ours);
        }
        QCOMPARE(ProtocolKey::state(classes, modrinth, other), ProtocolKey::State::Ours);
        // Somebody took it in the meantime: theirs stays.
        {
            const ProtocolKey::Loan loan(classes, modrinth, QStringLiteral("URL:Modrinth link"), exe);
            QVERIFY(ProtocolKey::write(classes, modrinth, QStringLiteral("URL:Modrinth link"), QStringLiteral("E:\\third.exe")));
        }
        QCOMPARE(ProtocolKey::state(classes, modrinth, QStringLiteral("E:\\third.exe")), ProtocolKey::State::Ours);

        QVERIFY(!ProtocolKey::removeScratch(QStringLiteral("Software\\Classes\\portal")));
        QVERIFY(ProtocolKey::removeScratch(scratch));
        QCOMPARE(ProtocolKey::state(classes, QStringLiteral("portal"), other), ProtocolKey::State::Missing);
        QCOMPARE(ProtocolKey::commandFor(exe), QStringLiteral("\"C:\\Games\\Portal\\prismlauncher.exe\" \"%1\""));
#else
        QSKIP("Link handlers live in the registry only on Windows");
#endif
    }

    // ---- one press of Play ----

    void noAccountNeverStartsAndSaysWhy()
    {
        Rig rig;
        rig.facts.account = QStringLiteral("none");
        PlayRun run(rig.hooks());
        QSignalSpy ended(&run, &PlayRun::ended);
        QSignalSpy asked(&run, &PlayRun::asked);
        run.begin();
        QCOMPARE(ended.count(), 1);
        QCOMPARE(ended.at(0).at(0).toString(), QStringLiteral("failed"));
        QCOMPARE(ended.at(0).at(2).toString(), QStringLiteral("signIn"));
        QCOMPARE(asked.count(), 1);
        const QVariantMap question = asked.at(0).at(0).toMap();
        QVERIFY(question.value("blocked").toBool());
        QCOMPARE(question.value("title").toString(), QStringLiteral("Sign in to play"));
        QCOMPARE(choiceKeys(question), QStringLiteral("close,signIn"));
        QCOMPARE(rig.starts, 0);
    }

    void anExpiredSignInEndsInDidntStart()
    {
        Rig rig;
        rig.facts.account = QStringLiteral("expired");
        PlayRun run(rig.hooks());
        QSignalSpy ended(&run, &PlayRun::ended);
        run.begin();
        QCOMPARE(ended.at(0).at(0).toString(), QStringLiteral("failed"));
        QCOMPARE(ended.at(0).at(2).toString(), QStringLiteral("signInAgain"));
        QCOMPARE(rig.starts, 0);
    }

    void missingJavaEndsInDidntStart()
    {
        Rig rig;
        rig.facts.javaChosenByHand = true;
        rig.facts.javaFound = false;
        rig.facts.javaPath = QStringLiteral("C:\\java\\bin\\javaw.exe");
        PlayRun run(rig.hooks());
        QSignalSpy ended(&run, &PlayRun::ended);
        run.begin();
        QCOMPARE(ended.at(0).at(0).toString(), QStringLiteral("failed"));
        QCOMPARE(ended.at(0).at(2).toString(), QStringLiteral("java"));
        QVERIFY(ended.at(0).at(1).toString().contains(QStringLiteral("javaw.exe")));
    }

    void runningElsewhereEndsInDidntStart()
    {
        Rig rig;
        rig.facts.runningElsewhere = true;
        PlayRun run(rig.hooks());
        QSignalSpy ended(&run, &PlayRun::ended);
        run.begin();
        QCOMPARE(ended.at(0).at(0).toString(), QStringLiteral("failed"));
        QCOMPARE(ended.at(0).at(2).toString(), QStringLiteral("stop"));
        QCOMPARE(rig.starts, 0);
    }

    void aFailureSaysItsFixInEveryLanguage()
    {
        // In German, and with a file that has the name of another fix in it.
        const QString reason = QStringLiteral("Einige Spieldateien sind besch\u00e4digt: java-objc-bridge-1.1.jar.");
        Rig rig;
        HandTask game;
        rig.game = &game;
        PlayRun run(rig.hooks());
        QSignalSpy ended(&run, &PlayRun::ended);
        run.begin();
        QCOMPARE(rig.starts, 1);
        game.fail(reason, QStringLiteral("files"));
        QCOMPARE(ended.count(), 1);
        QCOMPARE(ended.at(0).at(0).toString(), QStringLiteral("failed"));
        QCOMPARE(ended.at(0).at(1).toString(), reason);
        QCOMPARE(ended.at(0).at(2).toString(), QStringLiteral("files"));
    }

    void aStartThatCannotBeMadeSaysWhy()
    {
        Rig rig;
        rig.startWhy = QStringLiteral("Couldn't load the instance profile.");
        PlayRun run(rig.hooks());
        QSignalSpy ended(&run, &PlayRun::ended);
        run.begin();
        QCOMPARE(rig.starts, 1);
        QCOMPARE(ended.at(0).at(0).toString(), QStringLiteral("failed"));
        QCOMPARE(ended.at(0).at(1).toString(), QStringLiteral("Couldn't load the instance profile."));
    }

    void aFailureBeforeTheGameIsUpIsDidntStart()
    {
        Rig rig;
        rig.game = new HandTask;
        PlayRun run(rig.hooks());
        QSignalSpy ended(&run, &PlayRun::ended);
        QSignalSpy starting(&run, &PlayRun::gameStarting);
        run.begin();
        QCOMPARE(starting.count(), 1);
        QCOMPARE(run.phaseName(), QStringLiteral("starting"));
        rig.game->fail(QStringLiteral("Java path is not valid."));
        QCOMPARE(ended.at(0).at(0).toString(), QStringLiteral("failed"));
        QCOMPARE(ended.at(0).at(2).toString(), QStringLiteral("java"));
        QCOMPARE(ended.at(0).at(3).toString(), QStringLiteral("Choose Java"));
        delete rig.game;
    }

    // The launcher drops its controller in a slot on `finished` that was connected first.
    void aFailureIsHeardEvenWhenTheControllerIsDroppedOnFinished()
    {
        Rig rig;
        auto* game = new HandTask;
        rig.game = game;
        QObject owner;
        QObject::connect(game, &Task::finished, &owner, [game] { delete game; });
        PlayRun run(rig.hooks());
        QSignalSpy ended(&run, &PlayRun::ended);
        run.begin();
        game->fail(QStringLiteral("Could not start java!"));
        QCOMPARE(ended.count(), 1);
        QCOMPARE(ended.at(0).at(0).toString(), QStringLiteral("failed"));
        QCOMPARE(ended.at(0).at(2).toString(), QStringLiteral("java"));
    }

    void aCrashAfterTheGameWasUpIsNotDidntStart()
    {
        Rig rig;
        rig.game = new HandTask;
        PlayRun run(rig.hooks());
        QSignalSpy ended(&run, &PlayRun::ended);
        run.begin();
        run.gameCameUp();
        rig.game->fail(QStringLiteral("Game crashed."));
        QCOMPARE(ended.at(0).at(0).toString(), QStringLiteral("closed"));
        delete rig.game;
    }

    void whoIsPlayingIsAskedAndUsed()
    {
        Rig rig;
        rig.facts.account = QStringLiteral("choose");
        rig.people = { QVariantMap{ { "key", "acc-1" }, { "label", "Steve" } }, QVariantMap{ { "key", "acc-2" }, { "label", "Alex" } } };
        rig.startWhy = QStringLiteral("stop here");
        PlayRun run(rig.hooks());
        QSignalSpy asked(&run, &PlayRun::asked);
        run.begin();
        QCOMPARE(asked.count(), 1);
        const QVariantMap question = asked.at(0).at(0).toMap();
        QCOMPARE(question.value("what").toString(), QStringLiteral("chooseAccount"));
        QCOMPARE(choiceKeys(question), QStringLiteral("acc-1,acc-2,cancel"));
        // An answer to a question that is not open does nothing.
        run.answer(QStringLiteral("nope"), QStringLiteral("acc-2"));
        QCOMPARE(rig.starts, 0);
        run.answer(question.value("id").toString(), QStringLiteral("acc-2"));
        QCOMPARE(rig.starts, 1);
        QCOMPARE(rig.startedWith, QStringLiteral("acc-2"));
    }

    void lowMemoryAsksAndPlayAnywayGoesOn()
    {
        Rig rig;
        rig.facts.maxMemory = 16384;
        rig.facts.availableMemory = 1024;
        rig.startWhy = QStringLiteral("stop here");
        PlayRun run(rig.hooks());
        QSignalSpy asked(&run, &PlayRun::asked);
        run.begin();
        const QVariantMap question = asked.at(0).at(0).toMap();
        QCOMPARE(question.value("what").toString(), QStringLiteral("memory"));
        QCOMPARE(choiceKeys(question), QStringLiteral("memory,go"));
        run.answer(question.value("id").toString(), QStringLiteral("go"));
        QCOMPARE(rig.starts, 1);
    }

    void modsThatDidNotComeAlongAreAskedAbout()
    {
        Rig rig;
        rig.facts.modsMissing = true;
        rig.facts.maxMemory = 16384;
        rig.facts.availableMemory = 1024;
        rig.startWhy = QStringLiteral("stop here");
        {
            PlayRun run(rig.hooks());
            QSignalSpy asked(&run, &PlayRun::asked);
            QSignalSpy wanted(&run, &PlayRun::worldModsWanted);
            run.begin();
            const QVariantMap question = asked.at(0).at(0).toMap();
            QCOMPARE(question.value("what").toString(), QStringLiteral("worldMods"));
            QCOMPARE(choiceKeys(question), QStringLiteral("go,worldMods"));
            run.answer(question.value("id").toString(), QStringLiteral("worldMods"));
            QCOMPARE(wanted.count(), 1);
            QCOMPARE(rig.starts, 0);
        }
        {
            PlayRun run(rig.hooks());
            QSignalSpy asked(&run, &PlayRun::asked);
            run.begin();
            run.answer(asked.at(0).at(0).toMap().value("id").toString(), QStringLiteral("go"));
            // Said once, and then the next one's turn.
            QCOMPARE(asked.at(1).at(0).toMap().value("what").toString(), QStringLiteral("memory"));
        }
    }

    void filesAnArchiveCameBackWithoutAreAskedAbout()
    {
        Rig rig;
        rig.facts.filesMissing = 2;
        rig.startWhy = QStringLiteral("stop here");
        {
            PlayRun run(rig.hooks());
            QSignalSpy asked(&run, &PlayRun::asked);
            QSignalSpy wanted(&run, &PlayRun::missingFilesWanted);
            run.begin();
            const QVariantMap question = asked.at(0).at(0).toMap();
            QCOMPARE(question.value("what").toString(), QStringLiteral("missingFiles"));
            QCOMPARE(choiceKeys(question), QStringLiteral("go,missingFiles"));
            run.answer(question.value("id").toString(), QStringLiteral("missingFiles"));
            QCOMPARE(wanted.count(), 1);
            QCOMPARE(rig.starts, 0);
        }
        {
            PlayRun run(rig.hooks());
            QSignalSpy asked(&run, &PlayRun::asked);
            run.begin();
            run.answer(asked.at(0).at(0).toMap().value("id").toString(), QStringLiteral("go"));
            QCOMPARE(rig.starts, 1);
        }
    }

    void aWaitingPackUpdateOffersBothWays()
    {
        Rig rig;
        rig.facts.packUpdateWaiting = true;
        rig.facts.packUpdateOnPlay = true;
        rig.facts.packFrom = QStringLiteral("1.0");
        rig.facts.packTo = QStringLiteral("1.1");
        rig.startWhy = QStringLiteral("stop here");
        {
            PlayRun run(rig.hooks());
            QSignalSpy asked(&run, &PlayRun::asked);
            QSignalSpy wanted(&run, &PlayRun::packUpdateWanted);
            QSignalSpy ended(&run, &PlayRun::ended);
            run.begin();
            const QVariantMap question = asked.at(0).at(0).toMap();
            QCOMPARE(question.value("what").toString(), QStringLiteral("packUpdate"));
            QCOMPARE(choiceKeys(question), QStringLiteral("go,update"));
            run.answer(question.value("id").toString(), QStringLiteral("update"));
            QCOMPARE(wanted.count(), 1);
            QCOMPARE(ended.at(0).at(0).toString(), QStringLiteral("handedOff"));
            QCOMPARE(rig.starts, 0);
        }
        {
            PlayRun run(rig.hooks());
            QSignalSpy asked(&run, &PlayRun::asked);
            run.begin();
            run.answer(asked.at(0).at(0).toMap().value("id").toString(), QStringLiteral("go"));
            QCOMPARE(rig.starts, 1);
        }
    }

    // "Update and play" after an offline Play, or one that joins a server, starts the same way once
    // the update is in, and does not ask about the update a second time.
    void playAfterAnUpdateKeepsWhatPlayWasGiven()
    {
        const QVariantMap offline{ { "offline", true }, { "offlineName", "Alex" }, { "server", "play.example.org:25565" } };
        const QVariantMap again = Portal::Library::playAgainAfterUpdate(offline, QString());
        QCOMPARE(again.value("offline").toBool(), true);
        QCOMPARE(again.value("offlineName").toString(), QStringLiteral("Alex"));
        QCOMPARE(again.value("server").toString(), QStringLiteral("play.example.org:25565"));
        QCOMPARE(again.value("packChecked").toBool(), true);
        QVERIFY(!again.contains("accountId"));

        // An account picked on the way is kept; one given at the start stays when none was picked.
        const QVariantMap world{ { "accountId", "first" }, { "world", "New World" } };
        QCOMPARE(Portal::Library::playAgainAfterUpdate(world, QString()).value("accountId").toString(), QStringLiteral("first"));
        const QVariantMap picked = Portal::Library::playAgainAfterUpdate(world, QStringLiteral("second"));
        QCOMPARE(picked.value("accountId").toString(), QStringLiteral("second"));
        QCOMPARE(picked.value("world").toString(), QStringLiteral("New World"));

        // The run hands back the account picked when it asked who is playing.
        Rig rig;
        rig.facts.account = QStringLiteral("choose");
        rig.facts.packUpdateWaiting = true;
        rig.facts.packUpdateOnPlay = true;
        rig.people = { QVariantMap{ { "key", "chosen" }, { "label", "Alex" } } };
        PlayRun run(rig.hooks());
        QSignalSpy asked(&run, &PlayRun::asked);
        QSignalSpy wanted(&run, &PlayRun::packUpdateWanted);
        run.begin();
        for (int i = 0; i < asked.count() && i < 4; i++) {
            const QVariantMap question = asked.at(i).at(0).toMap();
            const QString what = question.value("what").toString();
            run.answer(question.value("id").toString(), what == QLatin1String("packUpdate") ? QStringLiteral("update") : QStringLiteral("chosen"));
        }
        QCOMPARE(wanted.count(), 1);
        QCOMPARE(run.chosenAccount(), QStringLiteral("chosen"));
    }

    void aSharedUpdateRunsFirstAndSaysWhatChanged()
    {
        Rig rig;
        HandTask shared;
        rig.shared = &shared;
        rig.sharedLog = { QStringLiteral("Added: Sodium") };
        rig.startWhy = QStringLiteral("stop here");
        PlayRun run(rig.hooks());
        QSignalSpy changed(&run, &PlayRun::sharedChanged);
        QSignalSpy stage(&run, &PlayRun::stage);
        run.begin();
        QCOMPARE(run.phaseName(), QStringLiteral("updating"));
        QCOMPARE(rig.starts, 0);
        bool said = false;
        for (const auto& args : stage)
            said = said || args.at(0).toString() == QStringLiteral("Updating the shared pack");
        QVERIFY(said);
        shared.succeed();
        QCOMPARE(changed.count(), 1);
        QCOMPARE(changed.at(0).at(0).toStringList(), QStringList{ QStringLiteral("Added: Sodium") });
        QCOMPARE(rig.starts, 1);
    }

    // The game starts on the version that was there, and nothing claims it is the newest.
    void aSharedUpdateThatFailedIsSaid()
    {
        Rig rig;
        HandTask shared;
        rig.shared = &shared;
        rig.sharedWhy = QStringLiteral("The network went away.");
        rig.startWhy = QStringLiteral("stop here");
        PlayRun run(rig.hooks());
        QSignalSpy changed(&run, &PlayRun::sharedChanged);
        QSignalSpy trouble(&run, &PlayRun::sharedTrouble);
        run.begin();
        shared.succeed();
        QCOMPARE(changed.count(), 0);
        QCOMPARE(trouble.count(), 1);
        QCOMPARE(trouble.at(0).at(0).toString(), rig.sharedWhy);
        QCOMPARE(rig.starts, 1);
    }

    // Part one version and part another, or never installed: nothing is started, and it says why.
    void aPackThatIsNotWholeIsNotStarted()
    {
        for (const bool afterTask : { true, false }) {
            Rig rig;
            HandTask shared;
            const QString why = QStringLiteral("Half of it is there.");
            if (afterTask) {
                rig.shared = &shared;
                rig.sharedStop = why;
            } else {
                rig.sharedRefused = why;
            }
            PlayRun run(rig.hooks());
            QSignalSpy ended(&run, &PlayRun::ended);
            run.begin();
            if (afterTask)
                shared.succeed();
            QCOMPARE(rig.starts, 0);
            QCOMPARE(ended.count(), 1);
            QCOMPARE(ended.at(0).at(0).toString(), QStringLiteral("failed"));
            QCOMPARE(ended.at(0).at(1).toString(), why);
        }
    }

    void unverifiedFilesAreAskedInTheWindow()
    {
        Rig rig;
        HandTask shared;
        rig.shared = &shared;
        rig.startWhy = QStringLiteral("stop here");
        PlayRun run(rig.hooks());
        QSignalSpy asked(&run, &PlayRun::asked);
        run.begin();
        bool taken = false;
        bool answered = false;
        ModrinthShared::PackQuestion pack;
        pack.files = { QStringLiteral("secret.jar") };
        pack.settings = 3;
        pack.changes = { QStringLiteral("Added: secret.jar") };
        rig.asker(pack, [&](bool take) {
            answered = true;
            taken = take;
        });
        QCOMPARE(asked.count(), 1);
        const QVariantMap question = asked.at(0).at(0).toMap();
        QCOMPARE(question.value("what").toString(), QStringLiteral("unverified"));
        QCOMPARE(question.value("items").toStringList(), QStringList{ QStringLiteral("secret.jar") });
        QCOMPARE(choiceKeys(question), QStringLiteral("skip,take"));
        run.answer(question.value("id").toString(), QStringLiteral("take"));
        QVERIFY(answered);
        QVERIFY(taken);
        QCOMPARE(run.phaseName(), QStringLiteral("updating"));
        shared.succeed();
        QCOMPARE(rig.starts, 1);
    }

    void aPushThatFailsNeverStopsTheGame()
    {
        Rig rig;
        HandTask push;
        rig.push = &push;
        rig.startWhy = QStringLiteral("stop here");
        PlayRun run(rig.hooks());
        QSignalSpy trouble(&run, &PlayRun::pushTrouble);
        run.begin();
        QCOMPARE(run.phaseName(), QStringLiteral("pushing"));
        push.fail(QStringLiteral("Modrinth said no"));
        QCOMPARE(trouble.count(), 1);
        QCOMPARE(rig.starts, 1);
    }

    void aSignInThatRanOutEndsInSignInAgain()
    {
        Rig rig;
        HandTask check;
        rig.signIn = &check;
        rig.startWhy = QStringLiteral("stop here");
        PlayRun run(rig.hooks());
        QSignalSpy ended(&run, &PlayRun::ended);
        run.begin();
        QCOMPARE(run.phaseName(), QStringLiteral("signingIn"));
        // Microsoft said no: the account now reads as expired.
        rig.facts.account = QStringLiteral("expired");
        check.fail(QStringLiteral("refresh token expired"));
        QCOMPARE(rig.starts, 0);
        QCOMPARE(ended.at(0).at(0).toString(), QStringLiteral("failed"));
        QCOMPARE(ended.at(0).at(2).toString(), QStringLiteral("signInAgain"));
    }

    // ---- the connection goes while something waits for it ----

    void aLostLineStartsTheGameWithoutTheServers()
    {
        Rig rig;
        HandTask shared;
        HandTask check;
        HandTask game;
        rig.shared = &shared;
        rig.signIn = &check;
        rig.game = &game;
        PlayRun run(rig.hooks());
        QSignalSpy ended(&run, &PlayRun::ended);
        run.begin();
        QVERIFY(run.waitsForServer());
        // The pack's update is let go, and so is the sign-in after it. Neither is a cancel.
        run.lineLost();
        QCOMPARE(run.phaseName(), QStringLiteral("signingIn"));
        run.lineLost();
        QCOMPARE(rig.starts, 1);
        QCOMPARE(ended.count(), 0);
        QVERIFY(!run.waitsForServer());
        // It cannot be lost a second time once the game starts.
        run.lineLost();
        QCOMPARE(rig.starts, 1);
        game.succeed();
    }

    void aLostLineDoesNotWaitForWhatCannotStop()
    {
        Rig rig;
        HandTask check;
        HandTask game;
        check.stoppable = false;
        rig.signIn = &check;
        rig.game = &game;
        PlayRun run(rig.hooks());
        run.begin();
        run.lineLost();
        QCOMPARE(rig.starts, 1);
        // It ends by itself much later, and that starts nothing twice.
        check.succeed();
        QCOMPARE(rig.starts, 1);
        game.succeed();
    }

    // ---- cancel at each stage ----

    void cancelWhileAsking()
    {
        Rig rig;
        rig.facts.maxMemory = 16384;
        rig.facts.availableMemory = 1024;
        PlayRun run(rig.hooks());
        QSignalSpy ended(&run, &PlayRun::ended);
        QSignalSpy closed(&run, &PlayRun::questionClosed);
        run.begin();
        run.cancel();
        QCOMPARE(ended.at(0).at(0).toString(), QStringLiteral("cancelled"));
        QCOMPARE(closed.count(), 1);
        QCOMPARE(rig.starts, 0);
    }

    void cancelWhileTheSharedPackUpdates()
    {
        Rig rig;
        HandTask shared;
        rig.shared = &shared;
        PlayRun run(rig.hooks());
        QSignalSpy ended(&run, &PlayRun::ended);
        run.begin();
        run.cancel();
        QCOMPARE(shared.getState(), Task::State::AbortedByUser);
        QCOMPARE(ended.count(), 1);
        QCOMPARE(ended.at(0).at(0).toString(), QStringLiteral("cancelled"));
        QCOMPARE(rig.starts, 0);
    }

    void cancelWhileSigningInEvenWhenItCannotStop()
    {
        Rig rig;
        HandTask check;
        check.stoppable = false;
        rig.signIn = &check;
        PlayRun run(rig.hooks());
        QSignalSpy ended(&run, &PlayRun::ended);
        run.begin();
        run.cancel();
        QCOMPARE(ended.count(), 1);
        QCOMPARE(ended.at(0).at(0).toString(), QStringLiteral("cancelled"));
        // The sign-in finishing later starts nothing.
        check.succeed();
        QCOMPARE(rig.starts, 0);
        QCOMPARE(ended.count(), 1);
    }

    // The check is the account's own, and another start may be waiting for the same one.
    void cancelWhileSigningInLeavesTheCheckAlone()
    {
        Rig rig;
        HandTask check;
        rig.signIn = &check;
        PlayRun run(rig.hooks());
        QSignalSpy ended(&run, &PlayRun::ended);
        run.begin();
        run.cancel();
        QCOMPARE(ended.count(), 1);
        QCOMPARE(ended.at(0).at(0).toString(), QStringLiteral("cancelled"));
        QVERIFY(check.isRunning());
        check.succeed();
        QCOMPARE(rig.starts, 0);
        QCOMPARE(ended.count(), 1);
    }

    void cancelWhileTheGameStarts()
    {
        Rig rig;
        rig.game = new HandTask;
        PlayRun run(rig.hooks());
        QSignalSpy ended(&run, &PlayRun::ended);
        run.begin();
        run.cancel();
        QCOMPARE(rig.game->getState(), Task::State::AbortedByUser);
        QCOMPARE(ended.at(0).at(0).toString(), QStringLiteral("cancelled"));
        delete rig.game;
    }

    void stoppingARunningGameIsClosedNotCancelled()
    {
        Rig rig;
        rig.game = new HandTask;
        PlayRun run(rig.hooks());
        QSignalSpy ended(&run, &PlayRun::ended);
        run.begin();
        run.gameCameUp();
        QCOMPARE(run.phaseName(), QStringLiteral("up"));
        run.cancel();
        QCOMPARE(ended.at(0).at(0).toString(), QStringLiteral("closed"));
        delete rig.game;
    }

    // ---- where a restart goes back to ----

    void theServerToGoBackTo()
    {
        const auto after = [](const QStringList& lines) {
            LastServer last;
            for (const QString& line : lines)
                last.hear(line);
            return last.address();
        };
        const QString in = QStringLiteral("[12:00:00] [Render thread/INFO]: ");
        QCOMPARE(after({ in + "Connecting to play.example.com., 25565" }), QStringLiteral("play.example.com"));
        QCOMPARE(after({ in + "Connecting to one.example.com, 25565", in + "Connecting to 10.0.0.4, 25570" }), QStringLiteral("10.0.0.4:25570"));
        // A friend's world, a world of their own afterwards, a realm.
        QCOMPARE(after({ in + "Connecting to 127.0.0.1, 50123" }), QString());
        QCOMPARE(after({ in + "Connecting to play.example.com, 25565", "[12:10:00] [Server thread/INFO]: Starting integrated minecraft server version 1.21.1" }), QString());
        QCOMPARE(after({ "[12:00:00] [Realms Connect Task/INFO]: Connect to realm", in + "Connecting to 20.1.2.3, 25565" }), QString());
    }

    // ---- the quiet controller ----

    void aQuietStartCancelledBeforeItsTurnEndsCancelled()
    {
        LaunchController controller;
        controller.setQuiet(true);
        QSignalSpy aborted(&controller, &Task::aborted);
        QSignalSpy failed(&controller, &Task::failed);
        QVERIFY(controller.abort());
        controller.start();
        QCOMPARE(aborted.count(), 1);
        QCOMPARE(failed.count(), 0);
    }

    void aQuietStartWithoutAnInstanceFailsWithAReason()
    {
        LaunchController controller;
        controller.setQuiet(true);
        QSignalSpy failed(&controller, &Task::failed);
        controller.start();
        QCOMPARE(failed.count(), 1);
        QVERIFY(!failed.at(0).at(0).toString().isEmpty());
    }
};

QTEST_GUILESS_MAIN(PlayFlowTest)

#include "PlayFlow_test.moc"
