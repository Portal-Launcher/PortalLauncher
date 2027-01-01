// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <functional>

#include "Account.h"
#include "ChatBook.h"

namespace PortalAccount {

// Messages between friends, as this launcher sends and keeps them. The rules of who says what on the line are chat.ts in
// portal-api; the website's side of it is src/js/_talks.js in portal-web.
//
// They go over the line the launcher holds open anyway. Portal passes a message on and forgets it, so what is on this PC
// is all there is of it (ChatBook):
//
// - What came is written down first and then said to have arrived, several at once. When it could not be written down
//   nothing is said, and the friend's launcher sends it once more.
// - What is sent keeps its id until Portal has answered, through lost connections and restarts, so nothing arrives twice.
//   When the friend's launcher does not say within a minute that it has it, their PC is asleep more likely than not:
//   the message is sent again with Portal's own proof of when it was said, and then Portal keeps it until they are back.
// - Two PCs of one player that are on at the same time tell each other what one of them missed, and a page of the website
//   that the player opened is shown what it asks for, unless they do not want that.
//
// No network and no window in here, so all of it can be walked through in a test.
class Chat : public QObject {
    Q_OBJECT

   public:
    struct Wire {
        // Service::ask, answered later or at once with "offline".
        std::function<void(const QJsonObject& message, const Account::Callback& then)> ask;
        // The time, ms since the epoch.
        std::function<qint64()> now;
    };
    // How it stands with somebody on the list.
    enum class With { Nobody, Yes, Off, Old, Unsure };

    explicit Chat(Wire wire, QObject* parent = nullptr);

    // The messages of another account, or of none (an empty path).
    void open(const QString& path);
    bool isOpen() const { return m_book.isOpen(); }
    const ChatBook& book() const { return m_book; }

    // The line is up, and this is what it said about messages: nothing while they are switched off for everybody.
    void begin(const QJsonObject& chat);
    void lost();
    // One message of the line.
    void heard(const QJsonObject& message);

    // Portal has messages at all. Stays so while the line is away for a moment.
    bool on() const { return m_on; }
    bool up() const { return m_up; }
    // "friends", "nobody" (the player switched them off) or "muted" (Portal's staff did).
    const QString& me() const { return m_me; }
    int keptDays() const { return m_keep; }
    int longest() const { return m_longest; }
    bool quiet(const QString& peer) const { return m_quiet.contains(peer); }
    // New messages of everybody whose messages may make a sound.
    int unread() const;
    // Pages of the website may be shown what is on this PC.
    void setShowsPages(bool on) { m_showsPages = on; }
    // Not to be written about anywhere: people who were blocked.
    void setHidden(const QSet<QString>& peers);
    const QSet<QString>& hidden() const { return m_hidden; }

    // The words as they will be sent. Empty when there is nothing in them anybody could read.
    static QString tidy(const QString& text);
    static int lengthOf(const QString& text);
    static constexpr int kMostLines = 12;

    // Gives back what it is called; empty when it could not be written down.
    QString write(const QString& peer, const QString& text);
    void again(const QString& peer, const QString& id);
    void drop(const QString& peer, const QString& id);
    // Why it was not sent: the service's code, empty when that is not known any more.
    QString why(const QString& id) const { return m_why.value(id); }
    // The player looks at the conversation: nothing in it is new any more.
    void look(const QString& peer);
    void mute(const QString& peer, bool on, const Account::Callback& then = {});
    void clear(const QString& peer);
    void clearAll();
    void setName(const QString& peer, const QString& name) { m_book.setName(peer, name); }
    void setDraft(const QString& peer, const QString& text) { m_book.setDraft(peer, text); }

   signals:
    // Something about one conversation; an empty id: about all of them.
    void changed(const QString& peer);
    // On, off, up, down, who may write.
    void stateChanged();
    // New ones from a friend that nobody has seen anywhere, the oldest first.
    void arrived(const QString& peer, const QList<PortalAccount::ChatNote>& notes);

   private:
    void take(const QJsonArray& waiting, bool more);
    void owe(const QString& peer, const QString& id, bool mine);
    void sayGot();
    void flush();
    void sendNext();
    void checkKept();
    void watch(const QString& id);
    void sendAgain();
    void catchUp();
    void give(const QJsonObject& asked);
    void given(const QJsonObject& answer);
    void say(const QJsonObject& message, const Account::Callback& then = {});
    qint64 now() const { return m_wire.now(); }
    void fail(const ChatNote& note, const QString& code);

    struct Resend {
        ChatNote note;
        // Said already once and passed on: it goes with Portal's proof of when that was.
        bool proven = false;
    };

    Wire m_wire;
    ChatBook m_book;
    bool m_on = false;
    bool m_up = false;
    QString m_me = QStringLiteral("friends");
    int m_keep = 30;
    int m_longest = 500;
    QSet<QString> m_quiet;
    QSet<QString> m_hidden;
    int m_pcs = 0;
    int m_pages = 0;
    bool m_showsPages = true;

    // Each time the line comes up or goes has a number; an answer from an older one is dropped.
    int m_round = 0;
    bool m_sending = false;
    QTimer m_later;
    QHash<QString, int> m_tries;
    QHash<QString, QString> m_why;
    // Passed on and not yet said to have arrived: when to stop waiting for that.
    QHash<QString, qint64> m_watched;
    QTimer m_watch;
    QSet<QString> m_resent;
    // What is still to be said to have arrived, by whom it is from. A second list: the player's own, from the website.
    QHash<QString, QStringList> m_owed;
    QHash<QString, QStringList> m_owedMine;
    QTimer m_got;
    // "Read up to here", for the player's other PCs and pages.
    QHash<QString, qint64> m_seen;
    QTimer m_saySeen;

    QString m_catching;
    int m_asked = 0;
    QTimer m_patience;
};

// What Portal is sent about messages somebody reports: who, why, each message with its proof, and `item`, the newest one the
// other player wrote, which is what the report is about. The website sends the same.
QJsonObject chatReport(const QString& about, const QString& why, const QList<ChatNote>& notes);

}  // namespace PortalAccount
