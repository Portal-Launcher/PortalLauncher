// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QTimer>

#include <functional>

namespace PortalAccount {

class Account;
struct Reply;

// Something kept with the account as named fields, each with the time it was last changed.
// Field by field is what lets two PCs change different things and both keep theirs.
struct Kept {
    QJsonObject values;
    QJsonObject at;  // field → milliseconds since 1970 of its last change; 0 for "as it was found"
    // When the account emptied it, ms since 1970; 0 for never. It stays in the document, so that every PC hears of it.
    double cleared = 0;

    static Kept read(const QJsonObject& body);
    QJsonObject json() const;
    bool operator==(const Kept&) const = default;
};

struct Merged {
    Kept result;
    // The fields whose value here has to change to what the account has.
    QStringList takeHere;
    // Something here is newer than, or missing from, what the account has.
    bool sendThere = false;
};

// The later change of each field wins. At the same time the account's value stays: it is the
// one every other PC already has. `join`: for a document whose fields only grow, where both states are true: then a field
// that differs becomes what the two say together, whichever is later.
using KeepBoth = std::function<QJsonValue(const QJsonValue& here, const QJsonValue& there)>;
Merged mergeKept(const Kept& here, const Kept& there, const KeepBoth& join = {});

// Notes in `here` what is different in `now`, at `time`. A field seen for the first time counts as
// "as it was found" (0), so the account's value wins over it: a fresh PC, or a build that keeps a
// field the last one did not, must not undo what was chosen elsewhere. A change to a known value
// gets a time later than any that field had, also when this PC's clock is behind the one that set
// it. True when something was noted.
// `chosen`: a value that shows up for the first time was put there by the player just now. Otherwise it may be only
// what the launcher starts with, and gives way to whatever the account has.
bool noteChanges(Kept& here, const QJsonObject& now, double time, bool chosen = false);

// Keeps chosen things the same on every PC the account is used on: reads the account's copy
// when the account signs in, applies what is newer there, and sends what is newer here a few
// seconds after it changed. Nothing is sent while it is off.
class AccountSync : public QObject {
    Q_OBJECT
   public:
    struct Source {
        QString key;  // one of the keys the service takes: "settings", "look", "favorites", ...
        // Everything this PC has, field by field.
        std::function<QJsonObject()> read;
        // Take these values over. Only fields that changed are given.
        std::function<void(const QJsonObject& changed)> apply;
        // Whether there is something to read and apply right now; left empty, always.
        std::function<bool()> ready;
        // The account emptied this document at `at` (statistics deleted): what the PC kept from before is not to come
        // back. Called before read(). Optional.
        std::function<void(double at)> cleared;
        // The account's copy as it came, before anything here is put to it: afterwards nobody can tell any more what
        // was whose. Called before read(). Optional.
        std::function<void(const QJsonObject& there)> before;
        // The account's copy was read just now, whether or not anything in it was new. Optional.
        std::function<void()> heard;
        // The account has what this PC has, as the signal sent() says it. Optional.
        std::function<void(bool changed)> sent;
        // Two states of one field are put together, and neither wins (see mergeKept). Optional.
        KeepBoth join;
        // Kept with the account whether or not "keep my settings" is on: things the person saved there on purpose.
        bool always = false;
        // Every value in it is something the player did, never a default of the launcher: see noteChanges().
        bool chosen = false;
        // What it reads is this PC's, the same for every account used here (the launcher's settings), not something
        // stored for each account. When another account comes to this PC, what is here is the last one's choices,
        // never a change the new one made.
        bool ofThisPc = false;
    };

    explicit AccountSync(Account* account, QObject* parent = nullptr);

    void add(const Source& source);
    // What a source reads may be different now.
    void touched(const QString& key);
    // A source that was not ready is: read the account's copy again and go on from there.
    void back(const QString& key);
    // What the source reads now is how this PC was found, and nobody chose it over the account's copy: where the two
    // differ both keep theirs, until either is changed.
    void asFound(const QString& key);

    bool enabled() const { return m_enabled; }
    // `fromAccount`: switched on by the person just now. It starts again from the account's copy: what was
    // changed here while it was off is not sent over what the account has.
    void setEnabled(bool enabled, bool fromAccount = false);
    // How long after a change it is sent, and how long after giving up on a contested send it tries again.
    void setPace(int sendAfterMs, int againAfterMs);

   signals:
    // Values from another PC were taken over here.
    void applied(const QString& key, int fields);
    // The account has what this PC has. `changed`: because something was sent just now, not because it already did.
    void sent(const QString& key, bool changed);

   private:
    struct State {
        Source source;
        int rev = 0;
        Kept here;
        // Fields where this PC has something else than `here` says, and nobody chose that: the source refused the
        // account's value (a wider privacy choice waits for a yes) or rounded it. What this PC has instead.
        // Never sent: it is no change, and sent it would undo the choice on the PC where it was made.
        QJsonObject held;
        bool known = false;    // what the account has is known since signing in: read, or said to be unchanged
        bool unsent = false;   // something here has not reached the account yet
        bool busy = false;
        bool again = false;
        int tries = 0;
        bool resting = false;  // the last call was not taken, and is made again when it has rested
        int misses = 0;        // how many in a row were not
        bool fromAccount = false;  // the next load starts from the account's copy
        qint64 quietUntil = 0;     // the service does not keep this yet; it is asked again after that
    };

    void start();
    void settle();
    void settleOne(const QString& key);
    bool wanted(const State& state) const;
    void load(State& state);
    void save(const State& state);
    // A service from before this document was kept says so by its error, and is left alone with it for a day. Nothing is
    // noted meanwhile: what this PC has by then is how it was found, and no change that beats another PC's.
    bool unknownThere(State& state, const Reply& reply);
    static bool quiet(const State& state);
    void holdWhatDiffers(State& state);
    void said(State& state, bool changed);
    // Notes what changed here since the last look. True when something did.
    bool look(State& state);
    void pull(const QString& key);
    void push(const QString& key);
    // After a call the service did not get, or could not take now: again once it has rested, at least as long as the
    // service said. What it will never take is not sent again. False for that.
    bool tryAgain(const QString& key, const Reply& reply);
    void take(State& state, int rev, const Kept& there);
    // Hands values to the source. What the source says about its own changes meanwhile is not a change made here.
    void applyHere(State& state, const QJsonObject& changed);

    Account* m_service;
    QHash<QString, State> m_states;
    QTimer m_soon;
    QStringList m_waiting;
    QString m_account;
    bool m_enabled = true;
    bool m_applying = false;
    int m_againAfter = 60000;
};

}  // namespace PortalAccount
