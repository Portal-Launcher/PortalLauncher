// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QElapsedTimer>
#include <QJsonArray>
#include <QObject>
#include <QString>
#include <QTimer>

#include <memory>

#include "PeerLink.h"
#include "worldkeep/KeepTalk.h"

namespace PortalAccount {

// The connection a save of a shared world travels on, straight from one PC to the other and encrypted. It has nothing
// to do with a game: no port is opened on either PC, and nothing but the talk (KeepTalk) goes through it. There is no
// relay for it. Portal's service passes the notes the two need to find each other (say / hear).
//
// It lives on a thread of its own, where reading and writing the drive holds up nobody, least of all a game that is
// played through a PeerLink at the same time. Call it only through the slots, queued, and destroy it with deleteLater().
class KeepLink : public QObject {
    Q_OBJECT

   public:
    // The one who wants the save calls.
    enum class Side { Caller, Called };
    static KeepLink* make(Side side, const QList<MeetingPoint>& points, std::unique_ptr<WorldKeep::KeepTalk> talk);
    ~KeepLink() override;

    // Only once it has ended, or on its own thread.
    WorldKeep::KeepTalk* talk() const { return m_talk.get(); }

   public slots:
    void start();
    void hear(const QString& note);
    // Bytes a second this side sends or asks for, 0 for as fast as it goes. For while somebody plays.
    void setPace(qint64 bytes);
    void hangUp();

   signals:
    // A note for the other launcher.
    void say(const QString& note);
    void connected();
    void moved(qint64 done, qint64 total);
    // It is over, for good. Empty when the talk came to its end, whatever that was; else "unreachable", "lost", or
    // "nonsense" when the other side is no launcher. What has arrived stays.
    void ended(const QString& reason);

   private:
    KeepLink(Side side, const QList<MeetingPoint>& points, std::unique_ptr<WorldKeep::KeepTalk> talk);
    void end(const QString& reason);

    Side m_side;
    QList<MeetingPoint> m_points;
    std::unique_ptr<WorldKeep::KeepTalk> m_talk;
    bool m_ended = false;

#ifdef PORTAL_PEER_LINK
    void take(const std::shared_ptr<rtc::DataChannel>& channel);
    void up();
    void flushNotes();
    void read();
    void pump();
    void tellMoved(bool now);

    // Where the library's threads leave what comes in. It outlives the link.
    struct Ear;
    std::shared_ptr<Ear> m_ear;
    std::shared_ptr<rtc::PeerConnection> m_peer;
    std::shared_ptr<rtc::DataChannel> m_channel;
    QJsonArray m_candidates;
    QTimer m_noteTimer;
    QTimer m_patience;  // until it is up, then for as long as nothing moves
    QTimer m_again;     // the pace allows more then
    bool m_up = false;
    qint64 m_pace = 0;
    QElapsedTimer m_since;
    // What may go through now, with m_pace. Below zero after a large step.
    double m_allowed = 0;
    qint64 m_doneBefore = 0;
    QElapsedTimer m_told;
#endif
};

}  // namespace PortalAccount
