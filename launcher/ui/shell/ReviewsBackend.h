// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

#include "discover/FrontPlan.h"
#include "discover/ReviewWords.h"

namespace PortalAccount {
struct Reply;
}

namespace Portal {

class Discover;
class Library;
class PlayedWith;
class StorefrontBackend;
class Window;

// What players say about packs, mods and the rest, in QML as `Reviews`. The service decides who reads what; nothing
// here hides anything. Projects go by the names Discover gives them ("AANobbMI", "cf:238222"), and the same project on
// both sites is one: its reviews are read together, and a player has one answer for the two of them.
//
// A review is what the service sends: { id, project, kind, by, answer, tags, words, minutes, version, game, at, changed,
// helpful, marked, nays, disliked, audience, hidden, reply, seen }. `helpful` is how many liked it and `nays` how many did
// not; `seen`, how many people had it on screen, comes with the player's own. `answer` is 3 for "I recommend it" and 1 for "I don't"; a 2 is an older yes.
class ReviewsBackend : public QObject {
    Q_OBJECT
    // Portal's service keeps reviews. Until it has said so nothing of them is shown, and it is asked nothing about them.
    Q_PROPERTY(bool offered READ offered NOTIFY accountChanged)
    // Signed in to Portal as well: only then can reviews be read or written. The rating itself needs no account.
    Q_PROPERTY(bool available READ available NOTIFY accountChanged)
    // The service takes a thumb with one press, and says which friends recommend something.
    Q_PROPERTY(bool thumbs READ thumbs NOTIFY accountChanged)
    // Goes up whenever something one of the functions answers may have changed.
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    // The project whose reviews are on screen: { key, state, message, mine, reviews, more, loadingMore, answer, makes }.
    // `state` is "off" (not signed in), "loading", "ready", "offline" or "failed". With them comes what is said of the
    // project itself: `words`, [[tag, how many]], `versions`, [[version, yes, of]], and `rush`, how many came on one day
    // when that is far more than usual. `tag` is the word the list is narrowed to.
    Q_PROPERTY(QVariantMap page READ page NOTIFY pageChanged)
    // What was played most and has no answer yet, as rows of the page that asks about all of them at once.
    Q_PROPERTY(QVariantList toRate READ toRate NOTIFY changed)
    // An answer is on its way to the service.
    Q_PROPERTY(bool sending READ sending NOTIFY pageChanged)

   public:
    // As much play as an answer needs, here and in the service.
    static constexpr int kLeastMinutes = 30;

    ReviewsBackend(Library* library, Discover* discover, StorefrontBackend* store, QObject* parent = nullptr);
    static ReviewsBackend* of(Window* window);
    // Somebody who has written a review hears of the maker's answer without opening Discover.
    static void startFor(Window* window);

    bool offered() const { return m_offered; }
    bool available() const { return m_signedIn && m_offered; }
    bool thumbs() const;
    int revision() const { return m_revision; }
    QVariantMap page() const { return m_page; }
    bool sending() const { return m_sending; }
    QVariantList toRate() const { return m_toRate; }

    // How many of those who played it recommend it: { percent, yes, all, lately? }, or nothing while nobody has said. The
    // player's own answer is in it from the moment it is pressed. Everybody's come as one list, asked for when a page
    // that shows ratings is looked at and the last one is an hour old; it is kept, and shown without a connection.
    Q_INVOKABLE QVariantMap rating(const QVariantMap& hit);
    // How long it was played here: { minutes, left, version, game, instances }. `left` is what is missing before it can
    // be rated. That is the time it was really there for, also when it is gone again; `instances` are those that have it.
    Q_INVOKABLE QVariantMap played(const QVariantMap& hit) const;
    // The player's own review of it, or nothing.
    Q_INVOKABLE QVariantMap mine(const QVariantMap& hit) const;

    // Puts a project's reviews in `page`. Asked for again within a few minutes, the ones already here are shown.
    Q_INVOKABLE void open(const QVariantMap& hit);
    Q_INVOKABLE void close();
    Q_INVOKABLE void retry();
    // Only the yes (3) or the no (1); 0 is all of them.
    Q_INVOKABLE void show(int answer);
    // Only those that chose this word; the same again, or an empty one, is all of them.
    Q_INVOKABLE void showTag(const QString& tag);
    Q_INVOKABLE void more();

    // { answer, tags, words, audience }. Time played, version and game are added here.
    Q_INVOKABLE void write(const QVariantMap& hit, const QVariantMap& review);
    // Only the answer, 3 or 1, or 0 to take it back: words, tags and who may read it stay. Shown at once and sent a moment
    // later with whatever else was pressed, so a whole list of mods is one question to the service.
    Q_INVOKABLE void say(const QVariantMap& hit, int answer);
    // Up to three words for an answer already given, one press each; what else was said stays.
    Q_INVOKABLE void describe(const QVariantMap& hit, const QStringList& tags);
    // The page with `toRate` was opened: it is not kept for the next start.
    Q_INVOKABLE void ratedPlayed();
    // Which friends recommend it and which do not: { yes: [{ id, name }], no: [...] }. Asked for together, once an hour.
    Q_INVOKABLE QVariantMap friendsSay(const QVariantMap& hit);
    Q_INVOKABLE void remove(const QVariantMap& review);
    // A like (1), a dislike (-1) or neither (0).
    Q_INVOKABLE void vote(const QVariantMap& review, int way);
    // It was on screen long enough to be read. Told to the service in lots, which counts a reader once a day and keeps
    // no list of who they were.
    Q_INVOKABLE void saw(const QVariantMap& review);
    // `why` is rude, person, spam, untrue or other; `what` is words or reply.
    Q_INVOKABLE void report(const QVariantMap& review, const QString& why, const QString& what = QStringLiteral("words"));
    // The maker's answer; empty takes it away.
    Q_INVOKABLE void answer(const QVariantMap& review, const QString& words);

