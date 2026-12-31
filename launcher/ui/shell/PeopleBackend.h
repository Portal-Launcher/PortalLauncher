// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

namespace PortalAccount {
struct Reply;
}

namespace Portal {

class App;
class Window;

// What players show of themselves, in QML as `People`. The service decides who sees what and leaves out what this
// player may not see, so nothing here hides anything: what is not in an answer was not sent.
//
// To show a person anywhere: PersonCard, with their Minecraft id. To open their profile: People.open(id, name). It
// lies over whatever page is showing and gives the keyboard back when it closes.
//
// Answers are kept for ten minutes and only in memory: what somebody took off their profile is gone from here with
// the next look, and with the launcher at the latest.
class PeopleBackend : public QObject {
    Q_OBJECT
    // Signed in to Portal: only then is there anything to ask.
    Q_PROPERTY(bool available READ available NOTIFY accountChanged)
    Q_PROPERTY(QString myId READ myId NOTIFY accountChanged)
    Q_PROPERTY(QString myName READ myName NOTIFY accountChanged)
    // The number of your profile, which its address has; -1 until the service has said it, as one from before numbers never does.
    Q_PROPERTY(int myNumber READ myNumber NOTIFY accountChanged)
    // Goes up whenever something person(), pack() or cape() answers may have changed.
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    // Your own: { state, profile, who: { part: audience }, public, words, wordsHidden, muted, pins, fresh, saving }.
    Q_PROPERTY(QVariantMap mine READ mine NOTIFY mineChanged)
    // Whom you follow and who follows you: { state, following: [...], followers: [...], fresh }.
    Q_PROPERTY(QVariantMap follows READ follows NOTIFY followsChanged)
    // Friends you can compare with: [{ id, name, state: "on" }].
    Q_PROPERTY(QVariantList compares READ compares NOTIFY comparesChanged)
    // Everything ever played on every PC, counted once, from this PC's own record (lifetime/LifeKeeper), signed in or
    // not: { player, total, dated, undated, worlds, since, years, months, packs, on, off, pcs, unnamed, perhaps, reading, card,
    // hands: { instance: { on, off } }, doubts: [{ instance, name, of, seconds }], folder: { there, on }, tell }. `tell`: nothing of it has gone to the
    // profile yet, and the player is to be told who will see it first.
    Q_PROPERTY(QVariantMap life READ life NOTIFY lifeChanged)
    // Somebody being looked up by their Minecraft name: { name, state: "" | "asking" | "nobody" | "limited" | "offline" }.
    // Found, their profile opens and this is empty again.
    Q_PROPERTY(QVariantMap looking READ looking NOTIFY lookingChanged)
    // Modrinth is being asked whether you make anything there.
    Q_PROPERTY(bool checkingCreator READ checkingCreator NOTIFY checkingCreatorChanged)
    // The site a sign-in is being asked for, to connect that account: "" when none is.
    Q_PROPERTY(QString connecting READ connecting NOTIFY connectingChanged)
    // What friends did in the last month that they let friends see: { state, items: [{ what: "skin" | "review" | "guest", by, at, ... }] }.
    Q_PROPERTY(QVariantMap lately READ lately NOTIFY latelyChanged)

   public:
    PeopleBackend(App* app, QObject* parent);
    static PeopleBackend* of(Window* window);

    bool available() const;
    QString myId() const;
    QString myName() const;
    int myNumber() const;
    int revision() const { return m_revision; }
    QVariantMap mine() const { return m_mine; }
    QVariantMap follows() const { return m_follows; }
    QVariantList compares() const;
    QVariantMap life() const;
    QVariantMap looking() const { return m_looking; }
    bool checkingCreator() const { return m_checkingCreator; }
    QString connecting() const { return m_connecting; }
    QVariantMap lately() const { return m_lately; }

    // Lays a profile over the page. `name` is shown until the profile says it.
    Q_INVOKABLE void open(const QString& id, const QString& name = {});
    // { state: "off" | "loading" | "ready" | "offline" | "failed", at, message, profile }. Asks for it when it is not
    // here or older than ten minutes; what is known stays while it is asked again. Read `revision` beside it.
    Q_INVOKABLE QVariantMap person(const QString& id);
    // Finds a Minecraft player by name, whether they use Portal or not, and opens their profile. Mojang is asked, and only
    // when this is called: never while a name is still being typed.
    Q_INVOKABLE void lookUp(const QString& name);
    // Whom this PC knows by that name, now or before, without asking anybody: [{ id, name, was, met, follows }]. Players you
    // were in a game with and those you follow; friends are in Friends. With nothing typed, whom you played with last.
    Q_INVOKABLE QVariantList known(const QString& text, int limit) const;
    // What was looked up last is no longer waited for or shown.
    Q_INVOKABLE void stopLooking();
    // Opens the window that asks for a name; and the one with every badge, where you choose which of yours to show.
    Q_INVOKABLE void findPlayer() { emit findRequested(); }
    Q_INVOKABLE void showBadges() { emit badgesRequested(); }
    // Asks again now.
    Q_INVOKABLE void refresh(const QString& id);

