// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonArray>
#include <QList>
#include <QMutex>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <functional>
#include <memory>

class QTcpServer;
class QTcpSocket;

namespace rtc {
class DataChannel;
class PeerConnection;
}  // namespace rtc

namespace PortalAccount {

class VoiceWay;

// A server that helps two launchers find each other (STUN), or carries their traffic when nothing
// else works (TURN).
struct MeetingPoint {
    QString host;
    quint16 port = 0;
    bool relay = false;
    QString username;
    QString credential;

    bool operator==(const MeetingPoint& other) const = default;
};
// The `iceServers` of the service's answer. Kinds the connection library cannot use are left out.
QList<MeetingPoint> readMeetingPoints(const QJsonArray& servers);

// Whether the first bytes of a connection are a game logging in under one Minecraft name. The world
// then checks with Mojang that whoever it is owns that name, so nobody else gets in on a friend's way.
//
// More: not enough bytes to tell yet. Yes: a login under this name. Look: a look at the server list, which shows the
// world's name and nothing more; whoever does that is not in the world. No: anybody else, and anything that is not
// Minecraft. An empty name is nobody: always No.
enum class LoginCheck { More, Yes, Look, No };
LoginCheck loginNamed(const QByteArray& first, const QString& name);

// The addresses a PC can be reached at, as notes for the other launcher. The service closes the whole
// line for a message that is too long, so many addresses travel as several notes.
QStringList candidateNotes(const QJsonArray& candidates);

// How the line between the two PCs runs, and how it is doing.
struct Line {
    enum class Way { Unknown, SameNetwork, Direct, Relayed };
    Way way = Way::Unknown;
    // There and back, in milliseconds. -1 until it was measured.
    int delay = -1;
    // It takes far longer than it did at its best on this very line: something is filling it up.
    bool busy = false;
    // Nothing comes through at the moment. It may come back; the link ends by itself when it does not.
    bool quiet = false;

    bool operator==(const Line& other) const = default;
};
// What a new measurement makes of it. `best` is the shortest delay this line has had, `slow` how many measurements in
// a row were far above it. Small changes are left out, so a number on the screen does not flicker.
Line measured(Line line, int delay, int& best, int& slow);

// Why two PCs did not find each other, as far as one of them can tell.
enum class Stuck {
    No,
    Silent,         // the other launcher never answered
    OwnNetwork,     // this PC never got an answer from outside: its network or firewall blocks such lines
    TheirNetwork,   // the same on the other side
    BothWays,       // both can be seen from outside and still cannot meet: at least one router is too strict
};
Stuck whyStuck(bool heard, bool ownOutside, bool theirOutside);
// In words, with what helps. For the friend who wanted in.
QString stuckWords(Stuck why, const QString& host);

#ifdef PORTAL_PEER_LINK
// One connection of the game, carried between a socket on this PC and the other launcher. Lives on
// the link's thread; the library's own threads only ever add to the inbox.
class Pipe : public QObject {
    Q_OBJECT

   public:
    Pipe(std::shared_ptr<rtc::DataChannel> channel, QObject* parent);
    ~Pipe() override;

    // Host: nothing of this connection reaches the world until it logs in under this name.
    void guard(const QString& name);
    // False while a guarded connection has not shown who it is.
    bool mayPass() const { return !m_guarded; }
    // It showed that it is their game coming in; false for a look at the server list.
    bool isLogin() const { return m_login; }
    // Takes over a socket that is connected, still connecting, or bound and waiting to connect.
    void attach(QTcpSocket* socket);
    bool attached() const { return m_socket != nullptr; }
    // The bound socket connects to the world at this port on 127.0.0.1.
    void connectTo(quint16 port);
    void close();

   signals:
    void finished();
    // Guarded: it is who was let in, the world can be connected now.
    void passed();
    // Guarded: it was somebody else, and is over.
    void refused();

   private:
    void toFriend();
    void toGame();
    bool check();
    void finish();

    std::shared_ptr<rtc::DataChannel> m_channel;
    QTcpSocket* m_socket = nullptr;
    bool m_gameDone = false;
    bool m_finished = false;
    bool m_guarded = false;
    bool m_login = false;
    QString m_name;
    QByteArray m_chunk;  // what was just read from the game, used again for every read

    QMutex m_lock;
    QByteArray m_inbox;          // guarded by m_lock
    bool m_posted = false;       // guarded by m_lock
    bool m_friendDone = false;   // guarded by m_lock
    bool m_flooded = false;      // guarded by m_lock
};
#else
class Pipe;
#endif

// The encrypted connection between the launcher a world is on and the launcher of a friend who was
// let in. It goes straight from one PC to the other; Portal's service only passes the notes back
// and forth that the two need to find each other (say / hear).
//
// On the friend's side it opens a port on 127.0.0.1 that the game connects to as if it were a server.
// On the host's side each of those connections goes to the world's port, also on 127.0.0.1. The other
// side cannot name an address or a port: it reaches that one world or nothing. And it reaches it only
// with a game that logs in as the friend who was let in (admit), because the port on the friend's PC
// is open to anything that runs there.
//
// The world on the host's PC lets in only a connection it was told of beforehand, by the port on this PC
// it comes from. So each connection to the world is bound first, the link asks for the door to open for
// that port (wantsDoor), and connects once it has (doorOpen). doorShut, or no answer within ten seconds,
// ends that connection.
//
// Make it with make(), which puts it on a thread of its own. Call it only through the slots below,
// queued, and destroy it with deleteLater().
class PeerLink : public QObject {
    Q_OBJECT

