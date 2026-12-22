#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <tasks/Task.h>

class ServerPingTask : public Task {
    Q_OBJECT
   public:
    // A server that takes the connection and then says nothing would otherwise be waited for without end.
    static constexpr int defaultLimitMs = 10'000;

    explicit ServerPingTask(QString domain, int port, int limitMs = defaultLimitMs)
        : Task(), m_domain(domain), m_port(port), m_limitMs(limitMs)
    {
        setAbortable(true);
    }
    ~ServerPingTask() override = default;
    bool abort() override;

    int m_outputOnlinePlayers = -1;
    int m_outputMaxPlayers = -1;
    int m_outputLatencyMs = -1;
    QString m_outputVersion;
    QString m_outputMotd;
    // Some of the players, as the server names them. A server may leave this out, or put lines of text there.
    QStringList m_outputSample;

    // The players' names out of a status answer: only what can be a name, each once, a dozen at most.
    static QStringList sampleOf(const QJsonObject& status);

   private:
    QString m_domain;
    int m_port;
    int m_limitMs;
    QElapsedTimer m_pingTimer;
    // The lookup, the connection and the time limit hang from this. It goes when the task ends, whichever way.
    QObject* m_work = nullptr;

    void endWork();

   protected:
    virtual void executeTask() override;
};
