// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

#include "GoogleDrive.h"
#include "worldkeep/Vault.h"
#include "worldkeep/WorldSave.h"

namespace PortalAccount {

// Puts the newest save of a shared world into this player's own Google Drive, so friends can play on while this PC is
// off, and fetches one from a friend's Drive the same way. What lies there is described in worldkeep/Vault.h.
//
// What it keeps to, whatever breaks off in between:
// - Portal's service hears of a save only when all of it lies there, Google's own sums agree, and the cover could be read
//   the way a friend will read it.
// - What is written down here before anything goes up says what goes up, so a cut costs one part and not the evening.
// - A file is deleted only by the PC that put it there, and only when no save this PC offers needs it any more. Another
//   PC of the same player, or somebody else on the same Google account, has files of its own.
// - What lies there of a world that ended stays whole until its day, with all that is needed to put it together again.
//   Fetching it needs no sign-in, so it also works after the Drive was disconnected. Deleting it does.
// - Its day is Google's to say, never this PC's clock. While the player wants the world back it has none.
// - A file counts as gone only when Google says so to the sign-in and to the link. Everything else is asked again.
class Shelf : public QObject {
    Q_OBJECT

   public:
    explicit Shelf(GoogleDrive* drive, QObject* parent = nullptr);
    ~Shelf() override;
    void stop();

    // For the player who is signed in: a folder for notes, and what this PC is called. Empty for nobody.
    void open(const QString& notes, const QString& device);
    // What was here when Portal closed is known.
    bool ready() const { return m_ready; }

    // ---- the key of a world
    QByteArray key(const QString& world) const;
    void setKey(const QString& world, const QByteArray& key);
    enum class Found { Yes, No, Later };
    // In this player's own Drive, where another PC of theirs may have put it.
    void lookForKey(const QString& world, const QByteArray& print, const std::function<void(Found)>& then);

    // ---- putting one up
    struct Job {
        QString world;
        QString name;
        WorldKeep::Kept save;
        // Everybody who may carry it on. When somebody who was among them isn't any more, the cover moves to another
        // place, and the one they may know of goes.
        QStringList people;
    };
    // The newest save, said as often as wanted.
    void put(const Job& job);
    // It lies there, and nobody knows of it who shouldn't.
    bool holds(const QString& world, const QByteArray& mark, const QStringList& people) const;
    // For the service. Empty when it doesn't lie there.
    QString placeOf(const QString& world, const QByteArray& mark) const;
    // The service was told where this one lies.
    bool knows(const QString& world, const QByteArray& mark) const;
    // One of this save lies there, whoever may know of it.
    bool covers(const QString& world, const QByteArray& mark) const;
    // The service has the place, so what came before isn't needed any more.
    void told(const QString& world, const QByteArray& mark);
    // What is known of a world that nobody can be asked about later.
    struct About {
        QString name;
        QJsonObject game;
        QString instance;
    };
    // This player isn't in the world any more, or it ended: what lies there goes at that time. Until then it stays whole.
    // 0 is the player saying now, and it goes at once from the account that is connected. Any other time is a day, and that
    // it has come is only believed when Google says so, also when it is over already on this PC's clock.
    void leave(const QString& world, qint64 when, const About& about = {});
    // They are in it after all, so none of it goes.
    void stay(const QString& world);
    // The player wants a world back: into which instance, and a word that tells this time from every other.
    struct Wish {
        QString instance;
        QString asked;
        bool isEmpty() const { return asked.isEmpty(); }
        bool operator==(const Wish& other) const = default;
    };
    // Written down until it is taken back with an empty one, and until then nothing of the world goes because of its day.
    // Taken back, it stays `atLeast` so long, so that they can think again. By Google's clock, like its day.
    void want(const QString& world, const Wish& wish, qint64 atLeast = 0);
    // It is wanted back, and lies in the Google Drive of an account that isn't connected as well.
    bool wantedElsewhere(const QString& world) const;
    // For a worker: whether any note of a world on the drive says that it is wanted. Another Portal can have written that
    // down since this one read them. One that can't be read may say so.
    std::function<bool(const QString& world)> askNotes() const;
    // What still lies in a Google Drive of a world that ended, with what it takes to get it back.
    struct Lying {
        struct Save {
            int number = 0;
            QByteArray mark;
            QString place;
            bool connected = false;  // it lies in the account that is connected
            qint64 at = 0;           // when it was played last, 0 when nobody wrote that down
            bool operator==(const Save& other) const = default;
        };
        QString world;
        About about;
        qint64 until = 0;
        qint64 bytes = 0;
        QString address;         // of the Google account it lies in
        bool connected = false;  // that one is connected, so it can be deleted now
        QList<Save> saves;       // the newest first
        Wish wish;
        int newest = 0;          // the number of the newest there ever was, also when that one is gone
        // The world of the player's own that was made of it last: from which save, and when that was played last.
        QString own;
        int ownNumber = 0;
        qint64 ownAt = 0;
    };
    QList<Lying> lying() const;
    // Of one, also when it is shared again but still wanted back. Nothing in it when there is none.
    Lying lyingOf(const QString& world) const;
    // Those that are wanted back.
    QList<Lying> wanted() const;
    // A save of this world is one of the player's own worlds now, in this folder. `at`: when it was played last.
    void isOwn(const QString& world, const QString& folder, int number, const QByteArray& mark, qint64 at);
    // Everything whole that lies in the connected account from this PC, for whoever is about to delete it.
    struct Held {
        QString world;
        About about;
        bool ended = false;
        int number = 0;  // of the newest there
        QByteArray mark;
        qint64 bytes = 0;
        QString own;         // the world of the player's own that was made from it, or from a later one
        QByteArray ownMark;  // and from which save
        bool operator==(const Held& other) const { return world == other.world && ended == other.ended && mark == other.mark; }
    };
    QList<Held> held() const;
    // Everything of this PC's, now. `then` hears whether all of it is gone.
    void clear(const std::function<void(bool)>& then);
    // Try again now, whatever it was waiting for.
    void again();

