// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>

class LogModel;

namespace Portal {

// Tells the speed limit what is being played: nothing, something that does not need the line, or a game with others.
// Looks every few seconds while an instance runs, and not at all otherwise.
class GameWay : public QObject {
    Q_OBJECT

   public:
    // From the first window on, for as long as Portal runs.
    static void start();

   private:
    struct Game {
        QPointer<LogModel> log;
        // Whether what it said last was a server.
        bool online = false;
    };

    explicit GameWay(QObject* parent);
    void look();
    void listen(Game& game, LogModel* log);

    QTimer m_looks;
    QHash<QString, Game> m_games;
};

}  // namespace Portal
