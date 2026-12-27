// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

#include <functional>
#include <optional>

// One change of a whole pack: mods, settings, resource packs, and the loader or the Minecraft version when it says so.
// All of it goes in, or none.
//
// UpdateSwap puts files in place one mod at a time, each right in itself. Here the files belong together. They are gathered
// and checked in a folder of the instance's own, `.portal-updates/change-<when>`, while the pack stays as it is:
//
//   change.json  what the change is, and how far it got
//   new/...      the files that come in, under the names they will have in the instance
//   kept/...     the old files, once the change is in: what undo puts back
//
// Then FolderSwap exchanges them. It is what makes this whole: a start that finds a swap cut off puts the old files back,
// one that finds it done finishes it, and InstanceReady keeps every game from starting before that. A change that was put
// back is still ready, and can be put in again.
//
// Works on files only and takes as long as it takes: for a worker thread. PackChangeTask is what the rest of Portal calls.
namespace Updates {

class PackChange {
   public:
    // Where the files of an instance are. A path in a change is the same on every PC: "mods/a.jar", "config/b.toml",
    // "options.txt" in the game folder, "mmc-pack.json" and "patches/c.json" beside it.
    struct Grounds {
        QString root;       // the instance folder, absolute
        QString game;       // the game folder's name in it
        QString dataPacks;  // the data packs folder, seen from `root`; empty when it is not in the instance
        static Grounds of(const QString& instanceRoot, const QString& gameRoot, const QString& dataPacksDir = {});
    };

    struct Incoming {
        QString path;
        // The finished file, which stays where it is. Empty: the file at `path` goes.
        QString source;
        // What `source` has to be, as sumOf() gives it. Empty: whatever it is.
        QString sum;
        // What was at `path` when this was thought out, empty for no file. When something else is there now, nothing is
        // done. Not set: whatever is there now.
        std::optional<QString> was;
    };
    struct Want {
        QString title;
        // The caller's own notes, for History: names, versions, why.
        QJsonObject about;
        QList<Incoming> files;
        // For the settings of the instance, as InstanceReady::takeUpdate reads them, and what undo sets again.
        QJsonObject after;
        QJsonObject before;
    };

    struct File {
        QString path;
        QString from;  // empty: there was none
        QString to;    // empty: it goes
    };
    // A file of the player's that undo took the place of, and the name it has now.
    struct Kept {
        QString path;
        QString as;
    };

    enum class Trouble {
        None,
        Nothing,      // the instance is that way already
        Stopped,      // the caller did not want it any more
        NotOurs,      // `file` is no place a change may touch
        Changed,      // `file` is not what it was when the change was thought out
        Missing,      // the new `file` is not there, or not the right one
        InUse,        // `file` cannot be read, another program has it
        NoRoom,       // the drive `file` needs `needs` bytes and has `left`
        CannotWrite,  // nothing can be written into the instance
        NotLast,      // a newer change has to be undone first
        NotPlaced,    // the exchange did not work, `why` says it; everything is as it was
        HalfWay,      // and not everything could go back yet, `why` says it; the game does not start before it has
    };
    struct Answer {
        Trouble trouble = Trouble::None;
        QString id;
        QString file;
        QString why;
        qint64 needs = 0;
        qint64 left = 0;
        QList<Kept> kept;
        bool ok() const { return trouble == Trouble::None; }
    };

    QString id;
    QString dir;
    // preparing, ready, swapping, done, undone. One that was cut off and put back reads as ready.
    QString state;
    QString title;
    QJsonObject about;
    QJsonObject after;
    QJsonObject before;
    // The change this one takes back.
    QString undoOf;
    qint64 made = 0;
    qint64 ended = 0;
    QList<File> files;
    QList<Kept> kept;

    // Gathers and checks everything. The instance is only read. The answer names the change, which is then ready.
    static Answer prepare(const Grounds& grounds, const Want& want, const std::function<bool()>& stopped = {});
    // The change that takes `id` back, ready like any other. Only the newest one that is in can be undone.
    static Answer prepareUndo(const Grounds& grounds, const QString& id, const std::function<bool()>& stopped = {});
    // Puts a ready change in. The caller holds the folder (FolderSwap::claim), and no game runs or starts. Afterwards
    // InstanceReady::takeUpdate and FolderSwap::finish are due, as after every swap.
    static Answer putIn(const Grounds& grounds, const QString& id, const std::function<void(int done, int total)>& progress = {});
    // Not wanted after all. Only for one that is not in.
    static void drop(const QString& instanceRoot, const QString& id);

    // Every change there is a note of, newest first.
    static QList<PackChange> all(const QString& instanceRoot);
    static bool canUndo(const QList<PackChange>& all, const QString& id);

    // For InstanceReady: a swap went through, and `after` is what it left to say. When it was a change of this kind, its old
    // files are moved out of the swap's folder before that goes. False: not yet, ask again.
    static bool taken(const QString& instanceRoot, const QJsonObject& after);
    // Lets go of what was never finished, of ready changes nobody came back for, and of the oldest ones that are in.
    static void clean(const QString& instanceRoot);

    // What a file is, to compare it with: the SHA-1 of its bytes, and for mmc-pack.json the parts and versions it names,
    // since Portal writes notes of its own into it. Empty: no such file. Nothing: it is there and cannot be read.
    static std::optional<QString> sumOf(const QString& file, const QString& path);

    // How many changes can be undone.
    static constexpr int kUndoable = 5;
    // And how many ready ones: whoever stops between the two steps, again and again, fills no drive with them.
    static constexpr int kReady = 3;
    // For so many days one of them waits.
    static constexpr int kReadyDays = 14;

    // For the tests: the power goes out before the nth step from now, and stays out. -1 is never.
    static int s_stopBefore;
    // For the tests: every drive has this much room. -1: what it has.
    static qint64 s_room;

   private:
    QString newDir() const;
    QString keptDir() const;
    bool save() const;
    static std::optional<PackChange> read(const QString& instanceRoot, const QString& id, bool* leave = nullptr);
    static Answer gather(const Grounds& grounds, const Want& want, const QString& undoOf, const QList<Kept>& kept, const std::function<bool()>& stopped);
};

}  // namespace Updates
