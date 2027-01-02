// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QCoreApplication>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QVariantMap>

#include <optional>

// What waits for the player, whoever found it out. Whoever has news says what happened; this decides what comes of it:
// whether it is worth a message now, a dot on the bell or only a line in the list, and that the same is never said twice.
//
// It knows no window, no clock and no files, so all of it can be tested. ui/shell/NoticesBackend gives it those.
namespace Notices {

// What the player would do about it. The bell's list is in this order, and not by which part of Portal it came from.
enum class Act {
    Answer,  // somebody waits for a yes or a no
    Fix,     // something does not work, and there is a way out
    Update,  // something newer is there
    See,     // done, or worth knowing
};

enum class Weight {
    Now,    // worth interrupting for: a person waits, or something was lost or stopped
    Soon,   // the dot on the bell
    Quiet,  // in the list for whoever looks
};

struct Notice {
    // What it is about, the same every time: "updates.<instance id>", "invite.<id>".
    QString key;
    // What makes it news again: a version, a count that matters, a time. The same key with the same stamp is old news.
    QString stamp;
    // The stamp is a number that only counts up. A lower one, once the newest of several is answered, is old news.
    bool counts = false;
    Act act = Act::See;
    Weight weight = Weight::Soon;

    QString title;
    QString detail;
    // One of these: a person (their name, with `image` as their face), a picture, or the name of an icon.
    QString person;
    QString image;
    QString icon;

    // The one button, and where it leads: a page of the window, or `action`, which comes back through Notices::acted(). With
    // another answer beside it the button only does its action, and `page` is where the row itself leads, to look first.
    QString button;
    QString page;
    QVariantMap args;
    QString action;
    // The other answer, where there is one ("Not now"), handled the same way. `otherSaid` is what the player reads after it
    // ("Mia's request is declined"), with an undo, and only then does it go out. Without it the answer goes out at once,
    // for somebody who stands at the door.
    QString other;
    QString otherAction;
    QString otherSaid;

    // Rows with the same `fold` become one once there are more than three: `folded` says how many ("%1 instances have
    // updates"). It opens in place, or leads to `foldedPage`.
    QString fold;
    QString folded;
    QString foldedPage;
    QVariantMap foldedArgs;

    // It has a card or a row of its own elsewhere, so here it only counts, or is only summed up after a game.
    bool ownCard = false;
    bool ownRow = false;
    // Said during a game as well: somebody at the door, or the answer to what the player is on the way to.
    bool evenPlaying = false;
    // "Yes" can be said in the desktop's own message, because nothing in the window has to be read first.
    bool answerable = false;
    // News that is told once: read in the list, it is not there again the next time its source says it.
    bool once = false;
    // Only true for as long as Portal runs (a world that is open right now), so it is not kept for the next start.
    bool passing = false;

    qint64 at = 0;     // when it happened, ms since the epoch; the book fills in when it heard of it
    qint64 until = 0;  // over by itself after this; 0 is never

    QJsonObject toJson() const;
    static Notice fromJson(const QJsonObject& json);
    static Notice fromMap(const QVariantMap& map);
    QVariantMap toMap() const;
    bool operator==(const Notice&) const = default;
};

// What to put in front of the player: one notice, or several in one sentence.
struct Saying {
    QString kind;  // success, info, warning
    QString title;
    QString detail;
    QString button;
    QString key;  // the notice it is about; empty for several, and then the button opens the bell's list
    int count = 1;
    // Answers for the message itself, on desktops that have buttons in theirs.
    QString yes;
    QString no;
};

class Book {
    Q_DECLARE_TR_FUNCTIONS(Notices)

   public:
    // All that `source` has to say right now. What it said before and does not say any more has settled.
    // True when something in the book changed.
    bool publish(const QString& source, const QList<Notice>& all, qint64 now);
    // One thing that happened. It stays, also over a restart, until it is settled, put away or over.
    bool tell(const Notice& notice, qint64 now);
    bool settle(const QString& key);
    // Everything whose key starts with this: an instance that was deleted takes its notices along.
    bool settleAll(const QString& prefix);
    // The player does not want to see this one again, unless there is something new about it.
    bool putAway(const QString& key);
    // Everything that is only good to know.
    bool putAwayKnown();
    // Out of sight while its "Not now" can still be taken back.
    bool hold(const QString& key, bool held);
    // The list was opened.
    bool see();
    // Takes out what is over.
    bool tidy(qint64 now);

    // While a game runs nothing is said.
    void setPlaying(bool playing);
    bool playing() const { return m_playing; }

    // What to say now, and from then on it has been said. While a game runs only what cannot wait for its end. A notice
    // with a card of its own is left to the card when the window is in `front`; behind others nobody saw it.
    std::optional<Saying> say(qint64 now, bool front = true);

    // How many have not been seen yet. The quiet ones do not count.
    int unseen() const;
    // How many rows the list has, before folding, without those that have a row of their own.
    int count() const;
    std::optional<Notice> find(const QString& key) const;
    // The list, in the order it is shown: { type: "head" | "row" | "fold", ... }. `open` names the folds that are open.
    QVariantList rows(const QStringList& open) const;
    // What asks something of the player, for Home, the most pressing first: the sign-in, a crash, a person who waits, a
    // turn that is theirs, what else needs a look, updates, a full disk. Alike ones are one row, { type: "row" | "group",
    // keys, many, names, ... }. What is only good to know is not among them.
    QVariantList asking() const;
    // When the next one is over; 0 for none.
    qint64 nextEnd() const;

    QJsonObject toJson() const;
    // Puts what was kept under what is known already.
    bool fromJson(const QJsonObject& json);

    static QString heading(Act act);

    // Keys with a place of their own on Home.
    static constexpr const char* ACCOUNT = "account";
    static constexpr const char* CRASH = "crash";  // and what follows: which instance, or Portal itself
    static constexpr const char* DISK = "disk";

   private:
    struct Entry {
        Notice notice;
        QString source;  // empty for one that was told
        bool whilePlaying = false;
    };
    // What the player has been through with a key, kept after the notice itself is gone: a friend list that is empty
    // for a moment because the line dropped must not bring everything back as news.
    struct Past {
        QString stamp;
        bool seen = false;
        bool said = false;
        bool away = false;
        qint64 last = 0;
        qint64 since = 0;  // when this stamp was first heard of
    };

    bool put(const Notice& notice, const QString& source, qint64 now);
    bool shown(const Entry& entry) const;
    QList<const Entry*> inOrder() const;
    void forgetOld(qint64 now);

    QMap<QString, Entry> m_entries;
    QHash<QString, Past> m_past;
    QSet<QString> m_held;
    bool m_playing = false;
};

}  // namespace Notices
