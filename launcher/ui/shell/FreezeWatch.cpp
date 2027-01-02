// SPDX-License-Identifier: GPL-3.0-only
#include "FreezeWatch.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QtConcurrentRun>

#include <algorithm>
#include <utility>

#include "Application.h"
#include "BaseInstance.h"
#include "FileSystem.h"
#include "KeptFile.h"
#include "NoticesBackend.h"
#include "crashfix/ModHold.h"
#include "java/JavaInstall.h"
#include "java/JavaInstallList.h"
#include "java/JavaUtils.h"
#include "launch/LaunchTask.h"
#include "launch/LogModel.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/runtime/ModCheck.h"
#include "portalsocial/RunNotes.h"
#include "sandbox/BoxSession.h"
#include "settings/SettingsObject.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Portal {

namespace {

constexpr int kEveryMs = 5000;
// "Wait" is good for this long.
constexpr int kWaitSeconds = 180;
// The game needs a moment to write its threads down.
constexpr int kAnswerMs = 3000;
const QString kWait = QStringLiteral("freeze.wait:");
const QString kEnd = QStringLiteral("freeze.end:");

QString keyOf(const QString& instanceId)
{
    return QStringLiteral("froze.") + instanceId;
}

enum class Shown { Yes, No, Unknown };

#ifdef Q_OS_WIN
struct Search {
    DWORD pid = 0;
    bool found = false;
    bool open = false;
};

BOOL CALLBACK lookAt(HWND window, LPARAM into)
{
    auto* search = reinterpret_cast<Search*>(into);
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid != search->pid || !IsWindowVisible(window))
        return TRUE;
    search->found = true;
    if (!IsIconic(window))
        search->open = true;
    return TRUE;
}
#endif

// Whether the game's window is there to see. A hidden one may have nothing to draw for, which is no trouble.
Shown shown(qint64 pid)
{
#ifdef Q_OS_WIN
    Search search;
    search.pid = static_cast<DWORD>(pid);
    EnumWindows(lookAt, reinterpret_cast<LPARAM>(&search));
    return search.open ? Shown::Yes : search.found ? Shown::No : Shown::Unknown;
#else
    Q_UNUSED(pid)
    return Shown::Unknown;
#endif
}

}  // namespace

FreezeWatch* FreezeWatch::get()
{
    static QPointer<FreezeWatch> watch;
    if (!watch)
        watch = new FreezeWatch(qApp);
    return watch;
}

FreezeWatch::FreezeWatch(QObject* parent) : QObject(parent)
{
    m_timer.setInterval(kEveryMs);
    connect(&m_timer, &QTimer::timeout, this, &FreezeWatch::look);
}

ThreadDump::Game FreezeWatch::gameOf(BaseInstance* instance)
{
    ThreadDump::Game game;
    LaunchTask* task = instance->getLaunchTask();
    game.pid = task ? task->pid() : -1;
    game.java = FS::ResolveExecutable(instance->settings()->get("JavaPath").toString());
    game.direct = instance->getWrapperCommand().trimmed().isEmpty() && !instance->settings()->get("JvmArgs").toString().contains(QLatin1String("-Xrs"));
    if (JavaInstallList* known = APPLICATION->javalist(); known->isLoaded()) {
        for (int i = 0; i < known->count(); i++) {
            if (const auto java = std::dynamic_pointer_cast<JavaInstall>(known->at(i)))
                game.otherJavas.append(java->path);
        }
    }
    if (Sandbox::BoxSession::of(instance->id())) {
        game.direct = false;
        game.inside = [id = instance->id()](QObject* context, std::function<void(const QStringList&)> done) {
            auto* session = Sandbox::BoxSession::of(id);
            return session && session->askThreads(context, std::move(done));
        };
    }
    game.findOthers = [] { return QStringList(JavaUtils().FindJavaPaths()); };
    return game;
}

void FreezeWatch::watch(BaseInstance* instance)
{
    // A test of the search for a broken mod is looked after by the search.
    if (!instance || ModHold::live(instance->instanceRoot()))
        return;
    over(instance->id());
    Game game;
    game.id = instance->id();
    game.instance = instance;
    game.meter = std::make_shared<Standstill::Meter>();
    m_games.insert(game.id, game);
    if (NoticeCentre* centre = NoticeCentre::get()) {
        connect(centre, &NoticeCentre::acted, this, &FreezeWatch::acted, Qt::UniqueConnection);
    }
    m_timer.start();
}

