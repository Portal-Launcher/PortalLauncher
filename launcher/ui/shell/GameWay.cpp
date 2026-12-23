// SPDX-License-Identifier: GPL-3.0-only
#include "GameWay.h"

#include <QAbstractItemModel>

#include <algorithm>

#include "Application.h"
#include "InstanceList.h"
#include "launch/LaunchTask.h"
#include "launch/LogModel.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/RuntimeLaunch.h"
#include "net/MakeWay.h"
#include "net/SpeedLimit.h"
#include "portalaccount/PlaySession.h"
#include "portalaccount/Worlds.h"

namespace Portal {

namespace {

constexpr int LOOK_MS = 4000;

// The game itself is up: not on its way there, and not one started ahead that waits for Play.
bool isUp(MinecraftInstance* instance)
{
    LaunchTask* task = instance->isRunning() ? instance->getLaunchTask() : nullptr;
    if (!task || task->pid() <= 0)
        return false;
    const auto runtime = instance->runtimeLaunch();
    return !runtime || !runtime->gateHeld();
}

}  // namespace

void GameWay::start()
{
    static QPointer<GameWay> one;
    if (!one)
        one = new GameWay(APPLICATION);
}

GameWay::GameWay(QObject* parent) : QObject(parent)
{
    m_looks.setInterval(LOOK_MS);
    connect(&m_looks, &QTimer::timeout, this, &GameWay::look);
    connect(APPLICATION, &Application::updateAllowedChanged, this, [this](bool idle) {
        if (idle)
            m_looks.stop();
        else
            m_looks.start();
        look();
    });
    if (!APPLICATION->updatesAreAllowed()) {
        m_looks.start();
        look();
    }
}

void GameWay::look()
{
    using Play = Net::MakeWay::Play;
    Play play = Play::None;
    // A start somebody waits for gets the whole line, also with another game up.
    bool starting = false;
    QHash<QString, Game> games;
    InstanceList* all = m_looks.isActive() ? APPLICATION->instances() : nullptr;
    for (int i = 0; all && i < all->count(); i++) {
        MinecraftInstance* instance = all->at(i);
        if (!instance->isRunning())
            continue;
        if (!isUp(instance)) {
            LaunchTask* task = instance->getLaunchTask();
            starting = starting || !task || task->pid() <= 0;
            continue;
        }
        Game game = m_games.take(instance->id());
        listen(game, instance->getLaunchTask()->getLogModel().get());
        play = game.online || play == Play::Together ? Play::Together : Play::Alone;
        games.insert(instance->id(), game);
    }
    for (const Game& over : std::as_const(m_games)) {
        if (over.log)
            over.log->disconnect(this);
    }
    m_games = games;

    // Friends in this world, or this PC in a friend's: that line is Portal's own, so how it does is known.
    bool measured = false;
    bool busy = false;
    const auto feel = [&measured, &busy](const PortalAccount::Line& line) {
        measured = measured || line.delay >= 0;
        busy = busy || line.busy || line.quiet;
    };
    if (play != Play::None && PortalAccount::Worlds::get()) {
        for (const PortalAccount::Worlds::Guest& guest : PortalAccount::Worlds::get()->guests()) {
            if (!guest.here)
                continue;
            play = Play::Together;
            feel(guest.line);
        }
        const PortalAccount::Worlds::Visit& visit = PortalAccount::Worlds::get()->visit();
        if (visit.step == PortalAccount::Worlds::Visit::Step::There && !visit.left) {
            play = Play::Together;
            feel(visit.line);
        }
    }

    Net::SpeedLimit* limit = Net::SpeedLimit::get();
    limit->setPlay(play);
    limit->setStarting(starting);
    // Nothing is known about the line to somebody else's server, so there it stays as it began.
    if (measured)
        limit->felt(busy);
}

// The same lines the console gets. Only a server and a world of one's own matter here.
void GameWay::listen(Game& game, LogModel* log)
{
    if (!log || game.log == log)
        return;
    if (game.log)
        game.log->disconnect(this);
    game.log = log;
    using Says = PortalAccount::LogLine::Says;
    const auto place = [](const QString& line, bool before) {
        const PortalAccount::LogLine said = PortalAccount::readLogLine(line);
        if (said.says == Says::Connecting || (said.says == Says::Realms && !said.what.isEmpty()))
            return true;
        return said.says == Says::OwnWorld ? false : before;
    };
    game.online = false;
    for (int row = 0; row < log->rowCount(); row++)
        game.online = place(log->data(log->index(row, 0), Qt::DisplayRole).toString(), game.online);
    connect(log, &QAbstractItemModel::rowsInserted, this, [this, log, place](const QModelIndex&, int first, int last) {
        const auto found = std::find_if(m_games.begin(), m_games.end(), [log](const Game& one) { return one.log == log; });
        if (found == m_games.end())
            return;
        for (int row = first; row <= last; row++)
            found->online = place(log->data(log->index(row, 0), Qt::DisplayRole).toString(), found->online);
    });
}

}  // namespace Portal
