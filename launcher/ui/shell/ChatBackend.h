// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QRect>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include "portalaccount/ChatBook.h"
#include "ui/shell/ChatLines.h"

namespace PortalAccount {
class Chat;
}

namespace Portal {

class Window;

// Messages between friends, in QML as `Chat`. What they are and how they travel is PortalAccount::Chat; here is what is
// shown of them, the window they are in (chat/ChatWindow.qml), and what the bell says about new ones.
//
// The website says the same things in the same words: src/js/_account-chat.js in portal-web.
class ChatBackend : public QObject {
    Q_OBJECT
    // Portal has messages: without that nothing of them is shown anywhere.
    Q_PROPERTY(bool on READ on NOTIFY stateChanged)
    // The line is up, so what is written goes out now.
    Q_PROPERTY(bool up READ up NOTIFY stateChanged)
    // "friends", "nobody" (switched off by the player) or "muted" (by Portal's staff).
    Q_PROPERTY(QString me READ me NOTIFY stateChanged)
    Q_PROPERTY(int longest READ longest NOTIFY stateChanged)
    Q_PROPERTY(int keptDays READ keptDays NOTIFY stateChanged)
    Q_PROPERTY(int unread READ unread NOTIFY changed)
    // Read it before standing(), quiet() and talk(): what those say may be new each time this is.
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    // The newest first: [{ id, name, words, mine, state, at, when, unread, quiet, friend, draft }]
    Q_PROPERTY(QVariantList talks READ talks NOTIFY changed)
    // Whether anything was ever said on this PC.
    Q_PROPERTY(int kept READ kept NOTIFY changed)

    // Their window is open, and whose conversation it shows; empty for none.
    Q_PROPERTY(bool shown READ shown NOTIFY shownChanged)
    Q_PROPERTY(QString peer READ peer NOTIFY peerChanged)
    Q_PROPERTY(QString peerName READ peerName NOTIFY changed)
    Q_PROPERTY(QObject* lines READ lines CONSTANT)
    // There is more of it, further back.
    Q_PROPERTY(bool more READ more NOTIFY changed)

    // The player's own account page on the website may show what is kept here. For this PC.
    Q_PROPERTY(bool showsPages READ showsPages WRITE setShowsPages NOTIFY showsPagesChanged)

   public:
    static ChatBackend* of(Window* window);

    bool on() const;
    bool up() const;
    QString me() const;
    int longest() const;
    int keptDays() const;
    int unread() const { return m_unread; }
    int revision() const { return m_revision; }
    QVariantList talks() const { return m_talks; }
    int kept() const { return static_cast<int>(m_talks.size()); }
    bool shown() const { return m_shown; }
    QString peer() const { return m_peer; }
    QString peerName() const;
    QObject* lines() { return &m_lines; }
    bool more() const { return m_more; }
    bool showsPages() const;
    void setShowsPages(bool on);

    // Whether somebody can be written to: "yes", or why not: "off", "old", "unsure", "stranger". Empty while there are no messages.
    Q_INVOKABLE QString standing(const QString& id) const;
    // The sentence for that. Empty for "yes".
    Q_INVOKABLE QString standingWords(const QString& id) const;
    Q_INVOKABLE bool quiet(const QString& id) const;
    // How many new ones from one friend, quiet or not.
    Q_INVOKABLE int unreadFrom(const QString& id) const;

    // The window for them, made the first time it is needed. It has its own place on the taskbar and stays where it is
    // when the launcher is minimized.
    Q_INVOKABLE void adopt(QQuickWindow* window);
    QQuickWindow* window() const { return m_out; }
    // The launcher comes to the front: what was asked for in a conversation goes on there.
    Q_INVOKABLE void toLauncher();
    // Something about messages, said in their window while that is open and in the launcher otherwise.
    Q_INVOKABLE void say(const QString& kind, const QString& title, const QString& detail = {});