    enum class Is { Nothing, Waiting, Going, Full, Refused };
    struct Status {
        Is is = Is::Nothing;
        double progress = -1;
        qint64 secondsLeft = -1;
        qint64 missing = 0;  // when full: how much room would do
        bool failing = false;  // it was tried, and something was in the way
        bool operator==(const Status& other) const = default;
    };
    Status status(const QString& world) const;
    // How much of this world lies there from this PC.
    qint64 bytes(const QString& world) const;
    QStringList worlds() const;
    bool working() const;

    // ---- fetching one
    struct Fetch {
        QString world;
        int number = 0;
        QByteArray mark;
        QStringList places;
        QList<WorldKeep::Kept> have;
        QString incoming;
        // It is this player's own copy. Only then it is said apart what is gone, what is broken and what isn't handed out.
        bool mine = false;
        // It lies in the account that is connected, so it is read with the sign-in first.
        bool own = false;
    };
    void get(const Fetch& fetch);
    void stopGetting(const QString& world);
    bool getting(const QString& world) const { return m_gets.contains(world); }

    enum class Miss {
        Later,
        Lost,
        NoRoom,
        NotKept,
        // Of one's own copy only. Gone: Google says to the sign-in as well that there is no such file.
        Gone,
        Shut,    // not by its link, and the account isn't connected: it can be there all the same
        Broken,  // what came isn't what was put there
        Refused,  // Google answers, and doesn't hand it out
    };

    // Somebody plays on this PC: the game comes first.
    void setGently(bool on) { m_gently = on; }

   signals:
    void changed(const QString& world);
    // All of it lies there now: placeOf() is for the service.
    void placed(const QString& world, const QByteArray& mark);
    void moved(const QString& world, qint64 done, qint64 total);
    // Every piece is here. `list` is for putTogether().
    void got(const QString& world, const QByteArray& mark, const QByteArray& list);
    // It couldn't be fetched. Lost: from none of the places it ever will be.
    void missed(const QString& world, const QByteArray& mark, PortalAccount::Shelf::Miss why, qint64 room);

