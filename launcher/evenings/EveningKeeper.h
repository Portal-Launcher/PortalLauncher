// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QThreadPool>
#include <QTimer>

#include "Evening.h"

class BaseInstance;
class LaunchTask;

// Keeps the record of evenings (Evening.h). One for the launcher, from its start on.
//
// It is not one more clock: when somebody played, and for how long, comes from the one recorder of time played
// (home/HomeRecorder), and where that is off nothing is written here either. This hears the same lines of the game's log
// as the play statistics do and says what was in them once a session is written down. Nothing of it is sent anywhere.
namespace Portal::Evenings {

class EveningKeeper : public QObject {
    Q_OBJECT
   public:
    static EveningKeeper* get();
    void begin();

    const Book& book() const { return m_book; }
    // Every session there is: the play history, and what the lifetime record has from before it. `player`: only what this
    // Minecraft ID played, which leaves out what nobody noted a player for.
    QList<Played> played(const QString& player = {}) const;
    // Who played a session, or nothing.
    QHash<QString, QString> players() const;
    // Sessions nobody noted a player for.
    int unnamed() const;
    // What was played together with everybody there was, or with the one asked for.
    QHash<QString, Together> everybody(const QString& only = {}) const;
    // A meeting record is full: there were at least as many evenings as it holds.
    bool atLeast(const QString& id) const;
    // The logs from before this record are being read.
    bool looking() const { return m_looking; }

    // Where a first was done, when that is known here: the same moment has to be told from elsewhere.
    std::optional<First> firstAt(const QString& player, const QString& what, qint64 at) const;

   signals:
    void changed();
    // Somebody was in the same game, known for certain and not from the helper: a guest, a host, or somebody the game in
    // one's own world let in.
    void met(const QString& id, const QString& name, const QString& instanceId);

   private:
    explicit EveningKeeper(QObject* parent);

    // One game that is up, or was a moment ago.
    struct Live {
        Track track;
        QPointer<LaunchTask> task;
        qint64 since = 0;
        QString player;
    };
    void watchAll();
    void watch(BaseInstance* instance, LaunchTask* task);
    void hear(const QString& instanceId, const QString& line);
    // Who is in the world here, or whose world this PC is in, through Portal.
    void lookAround();
    void takeSessions();
    // Tells which folder each world was, and keeps the record.
    void keep(const QList<Evening>& evenings);
    void lookBackSoon();
    void lookBack();
    void lookAtFirsts();
    void saveSoon();
    void save();
    void hidePrivate();

    QHash<QString, Live> m_live;
    Book m_book;
    bool m_begun = false;
    bool m_looking = false;
    QTimer m_around;
    QTimer m_save;
    QTimer m_back;
    // One reads, the other writes, each one thing at a time and in order.
    QThreadPool m_reader;
    QThreadPool m_writer;
    int m_refused = 0;
};

}  // namespace Portal::Evenings
