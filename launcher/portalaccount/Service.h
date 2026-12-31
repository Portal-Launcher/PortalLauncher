// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QUrl>

#include <functional>
#include <utility>

#include "Account.h"
#include "People.h"
#include "AccountStore.h"
#include "Chat.h"

class QNetworkReply;
class QWebSocket;

namespace PortalAccount {

class Later;

// The launcher's connection to Portal's account service (portal-api). The account is the Minecraft
// account chosen in the launcher: nothing to register, no password. It signs in by itself once, keeps
// one live line open, and everything about friends, worlds and sync goes through here.
//
// A build without a service address, or a person who switched accounts off, has none of it: no
// request is made and the launcher behaves as it did before.
class Service : public Account {
    Q_OBJECT

   public:
    enum class State {
        Off,         // no service in this build, or switched off
        NoAccount,   // no Microsoft account is chosen
        Connecting,  // proving who it is, or waiting for Minecraft's own sign-in to finish
        SignedIn,
        Failed,  // see problem()
    };
    static Service* get();
    // Whether there is a service to talk to at all.
    static bool available();
    // Where it is, with its version: https://api.portallauncher.com/v1. Empty when there is none. For what is
    // the same for everybody and needs no sign-in; everything else goes through call().
    static QString address();
    // Whether a page is on the website that belongs to this build's service. Only such a page is opened signed in.
    static bool ownSite(const QUrl& url);
    // The service's own part of what can wait: the day's check-in. Later::get() calls it once.
    void addLaterSections(Later* later);

    State state() const { return m_state; }
    bool signedIn() const override { return m_state == State::SignedIn; }
    // This PC has signed this Minecraft account in to Portal before, and the account is switched on.
    bool expected() const { return m_state != State::Off && !m_id.isEmpty() && m_box.note(m_id, QStringLiteral("known")).toBool(); }
    QString problem() const { return m_problem; }
    // The Minecraft sign-in itself has run out: trying Portal again cannot help until the person signs in to Minecraft.
    bool accountStale() const { return m_state == State::Failed && m_accountStale; }
    // The service no longer works with a launcher this old. Nothing is asked of it until Portal is updated.
    bool outdated() const { return m_outdated; }
    // While signing in fails: who else it is failing for, from the status page on portallauncher.com. "portal" when
    // Portal's own service is down for everyone, "minecraft" when Microsoft's sign-in is, and empty when nothing says
    // so (it is up, or the status page could not be reached either, which points at this PC's connection).
    QString downForAll() const { return m_state == State::Failed ? m_downForAll : QString(); }
    // The same, read from the status page's answer.
    static QString downIn(const QByteArray& status);
    // A name for anybody on the lists. Where the service has none yet (a request to somebody Mojang has not
    // vouched for to it), the one this PC read from Minecraft's own friends list.
    QString nameFor(const QString& id) const;
    void rememberNames(const QJsonObject& byId);
    QString id() const override { return m_id; }
    QString name() const { return m_name; }
    // The live line is up. While it is down nobody is called online.
    bool online() const { return m_lineReady; }
    // The service said with its first word that it has worlds friends carry on for each other.
    bool keepsWorlds() const { return m_lineReady && m_keepsWorlds; }
    // The service said with its first word that it has packs friends look after together, and calls for help.
    // It stays said while the line is away for a moment.
    bool looksAfterPacks() const { return m_looksAfterPacks; }
    // It keeps a question at the door for longer than a minute, and tells who may come in what a world is called and how
    // many are in it.
    bool tellsRooms() const { return m_tellsRooms; }
    // The service knows one-press answers, skins and comments on profiles, and what friends did lately. What it said last
    // holds until it says otherwise: without it none of that is offered.
    bool social() const;
    // The live line was tried and did not open. It is tried again by itself.
    bool unreached() const { return signedIn() && !m_lineReady && m_lineFailures > 0; }
    // What GET /me says: prefs, links, admin, session. Empty until it has answered.
    const QJsonObject& me() const override { return m_me; }
    // `then` belongs to the service itself; nothing outside hands one in.
    void refreshMe(const Callback& then = {});
    // The line's first word for this sign-in has come (or the line would not open): whether the account's
    // kept documents changed since this PC last read them is known, or known to be unknown.
    bool settled() const override { return m_settledRound == m_round; }
    // The number each kept document stands at, by key; only worth reading when revsKnown().
    bool revsKnown() const override { return settled() && m_revsKnown; }
    const QJsonObject& revs() const override { return m_revs; }
    // The answer never comes once `ctx` is gone, as with call().
    void setPref(QObject* ctx, const QString& key, const QJsonValue& value, const Callback& then = {});
    // What setPref sends, for an account that says `prefs`.
    static QJsonObject prefChange(const QString& key, const QJsonValue& value, const QJsonObject& prefs);
    // Several choices at once, sent as they are.
    void setPrefs(QObject* ctx, const QJsonObject& body, const Callback& then = {});

