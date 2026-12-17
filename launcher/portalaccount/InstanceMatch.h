// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>

#include "People.h"

// Which of the instances here can join the game a friend is in.
namespace PortalAccount {

struct Candidate {
    QString id;
    Game game;
    qint64 lastPlayed = 0;
    bool running = false;
};

struct Match {
    enum class Fit {
        None,      // nothing here runs that Minecraft version
        Version,   // the version, but another loader: fine for a vanilla friend, risky for a modded one
        Loader,    // version and loader, another pack: the friend's mods may be missing
        Pack,      // the very same pack
    };
    QString id;
    Fit fit = Fit::None;
    // Good enough to start without asking.
    bool sure = false;
};

// The best one, the last played of equals. A running one wins over a better one that is not only when
// it fits for sure: nobody wants a second game open by surprise.
Match matchInstance(const Game& wanted, const QList<Candidate>& here);

}  // namespace PortalAccount