    // Brings the window up: with a conversation, or with the one that was open last.
    Q_INVOKABLE void open(const QString& id = {});
    // Shows a conversation in it, or none. Nothing is brought to the front.
    Q_INVOKABLE void show(const QString& id);
    Q_INVOKABLE void close();
    Q_INVOKABLE void toggle();
    // Somebody is really looking at the conversation: the window is in front and the newest message on the screen.
    Q_INVOKABLE void look();
    Q_INVOKABLE void older();

    // False when it could not be kept, so the words have to stay in the field.
    Q_INVOKABLE bool send(const QString& text);
    Q_INVOKABLE void again(const QString& messageId);
    Q_INVOKABLE void drop(const QString& messageId);
    Q_INVOKABLE QString draft() const;
    Q_INVOKABLE void setDraft(const QString& text);
    // As people count characters.
    Q_INVOKABLE int lengthOf(const QString& text) const;
    Q_INVOKABLE int linesOf(const QString& text) const;
    // It looks like a sign-in, a key or a password for something.
    Q_INVOKABLE bool looksSecret(const QString& text) const;

    // The words as a piece of rich text, with what looks like an address in `color`. Nothing else in them means anything.
    Q_INVOKABLE QString rich(const QString& words, const QString& color) const;
    // { host, address, own }: `own` leads to something of Portal's, and followed() takes it there.
    Q_INVOKABLE QVariantMap linkAt(const QString& address) const;
    // Opens an address: an invite or a page of Portal's in Portal, anything else in the browser.
    Q_INVOKABLE void follow(const QString& address);
    Q_INVOKABLE void copy(const QString& text) const;

    Q_INVOKABLE void mute(const QString& id, bool quiet);
    // Goes from this PC. The friend keeps what they have.
    Q_INVOKABLE void clear(const QString& id);
    Q_INVOKABLE void clearAll();
    Q_INVOKABLE void setMe(bool friends);
    // Their messages of the open conversation that Portal can prove they wrote, the newest first: [{ id, words, clock, mine }]
    Q_INVOKABLE QVariantList reportable() const;
    Q_INVOKABLE void report(const QString& id, const QStringList& messages, const QString& why);

    // Scripted runs only: { on, talks: [{ id, name, messages: [{ mine, words, ago, state }] }], open, close, ... }.
    Q_INVOKABLE void lab(const QVariantMap& command);

   signals:
    void stateChanged();
    void changed();
    void shownChanged();
    // The messages were asked for and have no window of the new interface: the classic one shows its own.
    void wanted();
    void peerChanged();
    void showsPagesChanged();
    // What became of report(): `why` says what went wrong, for the dialog that is still open with what was picked.
    void reportAnswered(bool sent, const QString& why);
    void said(const QString& kind, const QString& title, const QString& detail);
    // The words came in while the conversation was on the screen: read out for whoever cannot see it.
    void spoken(const QString& name, const QString& words);

   private:
    explicit ChatBackend(Window* window);

    void moved(const QString& peer);
    void rebuild();
    void readLines();
    void tellBell();
    void setPeer(const QString& id);
    void place();
    void keepPlace();
    void front();
    QString nameOf(const QString& id) const;
    QString whyWords(const QString& code, const QString& name) const;
    static QString whenWords(qint64 at);

    Window* m_window;
    QPointer<QQuickWindow> m_out;
    // The window's shape while it is neither maximized nor minimized.
    QRect m_shape;
    QTimer m_still;
    ChatLines m_lines;
    QTimer m_soon;
    QVariantList m_talks;
    int m_unread = 0;
    int m_revision = 0;
    bool m_shown = false;
    QString m_peer;
    int m_pages = 1;
    bool m_more = false;
    // Up to where the open conversation had been read when it was opened.
    qint64 m_readTo = 0;
    // What the bell was last told of each friend: the message, and when it came.
    struct Told {
        QString id;
        qint64 at = 0;
    };
    QHash<QString, Told> m_told;
};

}  // namespace Portal
