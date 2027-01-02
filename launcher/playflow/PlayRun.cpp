// SPDX-License-Identifier: GPL-3.0-only
#include "PlayRun.h"

#include "tasks/Task.h"

namespace PlayFlow {

namespace {

QVariantMap choice(const QString& key, const QString& label, const QString& tone, bool fix = false)
{
    return QVariantMap{ { "key", key }, { "label", label }, { "tone", tone }, { "fix", fix } };
}

}  // namespace

PlayRun::PlayRun(Hooks hooks, QObject* parent) : QObject(parent), m_hooks(std::move(hooks)) {}

PlayRun::~PlayRun() = default;

QString PlayRun::phaseName() const
{
    switch (m_phase) {
        case Phase::Idle: return QStringLiteral("idle");
        case Phase::Asking: return QStringLiteral("asking");
        case Phase::Updating: return QStringLiteral("updating");
        case Phase::Checking: return QStringLiteral("checking");
        case Phase::Pushing: return QStringLiteral("pushing");
        case Phase::SigningIn: return QStringLiteral("signingIn");
        case Phase::Starting: return QStringLiteral("starting");
        case Phase::Up: return QStringLiteral("up");
        case Phase::Over: return QStringLiteral("over");
    }
    return {};
}

Task* PlayRun::game() const
{
    return m_game;
}

void PlayRun::setPhase(Phase phase)
{
    m_phase = phase;
}

void PlayRun::begin()
{
    emit stage(tr("Getting ready"), -1);
    next();
}

// Picks up wherever the run is: the checks first (each answered question is not asked
// again), then the shared pack, the sign-in and the start, each once.
void PlayRun::next()
{
    if (m_over)
        return;
    const Facts facts = m_hooks.facts ? m_hooks.facts() : Facts();
    Facts checked = facts;
    // An account picked for this start answers "who is playing".
    if (!m_accountId.isEmpty() && checked.account == QLatin1String("choose"))
        checked.account = QStringLiteral("ready");
    const Stop stop = firstStop(checked, m_answered);

    if (stop.kind == Stop::Kind::Block) {
        // Said on the button, and once in the window with the one thing that fixes it.
        QVariantList choices;
        choices.append(choice(QStringLiteral("close"), tr("Not now"), QStringLiteral("secondary")));
        if (!stop.fix.isEmpty())
            choices.append(choice(stop.fix, stop.fixLabel, QStringLiteral("primary"), true));
        const QString title = stop.title;
        const QString detail = stop.detail;
        const QString fix = stop.fix;
        const QString fixLabel = stop.fixLabel;
        finish(QStringLiteral("failed"), detail, fix, fixLabel);
        QVariantMap question{ { "id", QStringLiteral("q%1").arg(++s_asked) },
                              { "what", stop.what },
                              { "title", title },
                              { "detail", detail },
                              { "items", QStringList() },
                              { "choices", choices },
                              { "blocked", true } };
        emit asked(question);
        return;
    }

    if (stop.kind == Stop::Kind::Ask) {
        const QString what = stop.what;
        QVariantList choices;
        if (what == QLatin1String("chooseAccount")) {
            const QVariantList people = m_hooks.accounts ? m_hooks.accounts() : QVariantList();
            for (const QVariant& person : people) {
                const QVariantMap row = person.toMap();
                choices.append(choice(row.value("key").toString(), row.value("label").toString(), QStringLiteral("account")));
            }
            choices.append(choice(QStringLiteral("cancel"), tr("Cancel"), QStringLiteral("secondary")));
            ask(what, stop.title, stop.detail, {}, choices, [this](const QString& key) {
                if (key == QLatin1String("cancel"))
                    return finish(QStringLiteral("cancelled"));
                m_accountId = key;
                m_answered.insert(QStringLiteral("chooseAccount"));
                next();
            });
            return;
        }
        if (what == QLatin1String("worldMods")) {
            choices.append(choice(QStringLiteral("go"), tr("Play anyway"), QStringLiteral("secondary")));
            choices.append(choice(stop.fix, stop.fixLabel, QStringLiteral("primary")));
            ask(what, stop.title, stop.detail, {}, choices, [this](const QString& key) {
                if (key == QLatin1String("worldMods")) {
                    finish(QStringLiteral("cancelled"));
                    emit worldModsWanted();
                    return;
                }
                if (key != QLatin1String("go"))
                    return finish(QStringLiteral("cancelled"));
                m_answered.insert(QStringLiteral("worldMods"));
                next();
            });
            return;
        }
        if (what == QLatin1String("missingFiles")) {
            choices.append(choice(QStringLiteral("go"), tr("Play anyway"), QStringLiteral("secondary")));
            choices.append(choice(stop.fix, stop.fixLabel, QStringLiteral("primary")));
            ask(what, stop.title, stop.detail, {}, choices, [this](const QString& key) {
                if (key == QLatin1String("missingFiles")) {
                    finish(QStringLiteral("cancelled"));
                    emit missingFilesWanted();
                    return;
                }
                if (key != QLatin1String("go"))
                    return finish(QStringLiteral("cancelled"));
                m_answered.insert(QStringLiteral("missingFiles"));
                next();
            });
            return;
        }
        if (what == QLatin1String("memory")) {
            choices.append(choice(stop.fix, stop.fixLabel, QStringLiteral("secondary"), true));
            choices.append(choice(QStringLiteral("go"), tr("Play anyway"), QStringLiteral("primary")));
            ask(what, stop.title, stop.detail, {}, choices, [this](const QString& key) {
                if (key != QLatin1String("go"))
                    return finish(QStringLiteral("cancelled"));
                m_answered.insert(QStringLiteral("memory"));
                next();
            });
            return;
        }
        if (what == QLatin1String("packUpdate")) {
            choices.append(choice(QStringLiteral("go"), tr("Play as it is"), QStringLiteral("secondary")));
            choices.append(choice(QStringLiteral("update"), stop.fixLabel, QStringLiteral("primary")));
            ask(what, stop.title, stop.detail, {}, choices, [this](const QString& key) {
                if (key == QLatin1String("update")) {
                    emit packUpdateWanted();
                    return finish(QStringLiteral("handedOff"));
                }
                if (key != QLatin1String("go"))
                    return finish(QStringLiteral("cancelled"));
                m_answered.insert(QStringLiteral("packUpdate"));
                next();
            });
            return;
        }
    }

    if (!m_sharedDone)
        return runShared();
    // After the pack's update, which can bring what was missing, and before the push, so friends get what was put right.
    if (!m_modsDone)
        return runMods();
    if (!m_pushDone)
        return runPush();
    if (!m_signedIn && !checked.offline)
        return runSignIn();
    runStart();
}

void PlayRun::ask(const QString& what,
                  const QString& title,
                  const QString& detail,
                  const QStringList& items,
                  const QVariantList& choices,
                  std::function<void(const QString&)> then,
                  const QStringList& notes)
{
    setPhase(Phase::Asking);
    m_then = std::move(then);
    m_question = QVariantMap{ { "id", QStringLiteral("q%1").arg(++s_asked) },
                              { "what", what },
                              { "title", title },
                              { "detail", detail },
                              { "items", items },
                              { "notes", notes },
                              { "choices", choices },
                              { "blocked", false } };
    emit stage(tr("Waiting for your answer"), -1);
    emit asked(m_question);
}

void PlayRun::closeQuestion()
{
    const QString id = openQuestion();
    m_question.clear();
    m_then = nullptr;
    if (!id.isEmpty())
        emit questionClosed(id);
}

void PlayRun::answer(const QString& questionId, const QString& key)
{
    if (m_over || questionId.isEmpty() || questionId != openQuestion())
        return;
    auto then = std::move(m_then);
    closeQuestion();
    if (then)
        then(key);
}

void PlayRun::watch(Task* task, std::function<void()> done)
{
    m_task = task;
    connect(task, &Task::progress, this, [this, task](qint64 current, qint64 total) {
        if (!m_over && m_task == task && m_phase != Phase::Asking)
            emit stage(QString(), total > 0 ? static_cast<double>(current) / static_cast<double>(total) : -1);
    });
    connect(task, &Task::status, this, [this, task](const QString& text) {
        if (!m_over && m_task == task && m_phase != Phase::Asking && !text.trimmed().isEmpty())
            emit stage(text.trimmed(), -2);
    });
    connect(task, &Task::finished, this, [this, task, done = std::move(done)] {
        if (m_task == task)
            m_task = nullptr;
        if (!m_over)
            done();
    });
    if (!task->isRunning())
        task->start();
}

void PlayRun::runShared()
{
    m_sharedDone = true;
    const Shared shared = m_hooks.sharedUpdate ? m_hooks.sharedUpdate([this](const ModrinthShared::PackQuestion& question, std::function<void(bool)> reply) {
        QVariantList choices{ choice(QStringLiteral("skip"), tr("Play without the update"), QStringLiteral("secondary")),
                              choice(QStringLiteral("take"), tr("Update and play"), QStringLiteral("primary")) };
        const Phase was = m_phase;
        QString detail = question.detail() + QLatin1Char(' ') + tr("If you say no, Portal will not ask about this version again. It stays on the Friends page.");
        if (question.changes.size() > 1)
            detail += QLatin1Char(' ') + tr("The update changes %Ln things in all.", "", question.changes.size());
        ask(QStringLiteral("unverified"), question.title(), detail,
            question.lines(), choices, [this, was, reply](const QString& key) {
                setPhase(was);
                emit stage(tr("Updating the shared pack"), -1);
                reply(key == QLatin1String("take"));
            });
    }) : Shared();
    if (!shared.refused.isEmpty())
        return finish(QStringLiteral("failed"), shared.refused);
    if (!shared.task)
        return next();
    setPhase(Phase::Updating);
    emit stage(tr("Updating the shared pack"), -1);
    const auto changes = shared.changes;
    const auto trouble = shared.trouble;
    const auto mustNotPlay = shared.mustNotPlay;
    watch(shared.task, [this, task = QPointer<Task>(shared.task), changes, trouble, mustNotPlay] {
        if (m_cancelled)
            return finish(QStringLiteral("cancelled"));
        // Half of one version and half of another, or nothing at all yet.
        if (const QString why = mustNotPlay ? mustNotPlay() : QString(); !why.isEmpty())
            return finish(QStringLiteral("failed"), why);
        // An update that did not go through never stops the game: the version on disk is whole and is played.
        // The person hears of it, because friends in the pack may be a version ahead.
        if (const QString why = trouble ? trouble() : QString(); !why.isEmpty())
            emit sharedTrouble(why);
        if (task && task->wasSuccessful() && changes) {
            const QStringList log = changes();
            if (!log.isEmpty())
                emit sharedChanged(log);
        }
        next();
    });
}

void PlayRun::runMods()
{
    m_modsDone = true;
    Task* look = m_hooks.mods.look ? m_hooks.mods.look() : nullptr;
    if (!look)
        return next();
    setPhase(Phase::Checking);
    emit stage(tr("Looking at the mods"), -1);
    watch(look, [this] {
        if (m_cancelled)
            return finish(QStringLiteral("cancelled"));
        const ModQuestion question = m_hooks.mods.question ? m_hooks.mods.question() : ModQuestion();
        question.title.isEmpty() ? next() : askAboutMods(question);
    });
}

void PlayRun::askAboutMods(const ModQuestion& question)
{
    const bool fixable = !question.fixLabel.isEmpty() && m_hooks.mods.fix;
    QVariantList choices;
    if (!fixable)
        choices.append(choice(QStringLiteral("mods"), tr("Show the mods"), QStringLiteral("secondary"), true));
    choices.append(choice(QStringLiteral("go"), tr("Play anyway"), fixable ? QStringLiteral("secondary") : QStringLiteral("primary")));
    if (fixable)
        choices.append(choice(QStringLiteral("fix"), question.fixLabel, QStringLiteral("primary")));
    ask(QStringLiteral("mods"), question.title, question.detail, question.items, choices, [this](const QString& key) {
        if (key == QLatin1String("fix"))
            return fixMods();
        if (key != QLatin1String("go"))
            return finish(QStringLiteral("cancelled"));
        next();
    }, question.notes);
}

void PlayRun::fixMods()
{
    Task* fix = m_hooks.mods.fix();
    if (!fix)
        return next();
    setPhase(Phase::Checking);
    emit stage(tr("Getting the mods ready"), -1);
    watch(fix, [this, task = QPointer<Task>(fix)] {
        if (m_cancelled || (task && task->getState() == Task::State::AbortedByUser))
            return finish(QStringLiteral("cancelled"));
        if (task && task->getState() == Task::State::Failed) {
            ModQuestion question;
            question.title = tr("That did not work");
            question.detail = task->failReason().trimmed() + QLatin1Char(' ') + tr("Nothing was left half installed.");
            return askAboutMods(question);
        }
        // What was put in can need something itself, and the jars know that.
        m_modsDone = false;
        next();
    });
}

void PlayRun::runPush()
{
    m_pushDone = true;
    Task* push = m_hooks.sharedPush ? m_hooks.sharedPush() : nullptr;
    if (!push)
        return next();
    setPhase(Phase::Pushing);
    emit stage(tr("Sending your changes"), -1);
    watch(push, [this, task = QPointer<Task>(push)] {
        if (m_cancelled)
            return finish(QStringLiteral("cancelled"));
        if (task && task->getState() == Task::State::Failed && !m_lineLost)
            emit pushTrouble(task->failReason());
        next();
    });
}

void PlayRun::runSignIn()
{
    m_signedIn = true;
    Task* check = m_hooks.signIn ? m_hooks.signIn(m_accountId) : nullptr;
    if (!check)
        return next();
    setPhase(Phase::SigningIn);
    emit stage(tr("Signing in"), -1);
    watch(check, [this, task = QPointer<Task>(check)] {
        if (m_cancelled)
            return finish(QStringLiteral("cancelled"));
        if (task && task->getState() == Task::State::AbortedByUser && !m_lineLost)
            return finish(QStringLiteral("cancelled"));
        // The account says how it went; the checks read it again.
        next();
    });
}

void PlayRun::runStart()
{
    setPhase(Phase::Starting);
    emit stage(tr("Getting ready"), -1);
    QString why;
    Task* controller = m_hooks.start ? m_hooks.start(m_accountId, &why) : nullptr;
    if (!controller)
        return finish(QStringLiteral("failed"), why.isEmpty() ? tr("The launcher could not start this instance.") : why, fixForReason(why));
    m_game = controller;
    emit gameStarting(controller);
    // Not `finished`: the launcher drops the controller in its own slot on that signal, which
    // can come first and leave nobody to hear the rest. These three always come before it.
    connect(controller, &Task::aborted, this, [this] {
        if (!m_over)
            finish(m_up ? QStringLiteral("closed") : QStringLiteral("cancelled"));
    });
    connect(controller, &Task::failed, this, [this, controller](QString reason) {
        if (m_over)
            return;
        if (m_cancelled)
            return finish(m_up ? QStringLiteral("closed") : QStringLiteral("cancelled"));
        // Up and then crashed: the instance page tells that story.
        if (m_up)
            return finish(QStringLiteral("closed"));
        reason = reason.trimmed();
        // The words are only for what does not say it itself: they are found in English and nowhere else.
        const QString fix = controller->failFix();
        finish(QStringLiteral("failed"), reason, fix.isEmpty() ? fixForReason(reason) : fix);
    });
    connect(controller, &Task::succeeded, this, [this] {
        if (!m_over)
            finish(m_cancelled && !m_up ? QStringLiteral("cancelled") : QStringLiteral("closed"));
    });
}

void PlayRun::gameCameUp()
{
    if (m_over || m_up)
        return;
    m_up = true;
    setPhase(Phase::Up);
}

void PlayRun::lineLost()
{
    if (m_over || m_cancelled || !waitsForServer())
        return;
    m_lineLost = true;
    Task* task = m_task;
    if (!task || !task->isRunning())
        return;
    // Stopped the way Cancel stops it, and then the start goes on. One that cannot stop is left to finish by itself,
    // but not a pack update: it is at the step that puts files in place, and the game must not start in the middle of it.
    if (task->abort() || m_phase == Phase::Updating)
        return;
    task->disconnect(this);
    m_task = nullptr;
    next();
}

void PlayRun::cancel()
{
    if (m_over)
        return;
    m_cancelled = true;
    switch (m_phase) {
        case Phase::Idle:
        case Phase::Asking:
            // A question from inside a task (the shared pack's files) leaves that task waiting.
            if (m_task && m_task->isRunning())
                m_task->abort();
            closeQuestion();
            finish(QStringLiteral("cancelled"));
            return;
        case Phase::SigningIn:
            // The check belongs to the account, and others wait for it too: it goes on, and this start no longer follows it.
            finish(QStringLiteral("cancelled"));
            return;
        case Phase::Updating:
        case Phase::Checking:
        case Phase::Pushing:
            // A task that cannot stop is left to finish on its own; nothing waits for it.
            if (m_task && m_task->isRunning() && m_task->abort())
                return;
            finish(QStringLiteral("cancelled"));
            return;
        case Phase::Starting:
        case Phase::Up:
            if (m_game && m_game->isRunning()) {
                m_game->abort();
                return;
            }
            // Not running yet: the start is waiting for its turn, and the abort lands there.
            if (m_game) {
                m_game->abort();
                return;
            }
            finish(m_up ? QStringLiteral("closed") : QStringLiteral("cancelled"));
            return;
        case Phase::Over:
            return;
    }
}

void PlayRun::finish(const QString& how, const QString& detail, const QString& fix, const QString& fixLabel)
{
    if (m_over)
        return;
    m_over = true;
    closeQuestion();
    setPhase(Phase::Over);
    QString label = fixLabel;
    if (label.isEmpty()) {
        if (fix == QLatin1String("java"))
            label = tr("Choose Java");
        else if (fix == QLatin1String("signInAgain") || fix == QLatin1String("signIn"))
            label = tr("Sign in again");
        else if (fix == QLatin1String("memory"))
            label = tr("Give it less");
        else if (fix == QLatin1String("files"))
            label = tr("Repair files");
        else if (fix == QLatin1String("sandbox"))
            label = tr("Play without it once");
    }
    emit ended(how, detail, fix, label);
}

}  // namespace PlayFlow
