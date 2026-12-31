// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <functional>
#include <optional>
#include <utility>

#include "discover/WorldModsFind.h"
#include "portalsocial/PackChanges.h"

namespace PortalAccount {
struct Reply;
}

namespace Portal {

class App;
class DiscoverJob;
class Friends;
class InstanceItem;
class Library;
class Sharing;
class SharedPack;
class Window;

// Shared packs that friends look after together, and test versions of them.
//
// Modrinth takes a new version from the pack's owner only. So the others send what they changed, and the owner's
// launcher puts it in and makes the version. A friend the owner lets change the pack doesn't wait for that: what they
// send is laid over the owner's version by every launcher that plays it (PortalSocial::withLive), and goes into the next
// one like the rest. What was sent is only a wish: the files come from Modrinth, are measured
// against the sums, and the pack is looked at before friends get it. Nothing here remembers what it was doing. What
// went in is read off the pack itself after every push, so a power cut between two steps needs no repair.
class PackCrew : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    // Read it before of() and testOf(): what those return is new each time this is.
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    // What is being put into an instance now: { share, instanceId, phase, stage, progress, problem, troubles }, phase
    // "" for nothing, else looking, getting, byHand, checking, sending, trouble, failed or done.
    Q_PROPERTY(QVariantMap work READ work NOTIFY workChanged)

   public:
    static PackCrew* of(Window* window);

    bool available() const;
    int revision() const { return m_revision; }
    QVariantMap work() const;

    // One shared pack by its id on Modrinth: { known, mine, inside, change, owner, people, tests, waiting, clashes,
    // already, history, live, unsent }. already: what everybody has and no version holds yet. change: what this player changes goes to everybody at once.
    Q_INVOKABLE QVariantMap of(const QString& share) const;
    // Asks the service again, and looks at the files here to say what still fits. For when its window opens.
    Q_INVOKABLE void look(const QString& share);
    // Friends who could look after it, those who do first: [{ id, name, uuid, may, change }]
    Q_INVOKABLE QVariantList friendsFor(const QString& share) const;
    // change: without waiting for a yes.
    Q_INVOKABLE void let(const QString& share, const QString& who, bool change = false);
    Q_INVOKABLE void unlet(const QString& share, const QString& who);
    // The owner's end of it, or one's own going.
    Q_INVOKABLE void end(const QString& share);

    // What is different here from the pack, or from the test this instance is: answered with compared().
    Q_INVOKABLE void compare(const QString& instanceId);
    // Sends those of what compared() last named.
    Q_INVOKABLE void suggest(const QString& instanceId, const QList<int>& which, const QString& why);
    // Sends them to everybody at once, for somebody the owner lets do that. Answered with told("change"), or with
    // clashed() when somebody else changed the same thing in the meantime; settle() says whose counts.
    Q_INVOKABLE void change(const QString& instanceId, const QList<int>& which, const QString& why);
    Q_INVOKABLE void settle(const QList<int>& mine);
    Q_INVOKABLE void takeBack(const QString& share, int number);
    // Asks Modrinth for that version, to see what it takes to have the pack like that again. changed() when it is there.
    Q_INVOKABLE void planBack(const QString& share, int version);
    // What planBack() found: { ready, problem, changes, live, loose }. loose: files that can't be had from Modrinth.
    Q_INVOKABLE QVariantMap backTo(const QString& share, int version) const;
    // Does it, the way this player's changes go out: as a version, at once, or as a suggestion.
    Q_INVOKABLE void goBack(const QString& share, int version);

    // The owner's answers. picks: [{ n, items: [index] }]
    Q_INVOKABLE void take(const QString& share, const QVariantList& picks);
    Q_INVOKABLE void decline(const QString& share, const QVariantList& picks);
    // Of several that clash this one goes in, and the others are left out.
    Q_INVOKABLE void choose(const QString& share, int number, int index);
    // Everything that counts already and is in no version yet, into the owner's own copy and out as a version.
    Q_INVOKABLE void takeLive(const QString& share);
    // The owner had started going back, that never went out, and what friends changed is to stay after all.
    Q_INVOKABLE void keepLive(const QString& share);
    // It is in the instance and would not start like this; the owner knows better, or put it right.
    Q_INVOKABLE void sendAnyway();
    // It is in the instance, and only the way out to the friends broke off.
    Q_INVOKABLE void sendAgain();
    Q_INVOKABLE void dismiss();

