// SPDX-License-Identifier: GPL-3.0-only
// Setting a game aside from the new window: its world is saved, then it stands still without its memory until Continue.
#include "ShellLibrary.h"

#include <QDir>
#include <QFutureWatcher>
#include <QPointer>
#include <QTimer>
#include <QtConcurrentRun>

#include "Application.h"
#include "InstanceItem.h"
#include "ShellApp.h"
#include "launch/LaunchTask.h"
#include "launch/LogModel.h"
#include "minecraft/MinecraftInstance.h"
#include "playflow/GameWindow.h"

namespace Portal {

namespace {

// A paused world is let go on for a moment, so that the game pauses it once more and saves what there is now.
constexpr int kPlayOnMs = 300;
constexpr int kAnswerMs = 3000;
constexpr int kTries = 2;
// Saving goes on in the background after the game has said so. It is over when next to nothing was written for a while: a
// paused game still writes a few bytes now and then.
constexpr int kLookMs = 250;
constexpr int kQuietLooks = 6;
constexpr qint64 kNextToNothing = 2048;
constexpr int kMostLooks = 120;

qint64 pidOf(MinecraftInstance* instance)
{
    LaunchTask* task = instance && instance->isRunning() ? instance->getLaunchTask() : nullptr;
    return task ? task->pid() : 0;
}

QString asideFile()
{
    return QDir(APPLICATION->dataRoot()).filePath(QStringLiteral("portal-aside.json"));
}

QString room(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

}  // namespace

bool Library::canSetAside(InstanceItem* item) const
{
    MinecraftInstance* instance = item->instance();
    return instance && item->running() && item->asideState().isEmpty() && !item->closing() && PlayFlow::canSetAside(pidOf(instance)) &&
           !PlayFlow::openWorldIn(instance->worldDir()).isEmpty();
}

void Library::setAside(QObject* object)
{
    InstanceItem* item = cast(object);
    if (!item || !item->instance() || !item->running() || !item->asideState().isEmpty() || item->closing())
        return;
    if (!canSetAside(item)) {
        if (App::current())
            App::current()->toast(QStringLiteral("info"), tr("The game can't be set aside now"), tr("It works while you're in one of your own worlds. A server would disconnect you."));
        return;
    }
    LaunchTask* task = item->instance()->getLaunchTask();
    LogModel* log = task->getLogModel().get();
    const qint64 pid = pidOf(item->instance());
    item->setAsideState(QStringLiteral("going"));

    // Everything that waits for this one game hangs on it.
    auto* wait = new QObject(item);
    const auto over = [wait, item = QPointer<InstanceItem>(item)] {
        wait->deleteLater();
        if (item && item->asideState() == QLatin1String("going"))
            item->setAsideState(QString());
    };
    connect(item, &InstanceItem::activityChanged, wait, [item, over] {
        if (!item->running())
            over();
    });

    auto* answer = new QTimer(wait);
    answer->setSingleShot(true);
    answer->setInterval(kAnswerMs);
    const auto ask = [wait, answer, pid](bool first) {
        PlayFlow::pressEscape(pid, first);
        QTimer::singleShot(kPlayOnMs, wait, [pid] { PlayFlow::lookAway(pid); });
        answer->start();
    };
    connect(answer, &QTimer::timeout, wait, [this, wait, item, over, ask] {
        const int tries = wait->property("tries").toInt() + 1;
        wait->setProperty("tries", tries);
        if (tries < kTries) {
            ask(false);
            return;
        }
        over();
        if (App::current())
            App::current()->toast(QStringLiteral("warning"), tr("The game couldn't be set aside"), tr("The game didn't pause, so your world wasn't saved. This happens when your world is open to others. The game is still running."));
    });
    connect(log, &QAbstractItemModel::rowsInserted, wait, [this, wait, answer, log, item, pid, over](const QModelIndex&, int first, int last) {
        bool saves = false;
        for (int row = first; row <= last && !saves; row++)
            saves = PlayFlow::saysItSaves(log->data(log->index(row, 0), Qt::DisplayRole).toString());
        if (!saves || wait->property("saving").toBool())
            return;
        wait->setProperty("saving", true);
        answer->stop();
        auto* looks = new QTimer(wait);
        looks->setInterval(kLookMs);
        connect(looks, &QTimer::timeout, wait, [this, wait, looks, item, pid, over, written = qint64(-1), quiet = 0, looked = 0]() mutable {
            const qint64 now = PlayFlow::writtenBy(pid);
            quiet = written >= 0 && now - written <= kNextToNothing ? quiet + 1 : 0;
            written = now;
            if (quiet < kQuietLooks && ++looked < kMostLooks)
                return;
            looks->stop();
            // Off this thread: letting go of several gigabytes takes a moment.
            auto* going = new QFutureWatcher<std::optional<PlayFlow::AsideGame>>(this);
            connect(going, &QFutureWatcherBase::finished, this, [this, going, id = item->instanceId(), over] {
                going->deleteLater();
                over();
                wentAside(id, going->result());
            });
            m_goingAside.removeIf([](const auto& one) { return one.isFinished(); });
            m_goingAside.append(QtConcurrent::run(&PlayFlow::setAside, pid));
            going->setFuture(m_goingAside.constLast());
        });
        looks->start();
    });
    ask(true);
}

void Library::wentAside(const QString& id, const std::optional<PlayFlow::AsideGame>& game)
{
    InstanceItem* item = m_byId.value(id);
    if (game)
        m_aside.insert(id, *game);
    // One that nobody could find again is not left standing.
    if (!game || !item || !item->instance() || !item->running() || !PlayFlow::writeAside(asideFile(), m_aside.values())) {
        if (game)
            PlayFlow::wake(*game);
        m_aside.remove(id);
        PlayFlow::writeAside(asideFile(), m_aside.values());
        if (item && item->running() && App::current())
            App::current()->toast(QStringLiteral("warning"), tr("The game couldn't be set aside"), tr("Your world is saved and the game is still running."));
        return;
    }
    item->setAsideState(QStringLiteral("aside"));
    item->instance()->setAside(true);
    qInfo() << "Set aside" << id << "which held" << game->before << "bytes and now holds" << game->after;
    if (App::current())
        App::current()->toast(QStringLiteral("success"), tr("Your game is set aside"),
                              tr("Your world is saved and %1 of memory is free again. Press Continue to go on where you were.").arg(room(qMax<qint64>(0, game->before - game->after))));
}

// Ended while it stood still, by the task manager say.
void Library::asideEnded(InstanceItem* item)
{
    if (!m_aside.remove(item->instanceId()))
        return;
    PlayFlow::writeAside(asideFile(), m_aside.values());
    item->setAsideState(QString());
}

bool Library::wakeGame(InstanceItem* item, bool show)
{
    const QString id = item->instanceId();
    const auto found = m_aside.constFind(id);
    if (found == m_aside.constEnd())
        return false;
    const PlayFlow::AsideGame game = *found;
    if (!PlayFlow::wake(game, show)) {
        qWarning() << "The game of" << id << "did not wake up.";
        return false;
    }
    m_aside.erase(found);
    PlayFlow::writeAside(asideFile(), m_aside.values());
    item->setAsideState(QString());
    if (item->instance())
        item->instance()->setAside(false);
    return true;
}

// The window goes, and with it the only way back into them.
void Library::leaveNoneAside()
{
    for (auto& going : m_goingAside) {
        going.waitForFinished();
        if (const auto game = going.result(); game)
            m_aside.insert(QString::number(game->pid), *game);
    }
    for (const PlayFlow::AsideGame& game : std::as_const(m_aside))
        PlayFlow::wake(game);
    if (!m_aside.isEmpty())
        PlayFlow::writeAside(asideFile(), {});
}

void Library::wakeAll()
{
    const QStringList ids = m_aside.keys();
    for (const QString& id : ids) {
        if (InstanceItem* item = m_byId.value(id))
            wakeGame(item, true);
        else
            PlayFlow::wake(m_aside.take(id));
    }
}

}  // namespace Portal
