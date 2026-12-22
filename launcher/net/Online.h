// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QSet>
#include <QString>

class QNetworkReply;

namespace Net {

// What is known about the internet from what the system says and from what became of the launcher's own
// requests. Neither alone will do: the system can say "connected" behind a dead line, or nothing at all.
struct LineSense {
    enum class System { Unknown, Unplugged, Local, Online };
    System system = System::Unknown;
    // The servers that could not be reached since one last answered. One of them down is that server's trouble.
    QSet<QString> missed;

    bool unplugged() const { return system == System::Unplugged; }
    bool nothingAnswers() const { return missed.size() >= 2; }
    bool offline() const { return unplugged() || (system != System::Online && nothingAnswers()); }
    // The system sees a network, and yet nothing gets through.
    bool troubled() const { return !offline() && nothingAnswers(); }
};

// The one place that knows whether there is an internet connection. It asks nobody anything itself.
class Online : public QObject {
    Q_OBJECT

   public:
    static Online* get();
    // No network at all, by the system's word: asking a server anything is pointless.
    static bool unplugged();

    bool offline() const { return m_offline; }
    bool troubled() const { return m_troubled; }
    const LineSense& sense() const { return m_sense; }

   signals:
    void changed();
    // There is a connection again after there was none.
    void cameBack();

   private:
    explicit Online(QObject* parent);
    void listenToSystem();
    void answered(QNetworkReply* reply);
    void weigh();

    LineSense m_sense;
    bool m_offline = false;
    bool m_troubled = false;
};

}  // namespace Net