    Q_INVOKABLE void follow(const QString& id, const QString& name, bool on);
    // Takes somebody off your followers.
    Q_INVOKABLE void dropFollower(const QString& id);
    // `seen`: the list is on screen, so the new ones are no longer new the next time.
    Q_INVOKABLE void loadFollows(bool seen);
    // Somebody's friends, followers, or whom they follow, as far as each of them lets you see it:
    // { state, open, people: [{ id, name, badges, relation, follows }], hidden, next, more }.
    Q_INVOKABLE QVariantMap circle(const QString& id, const QString& list);
    // The next page of that list. `more` is true while it is on its way.
    Q_INVOKABLE void moreCircle(const QString& id, const QString& list);
    // Asks for it again.
    Q_INVOKABLE void reloadCircle(const QString& id, const QString& list);

    // "on" or "".
    Q_INVOKABLE QString comparing(const QString& id) const;
    // { state, me, them } for somebody you compare with.
    Q_INVOKABLE QVariantMap comparison(const QString& id);

    // `version`: of what they wrote, as it was read. The report is about that, whatever it says by now.
    Q_INVOKABLE void report(const QString& id, const QString& why, const QString& version);

    Q_INVOKABLE void loadMine();
    // Has the service ask Modrinth whether this player makes something there; the answer is creatorChecked().
    Q_INVOKABLE void checkCreator();
    // Opens that site in the browser, to sign in there. The account comes onto the profile once the player says there that it
    // is theirs, and `mine` has it then. connectAnswered() says whether the browser opened.
    Q_INVOKABLE void connectSite(const QString& site);
    // Takes a connected account off, here and on the profile.
    Q_INVOKABLE void disconnectSite(const QString& site);
    // Any of { who, words, links (the sites in order), pins, capeNames, forgetName, badgesSeen }. Shown at once, and put back when the service says no.
    Q_INVOKABLE void change(const QVariantMap& change);
    // Your profile as a "friend" or "everyone" gets it, asked of the service: { state, profile }.
    Q_INVOKABLE QVariantMap seenAs(const QString& who);

    // Answers to what `life` may ask: the hours nobody noted a player for are yours; an instance that looks like a copy
    // or came with hours is to count too; so are hours only a world's clock has; Minecraft's own folder is to be read as well; you have been told who sees your profile.
    Q_INVOKABLE void claimHours();
    Q_INVOKABLE void countToo(const QString& instance);
    Q_INVOKABLE void countPerhaps();
    Q_INVOKABLE void readOwnFolder(bool on);
    Q_INVOKABLE void toldWhoSees();

    // What a site calls a pack: { title, icon, state }. Looked up together, once a run.
    Q_INVOKABLE QVariantMap pack(const QString& key);
    // The picture of a cape by the name Mojang's texture host gave it; empty until it is here.
    Q_INVOKABLE QUrl cape(const QString& hash);

    // The picture of a skin by that name, the same way.
    Q_INVOKABLE QUrl skin(const QString& hash);

    // The comments on somebody's profile: { state, open, mayWrite, lines: [{ id, by, words, at, mayRemove }] }.
    Q_INVOKABLE QVariantMap guests(const QString& id);
    // `to` is the comment it answers, 0 for one of its own.
    Q_INVOKABLE void writeGuest(const QString& id, const QString& words, int to = 0);
    Q_INVOKABLE void removeGuest(const QString& id, int line);
    Q_INVOKABLE void reportGuest(const QString& id, int line, const QString& why);
    // The comments on your own profile are on the screen: none of them is new any more.
    Q_INVOKABLE void readGuests();
    // Answers to what this player wrote on somebody else's profile were on the screen.
    Q_INVOKABLE void readAnswers(const QString& id);

    // Your skins as others see them on your profile. Older ones by { hash, slim }; Mojang's picture host has to know them.
    Q_INVOKABLE void addSkins(const QVariantList& skins);
    Q_INVOKABLE void removeSkin(const QString& hash);
    Q_INVOKABLE void reportSkin(const QString& id, const QString& hash, const QString& why);
    // You put on another skin. Told once Mojang says so too, which takes it a minute.
    Q_INVOKABLE void skinChanged();