    const People& people() const { return m_people; }
    // Asks for the whole list again. The line keeps it current; this is for after a change made here.
    void refreshPeople();
    // `reply`: what the service said to the answer. An invite it did not get to stays.
    void inviteAnswered(const QString& inviteId, const Reply& reply);

    // A call to the service. `path` starts with a slash. The answer never comes once `ctx` is gone.
    void call(QObject* ctx, const QByteArray& verb, const QString& path, const QJsonObject& body, const Callback& then) override;
    void send(QObject* ctx, const QByteArray& verb, const QString& path, const QByteArray& type, const QByteArray& body, const Callback& then);
    // Reads something that is kept as it came: the bytes are handed on and not taken apart. `bytes` is empty unless it worked.
    void fetch(QObject* ctx, const QString& path, const std::function<void(const Reply& reply, const QByteArray& bytes)>& then);
    // A message on the live line that wants an answer. Fails at once when the line is down.
    void ask(QObject* ctx, QJsonObject message, const Callback& then = {});

    // Messages with friends. It is there without a window too, so what comes during a game is kept.
    Chat& chat() { return *m_chat; }

    // The account's profile as Mojang signs it now; empty when Mojang does not answer.
    void signedProfile(QObject* ctx, std::function<void(const QJsonObject& profile)> then);

    // Accounts on or off, as the person chose. Off signs this launcher out.
    void setEnabled(bool enabled);
    // Tries now instead of at the next turn.
    void retry();
    // The classic window took the new one's place: the line opens again as one without messages.
    void windowChanged();
    // Ends every other sign-in of this account: other PCs and browsers.
    void signOutOthers(QObject* ctx, const Callback& then);

    // What the person is doing, for friends. Playing beats everything else.
    void startedPlaying(const QString& instanceId, const Game& game);
    void stoppedPlaying(const QString& instanceId);
    // The public server the game is on, empty for none. Friends hear of it only with "Friends can follow me to servers" on.
    void onServer(const QString& instanceId, const QString& address);
    // Nobody has touched the launcher for a while, and no game runs.
    bool away() const { return m_idle; }
    Game playing() const { return m_playing.isEmpty() ? Game() : m_playing.constLast().second; }
    QString playingInstance() const { return m_playing.isEmpty() ? QString() : m_playing.constLast().first; }
    // The "show friends what I play" switch moved.
    void sharingChanged()
    {
        m_sharingMoved = true;
        sayState();
    }

    AccountStore& box() override { return m_box; }
    // What was said on the line is handed to the system now: the program is about to end.
    void flushLine();

   signals:
    // stateChanged, meChanged and settledChanged are the account's own (see Account).
    // `list`: people came or went, not only what they do.
    void peopleChanged(bool list);
    void lineChanged();
    void socialChanged();
    // That account is not on this PC any more, and nothing here speaks for it.
    void accountDropped(const QString& id);
    // It would not open, or closed before it was up.
    void lineFailed();
    // What friends see of the person may be another thing now.
    void shownChanged();
    // "Show friends what I play" was switched, and the service has been told.
    void sharingSaid();
    // The account was deleted somewhere else. It is switched off here and not made again by itself.
    void accountGone();
    // Every message of the line, after the people list took it in.
    void heard(const QJsonObject& message);
    // The first time this Minecraft account has been to Portal.
    void welcomed();

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    explicit Service(QObject* parent);

    struct Waiting {
        QPointer<QObject> ctx;
        bool hasCtx = false;
        Callback then;
        qint64 asked = 0;

        void answer(const Reply& reply) const
        {
            if (then && (!hasCtx || !ctx.isNull()))
                then(reply);
        }
    };

