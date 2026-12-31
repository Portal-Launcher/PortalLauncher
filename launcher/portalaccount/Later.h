// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>

namespace PortalAccount {

class Account;

// What the account is told that nobody is waiting for: the day's check-in, play sessions, what the game counted
// in its worlds, which saved files are still wanted. It waits on this PC, in the account's notes, and goes in one
// request: the first one of the day soon after the launcher connects, then at most every few hours while something
// is waiting. A game that ended does not wait for that: it goes a minute later, and a crash at once, so a bad release
// shows the same day. Somebody whose games end one after the other is back to every few hours from the third in an hour.
// When the service says it is busy it goes once a day, and while it says to hold, not at all until the time it named.
// Nothing is lost on the way: what was not taken stays and goes with the next round.
//
// Everything somebody does by hand (a friend request, an invite, joining) does not wait here.
class Later : public QObject {
    Q_OBJECT
   public:
    enum class Pace { Normal, Slow, Hold };

    struct Section {
        // Its name in the request and in the answer.
        QString name;
        // What waits for this account, or a null value (or an empty list) for nothing.
        std::function<QJsonValue(const QString& account)> take;
        // What the service said about what was sent: `answer` is this section's part of the reply. When the section
        // as a whole failed it holds { error, message }.
        std::function<void(const QString& account, const QJsonValue& sent, const QJsonValue& answer)> done;
        // Whether what waits should go soon instead of with the next round (a new day's check-in). Counts only while
        // something does wait. Optional.
        std::function<bool(const QString& account)> soon;
    };

    static Later* get();
    // For the launcher there is the one get() gives. A test makes its own, on an account of its own.
    explicit Later(Account* account);

    void add(const Section& section);
    // Something was put in a section, or the account came back: the next round is planned.
    void nudge();
    // A game of this account ended and what is known of it waits in its section: a round goes soon. Remembered over a
    // restart, so a game that ended as Portal closed goes soon after Portal is opened again.
    void gameEnded(const QString& account, bool crashed);
    // Nothing of this account's games is told any more, not even when they ended.
    void forgetGames(const QString& account);
    // What a game left behind (a crash's cause, its worlds) is being read, or no longer. Called in pairs. A round that
    // goes only because a game ended waits for it: what was sent already cannot be added to.
    void reading(bool on);
    // How busy the service says it is, from its hello or a pace message: { level, until }.
    void hearPace(const QJsonObject& pace);
    Pace pace() const { return m_pace; }

    // Whether a section's or an item's refusal means "not now" (it stays and goes with a later round) rather than
    // "never" (it stops waiting): held, slowed, busy, over this round's share, or the account's room full for now.
    static bool notNow(const QString& why);

    // Sends what waits now, whatever the plan said.
    void sendNow();

    // How often a round goes while something waits, and while the service is busy.
    static constexpr qint64 kEvery = 6LL * 60 * 60 * 1000;
    static constexpr qint64 kEverySlow = 24LL * 60 * 60 * 1000;
    // After a round that did not reach the service.
    static constexpr qint64 kAfterFailure = 15LL * 60 * 1000;
    // How long after a game a round goes for it. After a crash it goes at once.
    static constexpr qint64 kAfterGame = 60LL * 1000;
    // From this many games that ended within the time below, what they left waits for the next ordinary round.
    static constexpr int kManyGames = 3;
    static constexpr qint64 kManyWithin = 60LL * 60 * 1000;
    // A round stays under what the service takes at once (4 MB), with room to spare.
    static constexpr qsizetype kBytesAtOnce = 3 * 1024 * 1024;

    // For tests: the wall clock, in milliseconds since 1970, and the spread that comes on top of every plan.
    void setNow(std::function<qint64()> now);
    void setSpread(int fromMs, int toMs);
    // When the next round is planned, on that clock; -1 for none.
    qint64 plannedAt() const { return m_plannedAt; }

   signals:
    void paceChanged();
    // A round was answered.
    void sent();

   private:
    qint64 nextAt(const QString& account) const;
    bool waiting(const QString& account) const;
    // Whether the service says to hold right now.
    bool held(qint64 now) const;
    void plan(qint64 at);

    Account* m_account;
    QList<Section> m_sections;
    QTimer m_timer;
    bool m_sending = false;
    Pace m_pace = Pace::Normal;
    qint64 m_until = 0;
    // When it said so.
    qint64 m_heardAt = 0;
    qint64 m_failedAt = 0;
    // The last round was split because it was too big: the rest is due at once, not in a few hours.
    bool m_rest = false;
    // How many games that ended are being read.
    int m_reading = 0;
    // The time noted for a game when the round that is out left.
    qint64 m_gameOut = 0;
    qint64 m_plannedAt = -1;
    std::function<qint64()> m_now;
    int m_spreadFrom = 15 * 1000;
    int m_spreadTo = 45 * 1000;
};

}  // namespace PortalAccount
