// SPDX-License-Identifier: GPL-3.0-only
// Closing a game from the new window the way the player would, so that it saves, and starting it again where they were.
#include "ShellLibrary.h"

#include <QDeadlineTimer>
#include <QPointer>
#include <QTimer>

#include "Application.h"
#include "DiscoverJob.h"
#include "InstanceItem.h"
#include "ShellApp.h"
#include "UpdatesBackend.h"
#include "launch/LaunchTask.h"
#include "launch/LogModel.h"
#include "minecraft/MinecraftInstance.h"
#include "modplatform/modrinth/shared/ModrinthSharedTurn.h"
#include "playflow/GameWindow.h"
#include "playflow/PlayRun.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

namespace {

// Long enough for most worlds to be saved. After that the player is asked, never the game stopped by itself.
constexpr int kSavingMs = 30 * 1000;
// What waited for the game to close is put in place within seconds.
constexpr int kPlacingMs = 60 * 1000;

qint64 pidOf(MinecraftInstance* instance)
{
    LaunchTask* task = instance && instance->isRunning() ? instance->getLaunchTask() : nullptr;
    return task ? task->pid() : 0;
}

// A scripted run mostly only plays at having a game up. When it did start one, that one is closed for real.
bool pretended([[maybe_unused]] MinecraftInstance* instance)
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested() && pidOf(instance) <= 0;
#else
    return false;
#endif
}

bool canClose(MinecraftInstance* instance)
{
    // One that stands still has no window to show, and gets it back before it is asked.
    return instance->isAside() || pretended(instance) || PlayFlow::canAskToClose(pidOf(instance));
}

struct Spot {
    QString world;
    QString server;
    // Minecraft can be started right into it.
    bool back = false;
};

Spot spotOf(MinecraftInstance* instance)
{
    Spot out;
    out.world = PlayFlow::openWorldIn(instance->worldDir());
    if (!out.world.isEmpty()) {
        out.back = instance->traits().contains(QStringLiteral("feature:is_quick_play_singleplayer"));
        return out;
    }
    LaunchTask* task = instance->getLaunchTask();
    if (!task)
        return out;
    PlayFlow::LastServer last;
    const auto log = task->getLogModel();
    for (int row = 0; log && row < log->rowCount(); row++)
        last.hear(log->data(log->index(row, 0), Qt::DisplayRole).toString());
    out.server = last.address();
    out.back = !out.server.isEmpty();
    return out;
}

QVariantMap choice(const char* key, const QString& label, const char* tone)
{
    return { { "key", key }, { "label", label }, { "tone", tone }, { "fix", false } };
}

}  // namespace

void Library::askToStop(InstanceItem* item)
{
    if (m_closing.contains(item->instanceId())) {
        askStillOpen(item);
        return;
    }
    const QString id = QStringLiteral("stop:") + item->instanceId();
    QString title = tr("Stop %1?").arg(item->name());
    QString detail;
    QVariantList choices{ choice("keep", tr("Keep playing"), "secondary") };
    if (item->running() && canClose(item->instance())) {
        const Spot spot = spotOf(item->instance());
        title = tr("Close %1?").arg(item->name());
        detail = !spot.world.isEmpty() ? (spot.back ? tr("Your world is saved first. Restart to come straight back into it.") : tr("Your world is saved first."))
                 : spot.back           ? tr("Restart to come straight back to the server.")
                                       : tr("The game saves before it closes.");
        if (canSetAside(item)) {
            detail += QLatin1Char(' ') + tr("Set it aside to free its memory and go on from the same spot later.");
            choices.append(choice("aside", tr("Set aside"), "secondary"));
        }
        choices.append(choice("again", tr("Restart"), "secondary"));
        choices.append(choice("close", tr("Close the game"), "primary"));
    } else {
        detail = item->running() ? tr("The game will close right away without saving. You'll lose anything since your world last saved. Minecraft saves every few minutes and when you leave to the title screen.")
                                 : tr("It's still starting, so you won't lose anything.");
        choices.append(choice("stop", tr("Stop the game"), "danger"));
    }
    m_questions.insert(id, item->instanceId());
    emit launchAsked(QVariantMap{ { "id", id },
                                  { "what", "stopGame" },
                                  { "instanceId", item->instanceId() },
                                  { "instanceName", item->name() },
                                  { "title", title },
                                  { "detail", detail },
                                  { "items", QStringList() },
                                  { "choices", choices },
                                  { "blocked", false } });
}