    void follow();
    void signIn();
    void askForCertificate(const QString& minecraftToken);
    void askForProfile(const QJsonObject& certificate);
    void askForChallenge(const QJsonObject& certificate, const QJsonObject& profile);
    void finishSignIn(const QJsonObject& answer, const QJsonObject& profile, const QString& challenge);
    void signedInNow(const QJsonObject& signedProfile = {});
    void fail(const QString& problem, bool again = true);
    void askWhoElse();
    void tooOld();
    int held(int pause) const;
    void moreRequests(const QJsonValue& before, int page = 0);
    void setState(State state, const QString& problem = {});
    void forget();
    // Somebody signed out of their Minecraft account on this PC, so nothing here speaks for them any more.
    void accountLeft(const QString& profileId);
    // Sign-ins of accounts that are not on this PC any more, from before signing out ended them.
    void dropStrangers();
    // Has the service forget a sign-in that is not used here again.
    void endSession(const QString& token);
    void checkIn(const QJsonObject& signedProfile = {});
    void sendCheckIn(const QJsonObject& signedProfile, const QString& today);

    void openLine();
    void dropLine();
    void lineLost();
    void lineMessage(const QString& text);
    // What friends see changed. Said a moment later, once: a game that starts and fails at once, or a moment away and
    // back, tells every friend nothing. `always` says it now, as it is (a new line).
    void sayState(bool always = false);
    void tellState(bool always);

    void answered(QNetworkReply* reply, const Waiting& asked, const QString& token);

    // Where the messages of an account are kept. The file is only made once Portal has messages.
    static QString messagesOf(const QString& profileId);
    void chatHeard(const QString& kind, const QJsonObject& message);
    void nameTalks();
    void hideBlocked();

    AccountStore m_box;
    Chat* m_chat = nullptr;
    State m_state = State::Off;
    QString m_problem;
    bool m_accountStale = false;
    bool m_outdated = false;
    qint64 m_slowUntil = 0;
    QString m_id;
    QString m_name;
    QString m_token;
    QJsonObject m_me;
    People m_people;
    // Each sign-in and each account has a number; an answer for an older one is dropped.
    int m_round = 0;
    int m_settledRound = -1;
    bool m_revsKnown = false;
    QJsonObject m_revs;
    void settle(bool known, const QJsonObject& revs);
    // GET /me is asked once at a time; whoever asks meanwhile gets a fresh answer after it.
    int m_meRound = -1;
    bool m_meAgain = false;
    QList<Callback> m_meThen;
    bool m_signingIn = false;
    int m_failures = 0;
    // Whose failures m_failures counts, and the time before which nothing is tried again for them: an account that
    // drops out of view for a moment and comes back (while Minecraft renews it) is still the same account that failed.
    QString m_failuresOf;
    qint64 m_notBefore = 0;
    QTimer m_again;
    QTimer m_sayLater;
    // The switch moved, and what it says now was not told to the service yet.
    bool m_sharingMoved = false;

    QWebSocket* m_line = nullptr;
    bool m_lineReady = false;
    bool m_keepsWorlds = false;
    bool m_looksAfterPacks = false;
    bool m_tellsRooms = false;
    int m_lineFailures = 0;
    // Times in a row this PC was the one put off the line for another PC of the same account, and since when
    // the line has been up. The way back grows with it, so many PCs of one account do not push each other out for ever.
    int m_pushedOut = 0;
    QElapsedTimer m_lineSince;
    QElapsedTimer m_lineHeard;
    // This PC's clock when it was last compared with the service's, and the time since; 0 when the service did not say.
    void compareClocks(const QJsonObject& said);
    qint64 m_clockThen = 0;
    QElapsedTimer m_clockSince;
    QTimer m_lineAgain;
    QTimer m_beat;
    // Ends the wait for answers on the line that never came.
    QTimer m_answerBy;
    // The next step waits for Minecraft's own sign-in; the moment that moves, so does this.
    bool m_onMinecraft = false;
    QString m_downForAll;
    qint64 m_askedWhoElse = 0;
    void lateAnswers();
    QHash<QString, Waiting> m_waiting;
    int m_ref = 0;

    QList<std::pair<QString, Game>> m_playing;
    QHash<QString, QString> m_servers;
    QElapsedTimer m_touched;
    bool m_idle = false;
    QJsonObject m_said;
};

}  // namespace PortalAccount