    // Asks what friends did, unless it was asked in the last ten minutes.
    Q_INVOKABLE void loadLately(bool now = false);

    // The light a player's page stands in, out of the colours of their own skin: { key, fill }. Empty for a skin that has
    // no colour to speak of, and for a file that cannot be read.
    Q_INVOKABLE QVariantMap light(const QUrl& skin);

#ifdef LAUNCHER_UI_DRIVER
    // Scripted runs: { person: id, profile, state } stands in for an answer; { mine: {...} } for your own.
    Q_INVOKABLE void lab(const QVariantMap& command);
#endif

    static constexpr qint64 kFreshMs = 10 * 60 * 1000;
    // Past this many the ones looked at longest ago are let go.
    static constexpr int kKept = 200;

   signals:
    void accountChanged();
    void changed();
    void mineChanged();
    void followsChanged();
    // Somebody is followed from now on, or no longer.
    void followed(const QString& id, bool on);
    void comparesChanged();
    void lifeChanged();
    void openRequested(const QString& id, const QString& name);
    void findRequested();
    void badgesRequested();
    void lookingChanged();
    void checkingCreatorChanged();
    void connectingChanged();
    // `problem`: "" when the browser is open at `site`, or what went wrong.
    void connectAnswered(const QString& site, const QString& problem);
    void latelyChanged();
    // The comment is on their profile; or why not.
    void guestWritten(const QString& id);
    void guestRefused(const QString& id, const QString& message);
    // Somebody wrote in yours.
    void guestCame();
    void skinsAdded(int count);
    // `problem`: "" when the badge is yours now, "not_linked" without a Modrinth account, or why not; `message` says it.
    void creatorChecked(const QString& problem, const QString& message);
    // Your words or a choice could not be saved; `message` says why.
    void refused(const QString& message);

   private:
    struct Answer {
        QString state;
        QString message;
        qint64 at = 0;
        qint64 asked = 0;
        bool asking = false;
        QVariantMap body;
    };
    using Answers = QHash<QString, Answer>;

    void startOver();
    void bump();
    QVariantMap show(const Answer& answer, const QString& part) const;
    void ask(Answers& into, const QString& key, const QString& path);
    void say(const QString& kind, const QString& title, const QString& detail = {});
    void takeGuests(const QString& id, const QVariantMap& body);
    void texture(const QString& hash, bool cape, QHash<QString, QUrl>& into, QSet<QString>& asked);
    void changeSkins(const QJsonObject& body, const QString& problem, std::function<void()> then);
    void sayProblem(const QString& title, const PortalAccount::Reply& reply);
    void takeMine(const QVariantMap& body);
    void nameCapes();
    void lookUpPacks();
    void setLooking(const QString& name, const QString& state);
    void tellMinecraft();
    void setCheckingCreator(bool on);

    App* m_app;
    QString m_account;
    int m_revision = 0;
    bool m_bumping = false;
    Answers m_people;
    Answers m_comparisons;
    Answers m_views;
    Answers m_guests;
    Answers m_circles;  // by "<id>/people/<list>"
    QVariantMap m_lately;
    qint64 m_latelyAt = 0;
    bool m_latelyAsking = false;
    QTimer m_skinSoon;
    QVariantMap m_mine;
    QVariantMap m_mineKept;
    QList<QPair<int, QVariantMap>> m_saving;  // choices on their way, in order
    int m_choice = 0;
    int m_sending = 0;  // the one the account is asked about right now
    // Hands on what Mojang signed about somebody whose profile was opened, so that Portal can write down what changed.
    void tellSeen(const QString& plain, const QString& value, const QString& signature);
    void showMine();
    void sendChoice();
    QVariantMap m_looking;
    int m_look = 0;  // which question to Mojang is the one waited for
    bool m_checkingCreator = false;
    QString m_connecting;
    bool m_minecraftAsked = false;
    QVariantMap m_follows;
    bool m_followsAsking = false;
    QHash<QString, QVariantMap> m_packs;
    QStringList m_packsWanted;
    QTimer m_packsSoon;
    QHash<QString, QUrl> m_capes;
    QSet<QString> m_capesAsked;
    QSet<QString> m_capesTold;
    QHash<QString, QUrl> m_skins;
    QSet<QString> m_skinsAsked;
    QHash<QString, int> m_textureTries;
    QHash<QString, QVariantMap> m_lights;
    mutable QVariantMap m_life;
#ifdef LAUNCHER_UI_DRIVER
    QVariantMap m_lifeLab;
#endif
};

}  // namespace Portal
