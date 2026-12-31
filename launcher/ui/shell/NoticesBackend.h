// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

#include "KeptFile.h"
#include "notices/NoticeBook.h"

namespace Portal {

class App;
class DesktopNote;

// The bell: everything that waits for the player, from whichever part of Portal. In QML it is `Notices`.
//
// To announce something from C++:
//
//     Notices::Notice n;
//     n.key = "worldtest." + world;             // what it is about
//     n.stamp = result.id;                      // changes when there is something new to say about it
//     n.act = Notices::Act::See;                // what the player would do: Answer, Fix, Update, See
//     n.weight = Notices::Weight::Now;          // Now interrupts, Soon lights the dot, Quiet only lists it
//     n.title = tr("...");
//     n.button = tr("Show"); n.page = "instance"; n.args = { { "id", id } };
//     Portal::NoticeCentre::tell(n);            // and settle(key) once it is dealt with
//
// From QML the same as a map: Notices.post({ key, stamp, act: "see", weight: "now", title, ... }).
// A source that always knows its whole list hands that over instead, each time it changes, and never settles anything:
// Notices.publish("invites", [ ... ]).
//
// Work that was asked for and takes a while says how it ended through outcome(): a message when it was quick, a notice
// when it was not. Never call App.toast for news. A toast is for the answer to what the player just did.
class NoticeCentre : public QObject {
    Q_OBJECT
    // [{ type: "head" | "row" | "fold", key, title, detail, fresh, ... }]
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    // The part of it that asks something of the player, for Home, the most pressing first: [{ type: "row" | "group", keys, ... }]
    Q_PROPERTY(QVariantList asking READ asking NOTIFY changed)
    // What has not been looked at yet: the dot on the bell.
    Q_PROPERTY(int unseen READ unseen NOTIFY changed)
    // A game runs, so nothing is said.
    Q_PROPERTY(bool holding READ holding NOTIFY holdingChanged)

   public:
    // One for all windows. Made on the window's thread the first time a window asks.
    static NoticeCentre* get();

    // From any thread, also before there is a window.
    static void tell(const Notices::Notice& notice);
    static void settle(const QString& key);
    static void settleAll(const QString& prefix);
    // Work that took less than this had somebody waiting in front of it.
    static constexpr qint64 LONG_WORK_MS = 20 * 1000;
    // Whether that is so for something asked for at `started`, and the window is in front to say it in.
    static bool quick(qint64 started);
    // Something the player asked for at `started` (ms since the epoch) is over. When that was a moment ago they are still
    // there, and it is a message of this `kind`, as for everything quick. Otherwise they have gone on to something else:
    // it is a notice, which finds them on the desktop, after a game or in the bell.
    static void outcome(qint64 started, const QString& kind, const Notices::Notice& notice);
    // An instance that was fetched for the player: "%1 is ready", until it is opened or played.
    static Notices::Notice ready(const QString& instanceId, const QString& name, const QString& picture);

    // A window is there to say things in: what was found out without one is said now.
    void greet();

    QVariantList rows() const { return m_book.rows(m_open); }
    int count() const { return m_book.count(); }
    QVariantList asking() const { return m_book.asking(); }
    int unseen() const { return m_book.unseen(); }
    bool holding() const { return m_book.playing(); }

    Q_INVOKABLE void publish(const QString& source, const QVariantList& all);
    Q_INVOKABLE void post(const QVariantMap& notice) { tell(Notices::Notice::fromMap(notice)); }
    Q_INVOKABLE void done(const QString& key) { settle(key); }
    // The list came up: all of it has been seen.
    Q_INVOKABLE void see();
    // Does what the row's button does.
    Q_INVOKABLE void open(const QString& key);
    // To where it can be looked at. A press beside the button must not be a yes to anything; the button is.
    Q_INVOKABLE void look(const QString& key);
    // Opens or closes a fold in the list.
    Q_INVOKABLE void unfold(const QString& fold);
    Q_INVOKABLE void putAway(const QString& key);
    Q_INVOKABLE void putAwayAll(const QStringList& keys);
    // Everything that is only good to know.
    Q_INVOKABLE void putAwayKnown();
    // The other answer of a row ("Not now"). It can be taken back for as long as the message about it is up.
    Q_INVOKABLE void refuse(const QString& key);
    Q_INVOKABLE void showList() { emit listWanted(); }
    // Scripted runs: { playing } or { away } stands in for the real thing.
    Q_INVOKABLE void lab(const QVariantMap& command);

   signals:
    void changed();
    void holdingChanged();
    // The button of a notice with an `action` was pressed, or its other answer given. Whoever told of it listens for its own.
    void acted(const QString& action, const QString& key);
    // A message about several of them was pressed: the window opens the list.
    void listWanted();

   private:
    explicit NoticeCentre(QObject* parent);

    void apply(const std::function<bool()>& change);
    void touched();
    void speak();
    void hearToasts(App* app);
    void pressed(const QString& toastKey);
    void left(const QString& toastKey);
    void perform(const Notices::Notice& notice);
    void sendRefusal(const QString& key);
    bool inFront() const;
    void show(const Notices::Saying& saying);
    void save();

    Notices::Book m_book;
    KeptFile m_file;
    QStringList m_open;
    QTimer m_speak;
    QTimer m_save;
    QTimer m_end;
    void showHere(const Notices::Saying& saying);

    DesktopNote* m_note = nullptr;
    Notices::Saying m_said;  // on the desktop
    // What a message is up about, here or on the desktop. It goes when the notice does.
    QSet<QString> m_up;
    // Refused, and the message with Undo is still there: the action that goes out when it leaves.
    QHash<QString, QString> m_refused;
    // Said as a message only, by key: what its button does.
    QHash<QString, Notices::Notice> m_short;
    bool m_labAway = false;
};

}  // namespace Portal
