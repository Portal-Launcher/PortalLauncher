// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

#include "KeptFile.h"
#include "notices/NoticeBook.h"

namespace Portal {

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
// Never call App.toast for news. A toast is for the answer to what the player just did.
class NoticeCentre : public QObject {
    Q_OBJECT
    // [{ type: "head" | "row" | "fold", key, title, detail, fresh, ... }]
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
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

    // A window is there to say things in: what was found out without one is said now.
    void greet();

    QVariantList rows() const { return m_book.rows(m_open); }
    int count() const { return m_book.count(); }
    int unseen() const { return m_book.unseen(); }
    bool holding() const { return m_book.playing(); }

    Q_INVOKABLE void publish(const QString& source, const QVariantList& all);
    Q_INVOKABLE void post(const QVariantMap& notice) { tell(Notices::Notice::fromMap(notice)); }
    Q_INVOKABLE void done(const QString& key) { settle(key); }
    // The list came up: all of it has been seen.
    Q_INVOKABLE void see();
    // Does what the row's button does.
    Q_INVOKABLE void open(const QString& key);
    // Opens or closes a fold in the list.
    Q_INVOKABLE void unfold(const QString& fold);
    Q_INVOKABLE void putAway(const QString& key);
    // Scripted runs: { playing } or { away } stands in for the real thing.
    Q_INVOKABLE void lab(const QVariantMap& command);

   signals:
    void changed();
    void holdingChanged();
    // The button of a notice with an `action` was pressed. Whoever told of it listens for its own.
    void acted(const QString& action, const QString& key);
    // A message about several of them was pressed: the window opens the list.
    void listWanted();

   private:
    explicit NoticeCentre(QObject* parent);

    void apply(const std::function<bool()>& change);
    void touched();
    void speak();
    void pressed(const QString& toastKey);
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
    bool m_labAway = false;
};

}  // namespace Portal