void FreezeWatch::over(const QString& instanceId)
{
    const auto it = m_games.find(instanceId);
    if (it == m_games.end())
        return;
    if (it->said)
        NoticeCentre::settle(keyOf(instanceId));
    if (it->dump)
        it->dump->deleteLater();
    m_games.erase(it);
    if (m_games.isEmpty())
        m_timer.stop();
}

void FreezeWatch::look()
{
    for (Game& game : m_games) {
        if (game.reading || !game.instance)
            continue;
        game.reading = true;
        QPointer<FreezeWatch> self(this);
        (void)QtConcurrent::run([self, id = game.id, from = game.read, meter = game.meter, path = PortalSocial::RunNotes::framesPath(game.instance->instanceRoot())] {
            qint64 read = from;
            QFile file(path);
            if (file.open(QIODevice::ReadOnly)) {
                // A shorter file is a new one.
                if (file.size() < read)
                    read = 0;
                if (file.seek(read)) {
                    const QByteArray more = file.read(4 * 1024 * 1024);
                    read += more.size();
                    meter->feed(more);
                }
            }
            const int still = meter->still();
            const bool stuck = meter->stuck();
            QMetaObject::invokeMethod(
                qApp,
                [self, id, meter, read, still, stuck] {
                    if (!self)
                        return;
                    // Another game of the same instance may have begun.
                    if (const auto it = self->m_games.constFind(id); it != self->m_games.cend() && it->meter == meter)
                        self->heard(id, read, still, stuck);
                },
                Qt::QueuedConnection);
        });
    }
}

void FreezeWatch::heard(const QString& id, qint64 read, int still, bool stuck)
{
    Game& game = m_games[id];
    game.reading = false;
    game.read = read;
    game.still = still;
    if (still == 0) {
        // The picture is back, and everything about the last time is over.
        game.notBefore = 0;
        game.threads.clear();
        game.place = {};
        if (std::exchange(game.said, false))
            NoticeCentre::settle(keyOf(id));
        return;
    }
    if (stuck && !game.said && !game.asking && still >= game.notBefore)
        ask(game);
}

void FreezeWatch::ask(Game& game)
{
    LaunchTask* task = game.instance ? game.instance->getLaunchTask() : nullptr;
    // Looked at again in a moment: the window may come back.
    if (!task || task->pid() <= 0 || shown(task->pid()) == Shown::No)
        return;
    if (!game.dump) {
        game.dump = new ThreadDump(this);
        const QString id = game.id;
        connect(game.dump, &ThreadDump::finished, this, [this, id](const QStringList& lines) { answered(id, lines); });
        connect(game.dump, &ThreadDump::askedGame, this, [this, id] { QTimer::singleShot(kAnswerMs, this, [this, id] { readAnswer(id); }); });
        connect(game.dump, &ThreadDump::failed, this, [this, id](bool) { answered(id, {}); });
    }
    if (game.dump->busy())
        return;
    game.asking = true;
    game.dump->start(gameOf(game.instance));
}

void FreezeWatch::readAnswer(const QString& id)
{
    const auto it = m_games.constFind(id);
    if (it == m_games.cend() || !it->instance)
        return;
    LaunchTask* task = it->instance->getLaunchTask();
    const QString text = task && task->getLogModel() ? task->getLogModel()->toPlainText() : QString();
    const qsizetype at = text.lastIndexOf(QLatin1String("Full thread dump"));
    answered(id, at < 0 ? QStringList() : text.mid(at).split(QLatin1Char('\n')));
}

