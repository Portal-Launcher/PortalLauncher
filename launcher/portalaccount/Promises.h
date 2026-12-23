// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QString>

#include <optional>

#include "People.h"

namespace PortalAccount {

// Friends who said "I'm in" when the player was up for a game. Playing ends being up for it, so who was in is kept here
// for the rest of that evening. It invites nobody: it only knows whom the host can be offered to invite, and into what.
class Promises {
   public:
    struct One {
        QString id;
        QString name;
        qint64 until = 0;
        // What it was for. Not valid and without a name: any game.
        Game game;
    };
    static constexpr qint64 kEvening = 12 * 3600 * 1000;

    static Promises read(const QJsonValue& kept, qint64 now);
    // Nothing when a newer Portal wrote what was read: it is left alone.
    std::optional<QJsonObject> json() const;

    // Once for each friend, the last thing they said. Never longer than an evening, whatever `until` says.
    void add(One one, qint64 now);
    bool drop(const QString& id);
    bool clear();
    bool isEmpty() const { return m_all.isEmpty(); }
    // Who is in for this very game and has not run out.
    QList<One> of(const Game& here, qint64 now) const;

   private:
    bool m_newer = false;
    QList<One> m_all;
};

// Whether a game that is played is the one somebody was up for: the same pack, or without one the same name, version and loader.
bool sameAsked(const Game& asked, const Game& played);

}  // namespace PortalAccount
