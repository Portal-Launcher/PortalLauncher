// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <memory>

#include "crashfix/Standstill.h"
#include "java/ThreadDump.h"

class BaseInstance;

namespace Portal {

// A game that stands still is not a closed game. While one runs, this reads what the runtime's helper writes about its
// picture. When there was none for a minute in a world, it asks the game what it is doing and says so once, with "Wait"
// and "End it". The notice goes away by itself when the picture comes back. Without the helper nothing is claimed.
class FreezeWatch : public QObject {
    Q_OBJECT

   public:
    static FreezeWatch* get();

    // Its game came up, and is over.
    void watch(BaseInstance* instance);
    void over(const QString& instanceId);

    // What is needed to ask a running game for its threads.
    static ThreadDump::Game gameOf(BaseInstance* instance);

   private:
    struct Game {
        QString id;
        QPointer<BaseInstance> instance;
        // Read on a worker, one read at a time.
        std::shared_ptr<Standstill::Meter> meter;
        qint64 read = 0;
        bool reading = false;
        // Nothing is said before it has stood still for this many seconds: set after "Wait", and for the rest of a time
        // that turned out to be a hidden window.
        int notBefore = 0;
        ThreadDump* dump = nullptr;
        bool asking = false;
        bool said = false;
        int still = 0;
        QStringList threads;
        Standstill::Place place;
    };

    explicit FreezeWatch(QObject* parent);

    void look();
    void heard(const QString& id, qint64 read, int still, bool stuck);
    void ask(Game& game);
    void answered(const QString& id, const QStringList& threads);
    // The game was told to write its threads into its own output.
    void readAnswer(const QString& id);
    void say(Game& game);
    void acted(const QString& action, const QString& key);
    void end(const QString& id);

    QTimer m_timer;
    QHash<QString, Game> m_games;
};

}  // namespace Portal