    // The test version this instance is, or an empty map: { name, packName, share, over, news, mine }.
    Q_INVOKABLE QVariantMap testOf(const QString& instanceId) const;
    // only: the friends who may try it, or nobody for everybody who has the pack.
    Q_INVOKABLE void startTest(const QString& share, const QString& name, const QStringList& only = {});
    // Makes an instance of its own for it, or opens the one that is there.
    Q_INVOKABLE void tryTest(const QString& share, const QString& test);
    // `upTo` is the newest one that was shown. What came in since waits until it was seen too.
    Q_INVOKABLE void bring(const QString& instanceId, int upTo);
    Q_INVOKABLE void showNews(const QString& instanceId) { emit newsWanted(instanceId); }
    // Its changes become a suggestion for the pack, and the test is over.
    Q_INVOKABLE void testIntoPack(const QString& share, const QString& test);
    Q_INVOKABLE void dropTest(const QString& share, const QString& test);

    // What is different here from the version of the shared pack this instance has.
    struct Apart {
        QString problem;
        PortalSocial::PackDifference what;
        PortalSocial::PackNow before;
        PortalSocial::PackNow now;
        bool behind = false;
    };
    void apart(const QString& instanceId, const std::function<void(const Apart&)>& then);
    // Brings back what is missing or on another version than the pack. What the player added stays, and nothing goes out.
    // `keep` gets what undoRight() needs to undo it, before anything is touched; when it says no, nothing is.
    void putRight(const QString& instanceId, const std::function<bool(const QJsonObject& was)>& keep);
    void undoRight(const QString& instanceId, const QJsonObject& was);
    // Whether the last of these two got as far as changing files.
    bool touched() const { return m_touched; }
    using Scanned = std::function<void(bool, const PortalSocial::PackNow&)>;
    // What is in an instance, with the projects Modrinth knows the files by.
    void scan(const QString& instanceId, const Scanned& then);
    QString titleOf(const QString& project) const { return m_titles.value(project); }
    // Asks for the names of projects; changed() says when they are there.
    void nameThem(const QStringList& projects);
    // Asks for the list again.
    void refresh();

    // Scripted runs only.
    Q_INVOKABLE void lab(const QVariantMap& command);

   signals:
    void changed();
    void workChanged();
    // { changes: [{ kind, type, name, from, to }], unlisted, behind, failed }
    void compared(const QString& instanceId, const QVariantMap& what);
    // Somebody else changed the same things: [{ index, by, mine, theirs }], both like a change in of().
    void clashed(const QString& share, const QVariantList& about);
    // How something asked for went: what is let, unlet, suggest, change, take, decline, takeBack, end, test, bring, drop, right.
    // problem is empty when it did.
    void told(const QString& share, const QString& what, const QString& problem);
    void showWanted(const QString& share);
    // The calls for help between friends, which come with the list of packs (see HelpDesk).
    void lettersRead(const QJsonArray& letters);
    void instanceWanted(const QString& instanceId);
    // What is new in the test this instance is for, to be looked at before it goes in.
    void newsWanted(const QString& instanceId);

