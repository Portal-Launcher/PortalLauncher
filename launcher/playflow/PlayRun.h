// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

#include "LaunchCheck.h"
#include "modplatform/modrinth/shared/PackQuestion.h"

class Task;

namespace PlayFlow {

// One press of Play from the new window, from the first check to the game closing. Every
// question is put to the window (`asked`), every step reports on the button (`stage`), and
// every way it can end comes out of `ended`, so a start that fails before the launch task
// exists still says "Didn't start" with the reason. The work itself comes in through hooks,
// so the same run is driven by the launcher and by tests.
class PlayRun : public QObject {
    Q_OBJECT
   public:
    // A shared pack's update brings what has to be agreed to first; `answer(true)` takes it.
    using Asker = ModrinthShared::PackAsker;

    struct Shared {
        Task* task = nullptr;
        // What the update changed, read once it is done.
        std::function<QStringList()> changes;
        // Why a newer version that is there did not go in; empty when nothing went wrong.
        std::function<QString()> trouble;
        // Why what is on disk must not be started as it is; empty when it can be. Read once the task is done.
        std::function<QString()> mustNotPlay;
        // The same, known without a task.
        QString refused;
    };

    // What the mods say would stop the game, with words for it. Without a title there is nothing to ask.
    struct ModQuestion {
        QString title;
        QString detail;
        QStringList items;
        // Parallel to `items`: why the player has to see to that one, empty for one Portal can put right. Empty as a
        // whole when it is the same for all of them.
        QStringList notes;
        // The one press that puts it right; empty when Portal cannot.
        QString fixLabel;
    };
    struct Mods {
        // Looks. A task, or nothing when there is nothing to look at.
        std::function<Task*()> look;
        // Read once it is done.
        std::function<ModQuestion()> question;
        std::function<Task*()> fix;
    };

    struct Hooks {
        std::function<Facts()> facts;
        // [{ key: accountId, label }] for "Who is playing?"
        std::function<QVariantList()> accounts;
        // Each returns a task that has not been started, or nothing when there is nothing to do.
        std::function<Shared(const Asker& ask)> sharedUpdate;
        Mods mods;
        std::function<Task*()> sharedPush;
        std::function<Task*(const QString& accountId)> signIn;
        // Starts the game. The task it returns is already on its way; null with `why` when it could not be made.
        std::function<Task*(const QString& accountId, QString* why)> start;
    };

    // Where the run is.
    enum class Phase { Idle, Asking, Updating, Checking, Pushing, SigningIn, Starting, Up, Over };

    PlayRun(Hooks hooks, QObject* parent = nullptr);
    ~PlayRun() override;

    void begin();
    // The answer to the open question, by the key of the choice.
    void answer(const QString& questionId, const QString& choice);
    // Stops the start wherever it is. Once the game is up it stops the game.
    void cancel();
    // Nothing gets through any more: what still waits for a server is let go, and the game starts from what is here.
    void lineLost();
    // It waits for a server.
    bool waitsForServer() const { return m_phase == Phase::Updating || m_phase == Phase::Pushing || m_phase == Phase::SigningIn; }
    // The window saw the game window come up.
    void gameCameUp();

    Phase phase() const { return m_phase; }
    QString phaseName() const;
    QString openQuestion() const { return m_question.value(QStringLiteral("id")).toString(); }
    // The account picked in a question on the way, empty when none was asked for.
    QString chosenAccount() const { return m_accountId; }
    QVariantMap question() const { return m_question; }
    Task* game() const;

   signals:
    // What the button says while it works; progress is 0 to 1, or -1 while there is nothing to
    // measure. An empty text keeps the words there were, a progress of -2 keeps the number.
    void stage(const QString& text, double progress);
    // { id, what, title, detail, items, choices: [{ key, label, tone, fix }] }. A choice with fix
    // set is not an answer for the run but something for the window to open.
    void asked(const QVariantMap& question);
    void questionClosed(const QString& id);
    // The launch itself has started; the window follows the task for its stages.
    void gameStarting(Task* controller);
    // how: "failed", "cancelled", "closed" (the game ran and was closed), "handedOff" (the
    // player chose to update first, and that update starts the game when it is done).
    void ended(const QString& how, const QString& detail, const QString& fix, const QString& fixLabel);
    void sharedChanged(const QStringList& changes);
    // The owner has a newer version, and this instance still has the one before, all of it.
    void sharedTrouble(const QString& reason);
    void pushTrouble(const QString& reason);
    // "Update and play" was chosen for a managed pack.
    void packUpdateWanted();
    // "Bring them" was chosen for the mods an instance waits for after its version changed.
    void worldModsWanted();
    void missingFilesWanted();

   private:
    void next();
    void ask(const QString& what, const QString& title, const QString& detail, const QStringList& items, const QVariantList& choices,
             std::function<void(const QString&)> then, const QStringList& notes = {});
    void closeQuestion();
    void runShared();
    void runMods();
    void askAboutMods(const ModQuestion& question);
    void fixMods();
    void runPush();
    void runSignIn();
    void runStart();
    void watch(Task* task, std::function<void()> done);
    void finish(const QString& how, const QString& detail = {}, const QString& fix = {}, const QString& fixLabel = {});
    void setPhase(Phase phase);

    Hooks m_hooks;
    Phase m_phase = Phase::Idle;
    QSet<QString> m_answered;
    QString m_accountId;
    bool m_sharedDone = false;
    bool m_modsDone = false;
    bool m_pushDone = false;
    bool m_signedIn = false;
    bool m_cancelled = false;
    bool m_lineLost = false;
    bool m_up = false;
    bool m_over = false;
    // Counted for all starts together: two at once must not ask under the same name.
    inline static int s_asked = 0;
    QVariantMap m_question;
    std::function<void(const QString&)> m_then;
    QPointer<Task> m_task;
    QPointer<Task> m_game;
};

}  // namespace PlayFlow
