// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QHash>
#include <QList>
#include <QQueue>
#include <QSet>
#include <QString>

#include <memory>
#include <optional>

#include "WorldSave.h"

// What two launchers say to each other when a save goes from one PC to the other. One asks (KeepTaker), one gives
// (KeepGiver). No network in here: a message goes in with hear(), the next one to send comes out of next().
//
// The taker names the save by its mark, gets the list, and then asks for the pieces it doesn't have, a few at a time.
// Every piece is checked against the list and the list against the mark, which came from the service. So it doesn't
// matter who the other side is: what arrives is that save or nothing. What has arrived stays, so a transfer that broke
// off goes on where it stopped, with the same friend or with another one.
//
// Neither side trusts the other. Anything a launcher would not say ends the talk.
namespace WorldKeep {

// No message is longer. Well under what the connection library takes at once.
inline constexpr qsizetype kLongestMessage = 60 * 1024;

class KeepTalk {
   public:
    virtual ~KeepTalk() = default;
    // One message from the other side. False: no launcher says this, end the link.
    virtual bool hear(QByteArrayView message) = 0;
    // The next message for the other side, empty when there is nothing to say now.
    virtual QByteArray next() = 0;
    // There is nothing left to say or to hear.
    virtual bool over() const = 0;
    // Somebody plays on this PC: keep the line free for the game.
    virtual void gently(bool /*on*/) {}
    virtual qint64 done() const = 0;
    virtual qint64 total() const = 0;
};

// Hands out one of the saves of a world, to somebody the service says may have it.
class KeepGiver : public KeepTalk {
   public:
    // `key` opens what lies elsewhere of this world (Vault.h). It goes only to whoever asks for it here, who is somebody
    // the service and this launcher both say may carry the world on. Empty when there is none.
    explicit KeepGiver(QList<Kept> saves, QByteArray key = {});
    bool hear(QByteArrayView message) override;
    QByteArray next() override;
    bool over() const override { return m_over; }
    // How much of what the other side doesn't have yet went out.
    qint64 done() const override { return m_sent; }
    qint64 total() const override { return m_wanted; }

   private:
    QList<Kept> m_saves;
    std::optional<Kept> m_giving;
    std::unique_ptr<PieceSource> m_pieces;
    QByteArray m_list;
    qsizetype m_listAt = -1;  // -1: not asked for
    QByteArray m_key;
    bool m_keyAsked = false;
    bool m_keyDue = false;
    QQueue<QByteArray> m_asked;
    // What is on its way out, in parts.
    QByteArray m_hash;
    QByteArray m_piece;
    qsizetype m_pieceAt = 0;
    qint64 m_sent = 0;
    qint64 m_wanted = 0;
    qint64 m_most = 0;
    bool m_refuse = false;
    bool m_stopped = false;  // it was told there is nothing to have; the other side ends it
    bool m_over = false;
};

// Gets one save.
class KeepTaker : public KeepTalk {
   public:
    struct Ask {
        QString world;
        int number = 0;
        QByteArray mark;
        // The saves of this world that are here, so what is in them already doesn't travel.
        QList<Kept> have;
        // Where pieces wait until all are there.
        QString incoming;
        // Where the save will be put together; there has to be room for it.
        QString saves;
        // The fingerprint of the world's key, when that isn't here yet.
        QByteArray print;
        // The save is here already, and only the key is missing.
        bool keyOnly = false;
        // For tests. How much room there is, asked of the drive when unset.
        std::optional<qint64> room;
    };
    enum class State {
        Asking,  // for the list
        Taking,
        Whole,   // every piece is here
        NotThere,  // the other side doesn't have it any more
        NoRoom,
        NotKept,  // the drive didn't take a piece
    };

    explicit KeepTaker(Ask ask);
    bool hear(QByteArrayView message) override;
    QByteArray next() override;
    bool over() const override { return m_state != State::Asking && m_state != State::Taking && m_saidSo; }
    qint64 done() const override { return m_done; }
    qint64 total() const override { return m_total; }
    State state() const { return m_state; }
    // The list as it came, for putTogether().
    const QByteArray& list() const { return m_list; }
    // The world's key, when it was asked for and the other side had it.
    const QByteArray& key() const { return m_key; }
    bool keyOnly() const { return m_ask.keyOnly; }
    // How much room is missing, with NoRoom.
    qint64 roomMissing() const { return m_roomMissing; }
    void gently(bool on) override { m_atOnce = on ? 4 : 24; }

   private:
    bool gotList();

    Ask m_ask;
    State m_state = State::Asking;
    bool m_asked = false;
    bool m_keyAsked = false;
    bool m_keyWaits = false;
    QByteArray m_key;
    bool m_saidTotal = false;
    bool m_saidSo = false;
    QByteArray m_list;
    qsizetype m_listSize = -1;
    QHash<QByteArray, qint64> m_sizes;
    QQueue<QByteArray> m_missing;
    QSet<QByteArray> m_waiting;
    QByteArray m_hash;
    QByteArray m_piece;
    int m_atOnce = 24;
    qint64 m_done = 0;
    qint64 m_total = 0;
    qint64 m_roomMissing = 0;
};

// How much room is missing on the drive to fetch these pieces and put the save together, 0 when it fits.
qint64 roomMissing(const SaveList& list, const QList<Kept>& have, const QList<QByteArray>& missing, const QString& incoming, std::optional<qint64> room = {});

}  // namespace WorldKeep