   private:
    struct Set {
        int n = 0;
        double at = 0;
        QString why;
        QString test;
        QString who;
        QString by;
        int version = 0;
        // Sent by somebody who may change the pack.
        bool direct = false;
        // The owner went back to this version with it.
        int back = 0;
        // With the place each has on the service: one that can't be read is left out and moves none of the others.
        QList<std::pair<int, PortalSocial::PackChange>> items;
    };
    struct Test {
        QString id;
        QString name;
        double at = 0;
        int base = 0;
        QString who;
        QString by;
        QStringList only;
    };
    struct Pack {
        QString id;
        QString share;
        QString name;
        int rev = 0;
        bool mine = false;
        bool inside = false;
        bool change = false;
        QString ownerId;
        QString ownerName;
        QVariantList people;
        QList<Test> tests;
        QList<Set> sets;
        bool read = false;
    };
    // What makes an instance a test version, kept beside it.
    struct Note {
        QString list;
        QString test;
        QString share;
        QString name;
        QString packName;
        // The newest change that is in it, and what the test was then.
        int last = 0;
        PortalSocial::PackNow then;
        // The newest one the player saw when they chose to try it. Not kept.
        int shown = 0;
    };
    struct Compared {
        QString share;
        QString test;
        QList<PortalSocial::PackChange> changes;
        PortalSocial::PackNow now;
        // The pack as it is without what was changed here.
        PortalSocial::PackNow before;
        bool behind = false;
    };
    // Changes on their way to everybody.
    struct Sending {
        QString share;
        QString instanceId;
        QList<PortalSocial::PackChange> changes;
        QString why;
        // The test they come from, which is over then.
        QString ends;
        // The pack they are said of, and the instance that has their files, to see whether it would still start.
        PortalSocial::PackNow before;
        QString from;
        bool checked = false;
        // Changes of others that everybody has and that were looked at: in these files, or settled by the player.
        QStringList known;
        int tries = 0;
        // Those somebody else changed too: their place in `changes`, what is there now, and which changes that were.
        struct Against {
            int index = 0;
            PortalSocial::PackChange theirs;
            QStringList places;
        };
        QList<Against> against;
    };
    // An earlier version somebody thinks of going back to.
    struct Back {
        QString share;
        int version = 0;
        bool ready = false;
        QString problem;
        QList<PortalSocial::PackChange> changes;
        QStringList loose;
    };
    struct Work {
        QString share;
        QString instanceId;
        QString phase;
        QString stage;
        double progress = 0;
        QString problem;
        QStringList troubles;
        // Only sending it failed, and that can be tried once more as it is.
        bool again = false;
        // Whether it would start could not be found out.
        bool unchecked = false;
        // Only this instance is put right; no version is made of it.
        bool onlyHere = false;
        // Of the game folder, for that: files to switch on and off once everything else is in.
        QStringList on;
        QStringList off;
        // Going back: what friends changed up to here counts up to the version that goes out, and not over it.
        int stopLive = 0;
        // And to which version.
        int backTo = 0;
        // For the pack it goes out afterwards; for a test this is what it is then.
        std::optional<Note> note;
        QList<PortalSocial::PackChange> changes;
        // Suggestions that clash with these, as picks for decline(): their senders hear no once these are in.
        QVariantList others;
    };
    PackCrew(Window* window, Library* library, App* app);

    void notYet(const QString& instanceId, const QString& what);
    bool mine() const;
    void readList(const QJsonObject& body);
    void lookAt(const QString& list);
    void read(const QString& list, const QJsonObject& body);
    void forget(const QString& list);
    const Pack* packOf(const QString& share) const;
    // The list of a pack one owns, made when it isn't there yet.
    void withList(const QString& share, const QString& what, const std::function<void(const QString& list)>& then);
    void call(const QByteArray& verb, const QString& path, const QJsonObject& body, const QString& share, const QString& what, const std::function<void()>& then = {});