   private:
    using Answer = GoogleDrive::Answer;
    using Trouble = GoogleDrive::Trouble;
    struct Going {
        WorldKeep::Pack pack;
        QString session;
        QByteArray sum;
    };
    struct Covered {
        QByteArray mark;
        int number = 0;
        QString id;
        QString resource;
        QStringList packs;
        QStringList people;
        bool told = false;
        bool gone = false;  // of a world that ended: Google says that it, or something it needs, isn't there any more
        qint64 at = 0;      // when it was played last
    };
    struct Trash {
        QString id;
        qint64 after = 0;
    };
    // What this PC has in one Google account of one world. Written down before each step.
    struct Book {
        QString account;
        QString address;
        About about;
        // Of a world that ended: since when, and when it goes. 0 while it goes on. `sure`: both are by Google's clock and not
        // by this PC's, which can be wrong. Before that nothing goes.
        qint64 since = 0;
        qint64 ends = 0;
        bool sure = false;
        // It was wanted back until just now: so long it stays at least, counted from when Google is asked for the time next.
        qint64 atLeast = 0;
        // The world of the player's own that was made from this save.
        QString own;
        int ownNumber = 0;
        QByteArray ownMark;
        qint64 ownAt = 0;
        Wish wish;
        // Every wish this Portal had to do with. One it finds in the note beside these is another Portal's, and stays there.
        QStringList known;
        QList<Wish> others;
        QList<WorldKeep::Pack> packs;  // the newest first
        QList<Going> going;
        QList<Covered> covers;         // the newest first
        QList<Trash> trash;
        QString keyFile;
        QJsonObject json() const;
        static Book read(const QJsonObject& json);
        // The newest that isn't known to be gone.
        const Covered* there() const
        {
            for (const Covered& one : covers) {
                if (!one.gone)
                    return &one;
            }
            return nullptr;
        }
        bool bare() const { return packs.isEmpty() && covers.isEmpty() && keyFile.isEmpty(); }
        // Something here still needs that file.
        bool uses(const QString& id) const;
        bool empty() const { return packs.isEmpty() && going.isEmpty() && covers.isEmpty() && trash.isEmpty() && keyFile.isEmpty(); }
    };
    struct World {
        QByteArray key;
        // One for each Google account it was ever put into from here.
        QHash<QString, Book> books;
        std::optional<Job> job;
        Is is = Is::Nothing;
        qint64 missing = 0;
        qint64 notBefore = 0;
        int failures = 0;
        bool left = false;
        // Google was asked what is still there of it, since Portal runs or another account is connected.
        bool looked = false;
    };
    // What goes up now, one after the other.
    struct Sending {
        QString location;
        QByteArray sum;
        qint64 size = 0;
        qint64 at = 0;
        bool counts = false;  // it is part of what the progress is about
        std::function<QByteArray(qint64, qint64)> read;  // on the worker
        std::function<void(const QString& id)> then;
        std::function<void(const QString& location)> began;
    };
    struct Run {
        explicit Run(QObject* parent) : ctx(new QObject(parent)) {}
        // Portal can close before this one was let go of, and then what it hangs on is gone already.
        ~Run() { delete ctx.data(); }
        Run(const Run&) = delete;
        Run& operator=(const Run&) = delete;
        QPointer<QObject> ctx;
        QString world;
        Job job;
        bool moveOnly = false;
        std::shared_ptr<Sending> sending;
        qint64 done = 0;
        qint64 total = 0;
        qint64 before = 0;
        QElapsedTimer since;
    };
    struct Get {
        explicit Get(QObject* parent) : ctx(new QObject(parent)) {}
        // It can go while something in there is still running.
        ~Get()
        {
            if (ctx)
                ctx->deleteLater();
        }
        Get(const Get&) = delete;
        Get& operator=(const Get&) = delete;
        QPointer<QObject> ctx;
        // Another one whenever it begins with another place, so an answer from the one before is known as that.
        int round = 0;
        Fetch fetch;
        qsizetype place = 0;
        bool bySignIn = false;  // this place is being read with the player's own sign-in
        bool later = false;
        bool broken = false;
        bool refused = false;
        bool onlyGone = true;   // nothing else was ever said
        std::shared_ptr<const WorldKeep::Cover> cover;
        QList<WorldKeep::Stretch> ahead;
        int flying = 0;
        qint64 done = 0;
        qint64 total = 0;
    };

    template <typename Work, typename Then>
    void work(QObject* ctx, Work job, Then then);
    void broke(QObject* ctx);
    World& of(const QString& world) { return m_worlds[world]; }
    Book& book(const QString& world);
    const Book* bookNow(const QString& world) const;
    void load(int round);
    void write(const QString& world);
    void write(const QString& world, const QString& account);
    static void throwAway(Book& book);
    Lying lie(const QString& id, const World& world) const;
    void askDay(const QString& world);
    void settleDay(const QString& world, qint64 said);
    QString noteOf(const QString& world, const QString& account) const;
    // Which of these Google really has no more. Each is its ID and what else its link takes.
    void whichAreGone(QList<std::pair<QString, QString>> files, QStringList gone, const std::function<void(const QStringList&)>& then);
    void noteGone(const QString& world, const std::function<bool(const Covered&)>& which);
    void forgetWorld(const QString& world);
    void next();
    void soon(qint64 wait = 0);
    void finish(Is is, qint64 again, qint64 missing = 0);
    void failed(const Answer& answer);
    void findFolder();
    void lookThere();
    void plan();
    void nextPack();
    void sendKey();
    void sendCover();
    void send(const QString& name, const QJsonObject& properties, const std::shared_ptr<Sending>& what);
    void sendPart();
    void sent(const Answer& answer);
    void sweep(const QString& world);
    void checkClear();
    QJsonObject properties(const QString& kind) const;
    std::shared_ptr<Get> current(const QString& world, int round) const;
    void nextPlace(const QString& world);
    // For now, gone, here and of no use, or not handed out.
    enum class Fail { Later, Gone, Broken, Refused };
    void placeFailed(const QString& world, Fail why);
    void readFrom(const std::shared_ptr<Get>& get, const QString& id, const QString& resource, qint64 from, qint64 length, qint64 most, const GoogleDrive::Then& then);
    void fetchMore(const QString& world);

    GoogleDrive* m_drive;
    QThreadPool m_pool;
    std::shared_ptr<std::atomic_bool> m_stop;
    QString m_notes;
    QString m_device;
    bool m_ready = false;
    int m_round = 0;
    int m_loads = 0;
    int m_getRound = 0;
    bool m_gently = false;
    QHash<QString, World> m_worlds;
    QString m_folder;       // looked up once for each account
    QString m_folderOf;
    std::unique_ptr<Run> m_run;
    QHash<QString, std::shared_ptr<Get>> m_gets;
    QHash<QString, int> m_refused;
    QTimer m_again;
    std::function<void(bool)> m_cleared;
    QString m_clearOf;  // the account that is about
};

}  // namespace PortalAccount