   public:
    enum class Side { Host, Friend };
    static PeerLink* make(Side side, const QList<MeetingPoint>& points);
    // False in a build without the connection library.
    static bool supported();
    static constexpr qsizetype kLongestWord = 64 * 1024;
    static constexpr int kMostWords = 64;
    // The program is ending: every link there still is hangs up and is destroyed on the links' thread,
    // and then that thread stops. Waits for it. A link made after this does nothing.
    static void endAll();
    // For other connections that use the same library: `stop` runs when the links end, before the library does.
    static void beforeEnd(std::function<void()> stop);
    ~PeerLink() override;

   public slots:
    // Host: only a game that logs in under this Minecraft name gets to the world. Before start().
    void admit(const QString& minecraftName);
    // Friend: the port the game knows from the last time in this world, taken again when it is free. Before start().
    void prefer(quint16 port);
    void start();
    // A note from the other launcher.
    void hear(const QString& note);
    // Host: where the world listens now. Connections that came early were waiting for it.
    void worldAt(quint16 port);
    // Host: the world will let in the connection from this port, or will not.
    void doorOpen(quint16 from);
    void doorShut(quint16 from);
    // A few words to the other launcher itself, beside the game: what the world runs, how far a download is.
    // Nothing before the link is up.
    void tell(const QList<QByteArray>& words);
    // Host: the ports a voice chat mod in the game listens at, as they are now. The friend's launcher is told, and what
    // their game says to those ports is carried beside the game, once that game is in the world and not before.
    void voiceAt(const QList<quint16>& ports);
    void hangUp();

   signals:
    // A note for the other launcher.
    void say(const QString& note);
    void connected();
    // How the line is doing: once when it is up, and whenever that changes.
    void lineIs(const PortalAccount::Line& line);
    // Just before ended("unreachable"): what stood in the way.
    void stuck(PortalAccount::Stuck why);
    // Friend: the game can connect to 127.0.0.1 at this port.
    void ready(quint16 port);
    // How many connections of the game go through right now.
    void carrying(int connections);
    // Host: a connection that did not log in as the admitted friend was closed. Once for a link.
    void turnedAway();
    // Host: a connection to the world will come from this port of 127.0.0.1. Answer with doorOpen or doorShut.
    // `login`: it is the friend's game coming in, and not only a look at the server list.
    void wantsDoor(quint16 from, bool login);
    // What the other launcher said, as it came. Written on somebody else's PC: whoever listens reads it as that.
    // Never longer than kLongestWord, and never more of them than kMostWords in the life of a link: past either
    // the link ends.
    void told(const QByteArray& words);
    // It is over, for good. `reason` is empty for an ordinary end; else "unreachable" or "lost".
    void ended(const QString& reason);

   private:
    PeerLink(Side side, const QList<MeetingPoint>& points);
    void flushNotes();
    void opened(const std::shared_ptr<rtc::DataChannel>& channel);
    void listen(const std::shared_ptr<rtc::DataChannel>& channel);
    void addPipe(Pipe* pipe);
    void connectToWorld(Pipe* pipe);
    void up();
    void end(const QString& reason);
    void measure();
    void carryVoice(const std::shared_ptr<rtc::DataChannel>& channel);
    void voiceCame();
    void friendVoice(const QList<quint16>& ports);
    bool friendIsIn() const;
    void setLine(const Line& line);

    Side m_side;
    QList<MeetingPoint> m_points;
    std::shared_ptr<rtc::PeerConnection> m_peer;
    std::shared_ptr<rtc::DataChannel> m_control;
    QTcpServer* m_door = nullptr;
    quint16 m_preferred = 0;
    QList<Pipe*> m_pipes;
    // Host: connections bound and waiting for the world's door, by the port they will come from
    QHash<quint16, Pipe*> m_knocking;
    quint16 m_world = 0;
    QString m_admitted;
    QJsonArray m_candidates;
    QTimer m_noteTimer;
    QTimer m_patience;
    bool m_up = false;
    bool m_ended = false;
    bool m_turnedAway = false;
    int m_said = 0;
    // How it is doing. Measured from what the line carries anyway; nothing is sent for it.
    QTimer m_measure;
    Line m_line;
    int m_best = -1;
    int m_slow = 0;
    // Finding each other: whether the other launcher answered, and which of the two was seen from outside.
    bool m_heard = false;
    bool m_ownOutside = false;
    bool m_theirOutside = false;
    // Where the library's own thread leaves what the other launcher says. It outlives the link, which a channel
    // that was never taken up can too.
    struct Ear;
    std::shared_ptr<Ear> m_ear;
    // Voice chat, beside the game.
    std::shared_ptr<rtc::DataChannel> m_voice;
    VoiceWay* m_voiceWay = nullptr;
    QList<quint16> m_voicePorts;
    int m_voiceTold = 0;
};

}  // namespace PortalAccount
