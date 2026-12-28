// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QString>

#include <optional>

namespace PortalAccount {

// One message between the player and a friend.
struct ChatNote {
    enum class State {
        Sending = 0,    // Portal has not got it yet
        Kept = 1,       // Portal holds it until the friend is back
        Passed = 2,     // it went straight to the friend's launcher, which has not said yet that it has it
        Delivered = 3,  // the friend's launcher has it
        Failed = 4,     // not sent, and not tried again by itself
        Unsure = 5,     // Portal does not hold it any more and nobody said it arrived
    };

    QString peer;
    // What its sender's launcher called it. The same message that comes twice is known by it.
    QString id;
    qint64 at = 0;
    bool mine = false;
    State state = State::Delivered;
    QString text;
    // Portal's proof of who wrote it and when; what is reported needs it.
    QString seal;

    bool operator==(const ChatNote&) const = default;
};

// A conversation, as the list shows it.
struct ChatTalk {
    QString peer;
    QString name;
    // The newest message there is, `last.at` 0 when there is none.
    ChatNote last;
    int unread = 0;
};

// The messages of one account on this PC: a small SQLite file. It is the only place where they are kept, so a message is
// written down before the service hears that it arrived.
//
// Whatever goes wrong with the file, the launcher goes on. A damaged one is moved aside and a new one begun.
class ChatBook {
   public:
    ChatBook() = default;
    ~ChatBook();
    ChatBook(const ChatBook&) = delete;
    ChatBook& operator=(const ChatBook&) = delete;

    // Whether this build can keep messages at all.
    static bool possible();
    bool open(const QString& path);
    void close();
    bool isOpen() const { return !m_connection.isEmpty(); }

    // True when it is new here. One that is there already takes on what is new about it and never steps back: what was
    // delivered stays delivered, and it keeps the time it was first given. One from before the conversation was deleted
    // stays away. `ok` turns false when the drive would not have it.
    bool put(const ChatNote& note, bool* ok = nullptr);
    bool putAll(const QList<ChatNote>& notes, QList<ChatNote>* fresh = nullptr);
    std::optional<ChatNote> find(const QString& peer, const QString& id) const;
    void setState(const QString& peer, const QString& id, ChatNote::State state);
    // Portal has it: its own time and proof from now on.
    // `text` is what it made of the words, which is what the proof is for.
    void sent(const QString& peer, const QString& id, qint64 at, const QString& seal, const QString& text, ChatNote::State state);
    // Nothing of a message that was never sent is left.
    void drop(const QString& peer, const QString& id);

    // The newest first. `before` 0 starts at the newest; what has not been sent yet comes before everything else.
    QList<ChatNote> page(const QString& peer, int most, qint64 before = 0) const;
    // In the order they were said, of everybody, from after `since` on.
    QList<ChatNote> after(qint64 since, int most) const;
    // The time of the `n`th newest message of all, so that a new PC is not handed ten years at once. 0: there are fewer.
    qint64 newestButFor(int n) const;
    // The player's own ones in this state, the oldest first.
    QList<ChatNote> own(ChatNote::State state) const;

    QList<ChatTalk> talks() const;
    int unread(const QString& peer) const;
    qint64 newest(const QString& peer) const;
    qint64 read(const QString& peer) const;
    // True when something counted as new until now.
    bool setRead(const QString& peer, qint64 at);
    QString nameOf(const QString& peer) const;
    void setName(const QString& peer, const QString& name);
    QString draft(const QString& peer) const;
    void setDraft(const QString& peer, const QString& text);

    // The conversation goes from this PC. What was said up to now does not come back with another PC's copy.
    void clear(const QString& peer);
    void clearAll();
    int count() const;

    // Small things about the account's messages: since when some may be missing here, and the like.
    qint64 number(const QString& key) const;
    void setNumber(const QString& key, qint64 value);

   private:
    bool begin(const QString& path);
    bool insert(const ChatNote& note, bool* ok);
    qint64 cleared(const QString& peer) const;

    // The name Qt knows the open file by.
    QString m_connection;
};

}  // namespace PortalAccount
