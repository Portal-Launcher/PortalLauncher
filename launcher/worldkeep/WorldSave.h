// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>
#include <expected>
#include <functional>
#include <memory>
#include <optional>

// A world several people keep going, as it is between two evenings.
//
// A save is a complete folder of the world at rest that is never changed again. It comes with a list of its files and
// the SHA-256 of every piece of them; the SHA-256 of that list is its mark, and two saves are the same when their marks
// are. What did not change since the save before is a second name of the same file, so an evening costs what it changed.
//
// Nothing here connects to anything or decides whose turn it is. All of it is for a worker thread.
namespace WorldKeep {

inline constexpr qint64 kPiece = 256 * 1024;
inline constexpr int kMark = 32;

struct SavedFile {
    QString path;  // "region/r.0.0.mca"
    qint64 size = 0;
    qint64 modified = 0;  // ms; the game goes by it in places
    QList<QByteArray> pieces;

    bool operator==(const SavedFile& other) const = default;
};

struct SaveList {
    QString world;  // the id it has at the service
    int number = 0;
    QByteArray before;  // the mark of the save it was made from, empty for the first
    int dataVersion = 0;
    QByteArray game;  // what the world needs, written and read by whoever starts it
    QList<SavedFile> files;  // by path

    qint64 bytes() const;
    bool operator==(const SaveList& other) const = default;
};

// The same list always gives the same bytes.
QByteArray writeList(const SaveList& list);
QByteArray markOf(QByteArrayView listBytes);
// Written on somebody else's PC, perhaps by something that is no launcher: taken whole or not at all.
std::expected<SaveList, QString> readList(QByteArrayView bytes);

// Limits of a list from somebody else, and of what is made here, so that the two never disagree.
inline constexpr int kMostFiles = 200'000;
inline constexpr qint64 kMostBytes = 64LL * 1024 * 1024 * 1024;
inline constexpr qsizetype kLongestList = 48 * 1024 * 1024;
inline constexpr qsizetype kLongestPath = 220;
// Whether a file goes along: a plain path, and nothing that could be started as a program. What doesn't stays on the PC
// it is on.
bool travels(const QString& path);

// Hears how many bytes are done of how many; asked to stop, the work ends with an empty problem.
struct Watch {
    const std::atomic_bool* stop = nullptr;
    std::function<void(qint64 done, qint64 total)> told;
    // Of this piece of work alone, when it can be called off by itself.
    std::shared_ptr<const std::atomic_bool> off = nullptr;
    bool stopped() const { return (stop && stop->load(std::memory_order_relaxed)) || (off && off->load(std::memory_order_relaxed)); }
    void say(qint64 done, qint64 total) const
    {
        if (told)
            told(done, total);
    }
};

// A save on this PC.
struct Kept {
    QString folder;  // holds "world" and "list"
    SaveList list;
    QByteArray mark;

    QString world() const { return folder + QStringLiteral("/world"); }
};
// Reads the list of a save; its files are looked at by verify().
std::expected<Kept, QString> openSave(const QString& folder);
// All of them in this folder, newest first. What was never finished is not one.
// `closed` gets the numbers of those whose list can't be read right now, by their names. A virus scanner can hold it for a
// moment, so whoever removes something or takes an older one has to look at that.
QList<Kept> savesIn(const QString& saves, QList<int>* closed = nullptr);
// Reads every piece back from the drive. Empty when it is all there, else what is wrong.
QString verify(const Kept& save, const Watch& watch = {});

struct Made {
    Kept save;
    // Something about it is not right, in words. It is kept all the same, and nobody else should get it unasked.
    QStringList damage;
    // What stays on this PC, from the world folder.
    QStringList stays;
    // What had to be written, the rest was there already.
    qint64 fresh = 0;
};
// Makes a save of a world nobody has open. `about` says all but the files, also which save it follows on. `like` is the
// nearest one on this PC: what is the same in it is not written again, and what was in it must still be there. With `thorough` every chunk that
// changed is unpacked, for a game that did not end by itself.
std::expected<Made, QString> makeSave(const QString& world, const QString& saves, SaveList about, const std::optional<Kept>& like, bool thorough, const Watch& watch = {});

// What is wrong with a world, in words. `before` is the save it came from: what was in it cannot simply be gone. `only`
// are the files that changed; nothing means all.
QStringList damageOf(const QString& world, const std::optional<Kept>& before, const std::optional<QStringList>& only, bool thorough, const Watch& watch = {});

// ---- a world of the player's own that was made from a save

// Lies in the world's own folder and says which save it was made from, so that another world of the same name isn't taken
// for it. It never travels.
struct OwnNote {
    QString world;
    int number = 0;
    QByteArray mark;
    QString asked;      // a word of whoever asked for it, to know it again after a power cut
    qint64 at = 0;      // when the save was played last, in ms
    QStringList files;  // what a game never takes away: land, players and the level itself
};
// When the level was last written in it, 0 when that isn't known.
qint64 playedAt(const Kept& save);
bool writeOwnNote(const QString& folder, const Kept& save, const QString& asked);
std::optional<OwnNote> readOwnNote(const QString& folder);
// It was made from exactly this save, nothing that has to be there is missing, and all of it can be read. What was built in
// it since doesn't matter.
bool isWholeOwn(const QString& folder, const QString& world, const QByteArray& mark, const Watch& watch = {});

// ---- a save that comes from another PC, in pieces

// Which pieces are not on this PC yet, each once.
QList<QByteArray> missingPieces(const SaveList& list, const QList<Kept>& have, const QString& incoming);
// One that arrived. False when it is not what it says it is, or cannot be kept.
bool keepPiece(const QString& incoming, const QByteArray& hash, QByteArrayView bytes);
// Hands out a piece of a save that is here; empty when there is none.
class PieceSource {
   public:
    explicit PieceSource(const QList<Kept>& saves);
    bool has(const QByteArray& hash) const { return m_at.contains(hash); }
    QByteArray read(const QByteArray& hash) const;

   private:
    struct At {
        QString path;
        qint64 offset = 0;
        qint64 size = 0;
    };
    QHash<QByteArray, At> m_at;
};
// Puts it together beside the others, reads it back and only then gives it its name. The others are not touched.
std::expected<Kept, QString> putTogether(const QByteArray& listBytes, const QList<Kept>& have, const QString& incoming, const QString& saves, const Watch& watch = {});

// ---- the folder the game plays in

// Makes a folder exactly what the save is. What stays on this PC is left in it. With `trust`, a file with the size and
// the time the save says is taken for unchanged.
QString bringTo(const Kept& save, const QString& played, bool trust, const Watch& watch = {});

// Whether nothing was changed in a folder since that save was made of it, by the names, sizes and dates.
bool isExactly(const Kept& save, const QString& played);

// Removes a folder with everything in it. A link in it is removed, never followed.
bool removeFolder(const QString& folder);
// On the drive, not only on its way there.
bool flushFile(const QString& path);
// Takes away what a power cut left half done.
void removeUnfinished(const QString& saves);

}  // namespace WorldKeep
