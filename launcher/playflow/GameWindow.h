// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QStringList>

// A game that is up: how it is asked to close, and where in it the player is.
namespace PlayFlow {

// Whether the game of that process can be asked: on Windows that takes a window.
bool canAskToClose(qint64 pid);
// As if the player pressed the window's cross: the game saves and goes.
bool askToClose(qint64 pid);

// The server the game went to last, going by its log, as Play takes it. Empty for a world of the player's own, a
// realm, and a friend's world that came in through Portal: none of those can be gone back to by an address.
class LastServer {
   public:
    void hear(const QString& line);
    QString address() const { return m_address; }

   private:
    QString m_address;
    // Realms spoke just before: the next address is a realm's.
    bool m_realms = false;
};

// The world the game has open, as its folder's name in `saves`. Empty when it has none, or an old game does not show it.
QString openWorldIn(const QString& saves);

}  // namespace PlayFlow
