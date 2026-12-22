// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>

#include "ServerPingTask.h"

// Asks servers how they are, a few at a time. A question belongs to a row by its id, and a row has one
// open question at most: asking again (its address changed) replaces the one before, whose answer then
// counts for nothing. busy() is whether any question is open and never a separate count, and every
// question ends, because a ping has a time limit.
class ServerPinger : public QObject {
    Q_OBJECT
   public:
    explicit ServerPinger(QObject* parent = nullptr, int limitMs = ServerPingTask::defaultLimitMs) : QObject(parent), m_limitMs(limitMs) {}
    ~ServerPinger() override;

    void setAtOnce(int most) { m_atOnce = qMax(1, most); }

    void ask(const QString& id, const QString& address);
    // The row is gone.
    void forget(const QString& id);
    // Nobody wants any of the answers any more.
    void clear();

    bool busy() const { return !m_open.isEmpty(); }
    bool asking(const QString& id) const { return m_open.contains(id); }

   signals:
    // The task holds what the server said. Only valid during the signal.
    void online(const QString& id, const ServerPingTask* said);
    void unreachable(const QString& id);
    void busyChanged();

   private:
    void drop(const QString& id);
    void startWaiting();
    void tell();

    int m_limitMs;
    int m_atOnce = 8;
    bool m_told = false;
    QHash<QString, shared_qobject_ptr<ServerPingTask>> m_open;
    // Ids of open questions that are not on their way yet, in the order they were asked.
    QList<QString> m_waiting;
};