void FreezeWatch::answered(const QString& id, const QStringList& threads)
{
    const auto it = m_games.constFind(id);
    if (it == m_games.cend() || !it->instance)
        return;
    const auto* minecraft = dynamic_cast<const MinecraftInstance*>(it->instance.data());
    QPointer<FreezeWatch> self(this);
    (void)QtConcurrent::run([self, id, threads, meter = it->meter, mods = minecraft ? minecraft->modsRoot() : QString()] {
        const QList<::Runtime::ModFile> files = threads.isEmpty() || mods.isEmpty() ? QList<::Runtime::ModFile>() : ::Runtime::readModFolder(mods);
        const Standstill::Place place = Standstill::placeIn(threads, CrashTrace::Owners(files));
        QMetaObject::invokeMethod(
            qApp,
            [self, id, threads, place, meter] {
                if (!self)
                    return;
                const auto game = self->m_games.find(id);
                if (game == self->m_games.end() || game->meter != meter || !game->instance)
                    return;
                game->asking = false;
                // It came back while it was asked.
                if (game->still == 0)
                    return;
                LaunchTask* task = game->instance->getLaunchTask();
                const Shown window = task ? shown(task->pid()) : Shown::Unknown;
                // Only waiting for the screen, or nothing but a missing picture to go by where a window cannot be seen from
                // here: not enough to say that anything is wrong. Asked again later.
                if (place.onScreen || window == Shown::No || (window == Shown::Unknown && !place.known)) {
                    game->notBefore = game->still + kWaitSeconds;
                    return;
                }
                game->threads = threads;
                game->place = place;
                self->say(*game);
            },
            Qt::QueuedConnection);
    });
}

void FreezeWatch::say(Game& game)
{
    game.said = true;
    const int minutes = std::max(1, game.still / 60);
    Notices::Notice n;
    n.key = keyOf(game.id);
    n.stamp = QString::number(QDateTime::currentMSecsSinceEpoch());
    n.act = Notices::Act::Fix;
    n.weight = Notices::Weight::Now;
    n.icon = QStringLiteral("circle-alert");
    n.title = tr("%1 is not responding").arg(game.instance->name());
    n.detail = game.place.mod.isEmpty() ? tr("There was no new picture for %Ln minutes. It may still come back. Ending it loses what was not saved.", "", minutes)
                                        : tr("There was no new picture for %Ln minutes. It is waiting in %1. It may still come back. Ending it loses what was not saved.", "", minutes).arg(game.place.mod);
    n.button = tr("End it");
    n.action = kEnd + game.id;
    n.other = tr("Wait");
    n.otherAction = kWait + game.id;
    n.page = QStringLiteral("instance");
    n.args = { { "id", game.id }, { "tab", "logs" } };
    // The one thing that cannot wait for the end of the game.
    n.evenPlaying = true;
    n.answerable = true;
    n.passing = true;
    n.at = QDateTime::currentMSecsSinceEpoch();
    NoticeCentre::tell(n);
}

void FreezeWatch::acted(const QString& action, const QString& key)
{
    if (action.startsWith(kWait)) {
        const auto game = m_games.find(action.mid(kWait.size()));
        NoticeCentre::settle(key);
        if (game == m_games.end())
            return;
        game->said = false;
        game->notBefore = game->still + kWaitSeconds;
    } else if (action.startsWith(kEnd)) {
        NoticeCentre::settle(key);
        end(action.mid(kEnd.size()));
    }
}

void FreezeWatch::end(const QString& id)
{
    const auto game = m_games.constFind(id);
    // The picture came back in the moment before the press: then there is nothing to end.
    if (game == m_games.cend() || !game->instance || !game->said || game->still == 0)
        return;
    LaunchTask* task = game->instance->getLaunchTask();
    if (!task)
        return;
    const QDateTime now = QDateTime::currentDateTime();
    const QString folder = FS::PathCombine(game->instance->gameRoot(), QStringLiteral("crash-reports"));
    // Written before the game goes, as its end is what makes everybody look for it. Small enough not to wait for.
    if (QDir().mkpath(folder))
        (void)KeptFile::save(FS::PathCombine(folder, QStringLiteral("crash-") + now.toString(QStringLiteral("yyyy-MM-dd_HH.mm.ss")) + QStringLiteral("-stood-still.txt")),
                             Standstill::reportOf(game->place, game->still, game->threads, now).toUtf8());
    // The press was the answer: nobody is asked a second time.
    (void)task->abort();
}

}  // namespace Portal