// It was asked to close and is still there.
void Library::askStillOpen(InstanceItem* item)
{
    const QString id = QStringLiteral("stop:") + item->instanceId();
    m_questions.insert(id, item->instanceId());
    emit launchAsked(QVariantMap{ { "id", id },
                                  { "what", "stopGame" },
                                  { "instanceId", item->instanceId() },
                                  { "instanceName", item->name() },
                                  { "title", tr("%1 is still closing").arg(item->name()) },
                                  { "detail", tr("Saving a large world can take a while. If you stop the game now, you may lose anything since your world last saved.") },
                                  { "items", QStringList() },
                                  { "choices", QVariantList{ choice("keep", tr("Keep waiting"), "primary"), choice("stop", tr("Stop without saving"), "danger") } },
                                  { "blocked", false } });
}

void Library::stopAnswered(InstanceItem* item, const QString& answer)
{
    if (answer == QLatin1String("again")) {
        closeGame(item, true);
    } else if (answer == QLatin1String("aside")) {
        setAside(item);
    } else if (answer == QLatin1String("close")) {
        closeGame(item, false);
    } else if (answer == QLatin1String("stop")) {
        if (PlayFlow::PlayRun* run = m_runs.value(item->instanceId()))
            run->cancel();
        else if (!pretended(item->instance()))
            APPLICATION->stopQuietly(item->instance());
        else
            item->stageLaunch(QStringLiteral("closed"), 0, QString());
    }
}

void Library::restart(QObject* object)
{
    InstanceItem* item = cast(object);
    if (!item || !item->instance() || !item->running())
        return;
    if (canClose(item->instance()))
        closeGame(item, true);
    else
        askToStop(item);
}

void Library::closeGame(InstanceItem* item, bool again)
{
    const QString id = item->instanceId();
    if (m_closing.contains(id) || !item->running())
        return;
    QVariantMap target;
    bool installs = false;
    if (again) {
        target = m_playedWith.value(id);
        const Spot spot = spotOf(item->instance());
        if (spot.back)
            target.insert(spot.world.isEmpty() ? QStringLiteral("server") : QStringLiteral("world"), spot.world.isEmpty() ? spot.server : spot.world);
        if (UpdatesBackend* updates = UpdatesBackend::active()) {
            const auto* job = qobject_cast<DiscoverJob*>(updates->runFor(id));
            installs = job && job->waitingFor() == QLatin1String("game");
        }
    }

    if (item->asideState() == QLatin1String("aside"))
        wakeGame(item, true);

    // Everything that waits for this one game hangs on it.
    auto* wait = new QObject(this);
    m_closing.insert(id, wait);
    item->setClosing(true);
    const auto over = [this, id, wait, item = QPointer<InstanceItem>(item)] {
        m_closing.remove(id);
        wait->deleteLater();
        const QString question = QStringLiteral("stop:") + id;
        if (m_questions.remove(question))
            emit launchQuestionClosed(question);
        if (item)
            item->setClosing(false);
    };
    connect(item, &QObject::destroyed, wait, over);

    auto* slow = new QTimer(wait);
    slow->setInterval(kSavingMs);
    connect(slow, &QTimer::timeout, wait, [this, item] {
        if (item->running())
            askStillOpen(item);
    });
    slow->start();

    connect(item, &InstanceItem::activityChanged, wait, [this, item, again, target, installs, over, wait, id] {
        if (item->running() || item->launching() || wait->property("gone").toBool())
            return;
        wait->setProperty("gone", true);
        const BaseInstance::Exit exit = item->instance() ? item->instance()->lastExit() : BaseInstance::Exit();
        // One that went down on its way out has something to show first.
        if (!again || !item->instance() || (exit.known && !exit.stoppedByLauncher && (exit.crashExit || exit.code != 0))) {
            over();
            return;
        }
        auto* ready = new QTimer(wait);
        ready->setInterval(250);
        auto* since = new QDeadlineTimer(kPlacingMs);
        connect(ready, &QObject::destroyed, this, [since] { delete since; });
        connect(ready, &QTimer::timeout, wait, [this, item, target, installs, over, id, since] {
            MinecraftInstance* instance = item->instance();
            if (!instance) {
                over();
                return;
            }
            // Started by hand meanwhile.
            if (item->running() || item->launching()) {
                over();
                return;
            }
            bool busy = m_runs.contains(id) || instance->isRunning() || instance->launchController() || ModrinthShared::PackTurn::get()->busy(instance->instanceRoot());
            if (installs && UpdatesBackend::active())
                busy = busy || UpdatesBackend::active()->runFor(id);
            if (busy && !since->hasExpired())
                return;
            over();
            launch(item, target);
        });
        ready->start();
    });

    if (pretended(item->instance())) {
        item->stageLaunch(QStringLiteral("closed"), 0, QString());
        return;
    }
    if (!PlayFlow::askToClose(pidOf(item->instance()))) {
        over();
        askToStop(item);
        return;
    }
    if (again && App::current())
        App::current()->toast(QStringLiteral("info"), tr("Restarting %1").arg(item->name()), tr("The game saves and closes first."));
}

}  // namespace Portal
