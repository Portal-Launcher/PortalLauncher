// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>

class QTcpServer;
class QTcpSocket;
class QTimer;

namespace Sandbox {
class BoxWay;
}

// The launcher's end of World.java: knows whether a singleplayer world is being played in one running
// game, and can open it for friends. The game connects to a port on 127.0.0.1 and says hello with a token
// made for this start. The token is not on the command line, where any program could read it: it is in a
// file only this user can open, which the game reads once and deletes.
//
// Every question to the game has a deadline, and every way it can end is a signal: nothing waits forever.
class AgentWorld : public QObject {
    Q_OBJECT

   public:
    explicit AgentWorld(QObject* parent = nullptr);
    ~AgentWorld() override;

    // Listens for the game on 127.0.0.1 and writes the key to a new file in keyFolder that only this user can
    // read. False, with what went wrong, when either cannot be done; then nothing is left behind.
    bool listen(const QString& keyFolder, QString* error = nullptr);
    // What the agent is told on the command line: where the key is, not the key.
    QString agentOptions() const { return m_options; }

    // The game is in the sandbox and cannot be reached from here: the port the world opens at is then one of ours that leads to it.
    void setWay(Sandbox::BoxWay* way);
    // What the world's port is called in the game itself.
    quint16 portInGame() const { return m_inside; }

    bool playing() const { return m_playing; }
    // The last world was not left: the game went away with it still open, as it does when it crashes or is stopped.
    bool cut() const { return m_cut; }
    // Whether friends could come into this world at all. The game is asked as soon as a world is entered, and nothing is
    // opened for that. Asking: it did not say yet. An agent that does not know the question leaves it at Yes, and what
    // cannot be told without trying is a Yes as well.
    enum class Can { Asking, Yes, No };
    Can can() const { return m_can; }
    // Why not, in the words of failed(), and "no-way" when this Minecraft has none. Also what an opening found out that
    // holds for the rest of the world.
    QString cannot() const { return m_cannot; }
    // Where the world listens on this PC, 0 while it is not open.
    quint16 port() const { return m_port; }
    // Answers with opened() or failed(): at once when it is open already, "no-answer" when the game says
    // nothing within ten seconds (the opening is then called off), "no-game" when the game goes away first.
    void open();
    // The launcher connects to the world from this port of 127.0.0.1 next. done(true) once the game will let
    // exactly that one connection in; done(false) when it refused, gave no answer within five seconds, or the
    // world is not open. done is called later, never from inside this call, and not once context is gone.
    void allow(quint16 from, QObject* context, std::function<void(bool)> done);
    // Hosting is off: the game closes Portal's listener and everybody who came in through it. closed() when it
    // says it did, failed("not-closed") when it does not say so within five seconds. Nothing when no game is
    // connected or nothing of Portal's is open or opening, as then there is nothing to close.
    void close();

    // How long each answer may take. For the tests.
    static constexpr int openMs = 10000;
    static constexpr int answerMs = 5000;
    static constexpr int canMs = 3000;

   signals:
    // A world was entered or left.
    void playingChanged();
    void canChanged();
    // The world listens at this port, on 127.0.0.1 and nowhere else, behind a door that lets in only what
    // allow() announced: the game looked before it said so.
    void opened(quint16 port);
    void closed();
    // The word the game gave for it, or one from here: "no-game", "bad-port", "no-answer", "not-closed".
    // From the game: "not-local" (it came to listen on the network and was closed again), "exposed" (it could
    // not be closed, and stays open to the network until the world is left), "no-door", "announced",
    // "lan-open", "not-opened", "not-checked", "no-world". The first four of the game's hold for the rest of
    // that world.
    void failed(const QString& reason);

   private:
    struct Allowing {
        QPointer<QObject> context;
        std::function<void(bool)> done;
        QTimer* timer = nullptr;
    };

    void connection();
    bool heard(QTcpSocket* socket, const QString& text);
    void line(const QString& text);
    void left();
    void setCan(Can can, const QString& why = {});
    void allowed(quint16 from, bool yes);
    void refuseAll();
    void removeKey();

    QTcpServer* m_server;
    // the game, once it said hello with the key
    QTcpSocket* m_socket = nullptr;
    // the key was used: it opens the door once, for the game that read it
    bool m_spent = false;
    QString m_token;
    QString m_keyFile;
    QString m_options;
    bool m_playing = false;
    bool m_cut = false;
    quint16 m_port = 0;
    quint16 m_inside = 0;
    QPointer<Sandbox::BoxWay> m_way;
    Can m_can = Can::Asking;
    QString m_cannot;
    QTimer* m_asking;
    QTimer* m_opening;
    QTimer* m_closing;
    QHash<quint16, Allowing> m_allowing;
};