    // What somebody was in the middle of writing, kept while the launcher runs.
    Q_INVOKABLE QVariantMap draft(const QString& key) const { return m_drafts.value(key); }
    Q_INVOKABLE void setDraft(const QString& key, const QVariantMap& draft);

    // Somebody's reviews, for their profile: { state, reviews } with each project's own { title, icon } as `hit`.
    Q_INVOKABLE QVariantMap person(const QString& id);
    // The project a review is about, once its site has said what it is; {} until then, and `changed` comes with it.
    Q_INVOKABLE QVariantMap projectOf(const QVariantMap& review);

   signals:
    void accountChanged();
    void changed();
    void pageChanged();
    // The player's answer is kept (or taken away).
    void written(const QVariantMap& review);
    void removed(const QVariantMap& review);
    // Somebody pressed Edit on one of their reviews somewhere else: the form of that project opens with the draft in it.
    void editAsked(const QString& key);
    void reported();
    // The maker's answer to this review is kept (or taken away).
    void answerKept(const QVariantMap& review);
    // Something could not be done; `code` is the service's word for why, `message` the sentence to show.
    void refused(const QString& code, const QString& message);

   private:
    struct Shown {
        QVariantMap page;
        qint64 at = 0;
    };
    struct Person {
        QString state;
        QVariantList reviews;
        qint64 at = 0;
    };

    // The player's own list has changed: asked for again, while what is known of it stays on the page.
    void renewOwn(const QVariantMap& gone = {});
    void startOver();
    // Asks once, a while after the start (ReviewsPlayed.cpp).
    void askAboutPlayed();
    void readToRate();
    void othersMoved();
    void bump();
    void fetch(bool more);
    void loadMine(bool force = false);
    void takeMine(const QVariantList& reviews);
    void sayWith(const QVariantMap& hit, int answer, const QStringList* tags);
    void sendSaid();
    // Nobody could be reached: what was pressed waits here and goes later.
    void sayLater(const QJsonArray& answers, const QHash<QString, QVariantMap>& before, int seconds);
    // The player's own, for a start without a connection.
    void keepMine() const;
    void readMine();
    // Writes down what is not sent yet: Portal may be closed right after a press.
    void keepSaid();
    void takeUpSaid();
    void askFriends();
    void setMine(const QVariantMap& review);
    void sayAnswers();
    void loadCircle(const QString& type);
    Discovery::Front::Shelf bestRated(const QString& type);
    void putInPage(const QVariantMap& review);
    void sendSeen();
    void askMaker();
    void refuse(const PortalAccount::Reply& reply);
    QString problemOf(const PortalAccount::Reply& reply) const;
    QStringList keysOf(const QVariantMap& hit) const;
    // The names its answers are filed under, which on both sites is one as soon as the service knows it.
    QStringList filedUnder(const QVariantMap& hit) const;
    QString keptAs(const QString& key) const;
    void readRatings();
    void askRatings();
    void takeRatings(const QJsonObject& list);
    void takeTotals(const QJsonObject& body);
    void know(const QVariantMap& review);

    Library* m_library;
    Discover* m_discover;
    StorefrontBackend* m_store;
    PlayedWith* m_played;
    QString m_account;
    bool m_signedIn = false;
    bool m_offered = false;
    int m_revision = 0;
    bool m_sending = false;
    int m_round = 0;
    QVariantMap m_hit;
    QVariantMap m_page;
    QHash<QString, Shown> m_kept;
    QHash<QString, QVariantMap> m_mine;  // by the service's name for the project
    QHash<QString, QVariantMap> m_known;  // the same as the service has them: what is pressed here comes to it later
    bool m_mineKnown = false;
    bool m_mineAsking = false;
    QHash<QString, QVariantMap> m_drafts;
    QVariantList m_toRate;
    // Answers pressed and not sent yet, by project, and what each was before.
    QHash<QString, QJsonObject> m_said;
    QJsonArray m_sayingWhat;  // on its way
    QHash<QString, QVariantMap> m_saidBefore;
    QTimer m_saidSoon;
    bool m_sayingNow = false;
    // Reviews that were on screen: told and still to tell.
    QSet<int> m_seenToday;
    QSet<int> m_seenToTell;
    QTimer m_seenSoon;
    // How everything is rated, and what the service said since of single projects.
    Discovery::RatingList m_ratings;
    QByteArray m_ratingsTag;
    qint64 m_ratingsAsked = 0;
    bool m_ratingsAsking = false;
    struct Fresh {
        Discovery::Tally tally;
        bool mine = false;  // the player's own answer is in it
        qint64 at = 0;      // in the service's time
    };
    QHash<QString, Fresh> m_fresh;
    QHash<QString, QString> m_filed;  // a name that was sent, and the one the service has it under
    // What friends say, by project; asked for in lots.
    struct Friendly {
        QVariantMap said;
        qint64 at = 0;
    };
    QHash<QString, Friendly> m_friendly;
    QSet<QString> m_friendlyWanted;
    QTimer m_friendlySoon;
    QHash<QString, Person> m_people;
    // Who is a friend and who is blocked, as far as the answers kept here go.
    QStringList m_circle;
    // What the people somebody knows loved and play, by kind, for the front page.
    QHash<QString, QVariantList> m_loved;
    QHash<QString, qint64> m_circleAt;
    QHash<QString, QVariantMap> m_hits;
    QSet<QString> m_projectsAsked;
    QHash<QString, QStringList> m_projectsWanted;
};

}  // namespace Portal
