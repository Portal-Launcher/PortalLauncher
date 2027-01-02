// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>

class QNetworkReply;

namespace Net {

// What is known about the internet from what the system says and from what became of the launcher's own
// requests. Neither alone will do: the system can say "connected" behind a dead line, or nothing at all.
struct LineSense {
    enum class System { Unknown, Unplugged, Local, Online };
    System system = System::Unknown;
    // The servers that could not be reached since one last answered. One of them down is that server's trouble.
    QSet<QString> missed;
    // Several servers, Microsoft's among them, were asked for a hello, and not one said a word. Without that, missed ones
    // may be what a school or a filter keeps out, and the game can still be signed in to.
    bool deaf = false;
    // The system sees a page somebody has to sign in on first, as hotels and trains have it.
    bool signInPage = false;

    bool unplugged() const { return system == System::Unplugged; }
    bool nothingAnswers() const { return deaf && missed.size() >= 2; }
    bool offline() const { return unplugged() || (system != System::Online && nothingAnswers()); }
    // The system sees a network, and yet nothing gets through.
    bool troubled() const { return !offline() && (nothingAnswers() || signInPage); }
    // Whatever the reason: asking a server now only costs time.
    bool silent() const { return offline() || troubled(); }
};

// The one place that knows whether there is an internet connection. It listens to the launcher's own requests, and
// asks for itself only when one of them got no answer: three of the servers they go to anyway, for nothing but a hello.
class Online : public QObject {
    Q_OBJECT

   public:
    static Online* get();
    // No network at all, by the system's word: asking a server anything is pointless.
    static bool unplugged();
    // Nothing gets through, whatever the system says. What is on the disk will do, and is there at once.
    static bool silent();
    // How long a server has to say hello.
    static constexpr int HELLO_MS = 5000;
    // A server did not answer, and whether that is the line is being found out.
    bool doubtful() const { return m_asking > 0 && !m_sense.silent(); }

    bool offline() const { return m_offline; }
    bool troubled() const { return m_troubled; }
    bool signInPage() const { return m_sense.signInPage; }
    const LineSense& sense() const { return m_sense; }

    // Somebody has waited for an answer longer than usual, or wants to try again: finds out within a few seconds, and
    // says so with asked().
    void wonder();
    // Nothing got through the last time, and that was a while ago: worth a question before anything is done without it.
    bool worthAsking() const;
    // This server stayed silent until the request was given up. The network's own word for that is the same as for a
    // request stopped on purpose, so whoever set the time limit says it.
    void silence(const QString& host);
    // The system is asked now instead of a moment after the start: for a game started from a shortcut, which has to know.
    void listen();
    // Scripted runs: as if the cable was out.
    void pretend(bool unplugged);

   signals:
    void changed();
    // There is a connection again after there was none.
    void cameBack();
    // The servers were asked for a hello, and it is known how that went.
    void asked();

   private:
    explicit Online(QObject* parent);
    void answered(QNetworkReply* reply);
    void weigh();
    void ask(bool waitedFor = false);
    void askedAll();
    void askLater();

    LineSense m_sense;
    bool m_offline = false;
    bool m_troubled = false;
    bool m_pretend = false;
    bool m_listening = false;
    // Hellos on their way, and when the next ones go out while nothing answers.
    int m_asking = 0;
    bool m_heard = false;
    int m_round = 0;
    QTimer m_again;
    QElapsedTimer m_asked;
};

}  // namespace Net