    Sharing* sharing() const;
    SharedPack* pack(const QString& share) const;
    void learn(const QList<PortalSocial::PackChange>& changes);
    void announce(const Pack& one);
    void sendLive(Sending sending);
    // Whether the pack would start with these in it. sendLive() goes on when it does, or when the player says so.
    void tryOut(const Sending& sending);
    // Puts what this player wants of the pack on its way, whichever way that is for them.
    void wish(const QString& share, const QList<PortalSocial::PackChange>& changes, const QString& why, const QString& ends);
    bool busy() const;
    // A version of the pack as Modrinth has it. What `now` has under the same name counts as the file it is; the rest of
    // what isn't on Modrinth is named. `problem` says why there is nothing to go by.
    struct Version {
        QString problem;
        PortalSocial::PackNow what;
        QString minecraft;
        QStringList loose;
        bool broken = false;  // its push broke off
    };
    void versionBefore(const QString& share, int number, int tries, const std::function<void(const Version&)>& then);
    void versionOf(const QString& share, int number, const PortalSocial::PackNow& now, const std::function<void(const Version&)>& then);
    // The pack as everybody has it, for whoever has it here.
    void asShared(const QString& share, const std::function<void(const QString& problem, const PortalSocial::PackNow&)>& then);
    // A version that went out without this window, on Play or while Portal had no answer: what changed with it is read
    // off the two versions.
    void noteVersion(const QString& share, int version);
    int wentBackTo(const QString& share, int version);
    void answer(const QString& list, const QList<QJsonObject>& bodies, int tries = 0);
    QString keyFor(const QString& list, const QJsonObject& what);
    void answeredFor(const QString& key, const PortalAccount::Reply& reply);
    void sent(const QString& share, int version, bool beforeKnown, const PortalSocial::PackNow& before, const PortalSocial::PackNow& after);

    QVariantMap changeMap(const PortalSocial::PackChange& change) const;
    QVariantMap setMap(const Set& set, PortalSocial::PackNow* running) const;
    QString nameOf(const PortalSocial::PackChange& change) const;

    static std::optional<Note> readNote(const QString& instanceRoot);
    static QByteArray noteText(const Note& note);
    static bool writeNote(const QString& instanceRoot, const Note& note);
    QString rootOf(const QString& instanceId) const;
    const Note& noteOf(const QString& instanceId) const;
    static bool holds(const PortalSocial::PackNow& now, const Set& set);
    void makeTest(const Note& note);
    void finishTry(InstanceItem* item);

    void begin(const QString& share, const QString& instanceId, const QList<PortalSocial::PackChange>& changes, const std::optional<Note>& note, bool onlyHere = false, int stopLive = 0);
    void findFiles(const PortalSocial::PackNow& now);
    void fill(const PortalSocial::PackNow& now, const QList<Discovery::WorldMatch>& found);
    void watch();
    void moveLoader();
    void check();
    void goOut();
    void finished();
    void stop(const QString& problem, bool again = false);
    void phase(const QString& phase, const QString& stage = {}, double progress = 0);

    Window* m_window;
    Library* m_library;
    App* m_app;
    int m_revision = 0;
    // By the list's own id.
    QHash<QString, Pack> m_packs;
    QHash<QString, PortalSocial::PackNow> m_now;  // by share
    QHash<QString, Compared> m_compared;          // by instance
    QHash<QString, QString> m_titles;             // by project
    QHash<QString, QString> m_numbers;            // by version
    mutable QHash<QString, Note> m_tests;         // by instance; an empty one for those that are no test
    Work m_work;
    std::optional<Sending> m_sending;
    // Waits for the player's word: the pack would not start with it.
    std::optional<Sending> m_held;
    Back m_back;
    // The versions of packs whose changes were written down, or are being.
    QSet<QString> m_noted;
    // Versions whose push broke off, as share and number: nobody ever had them.
    QSet<QString> m_broken;
    QSet<QString> m_noting;
    // By pack: the version the owner went back to, the newest one before that, and the one it went out as.
    struct WentBack {
        int to = 0;
        int over = 0;
        int as = 0;
    };
    QHash<QString, WentBack> m_wentBack;
    int m_turn = 0;
    bool m_touched = false;
    QPointer<DiscoverJob> m_job;
    QPointer<Discovery::WorldModsFind> m_find;
    // The test an instance is being made for.
    std::optional<Note> m_trying;
    // And one that is being looked up for that, before there is an instance to wait for.
    bool m_planned = false;
    // The calls that made something new and have no answer yet, each with the word it went out with.
    QHash<QByteArray, QString> m_said;
    bool m_asked = false;
    // What available() was when it was last said.
    bool m_offered = false;
    bool m_lab = false;
};

}  // namespace Portal
