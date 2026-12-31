// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - settings sync
 *
 *  The value types the sync engine hands to the launcher: what an instance
 *  is, what a plan would change, what was skipped and why, and what history
 *  remembers. Nothing in here touches the disk.
 */
#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QFlags>
#include <QHash>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>

namespace Sync {

enum class Category {
    None = 0,
    Controls = 1 << 0,  // keybinds, mouse, toggles
    Video = 1 << 1,
    Audio = 1 << 2,
    Accessibility = 1 << 3,  // and language
    Chat = 1 << 4,           // and multiplayer
    Skin = 1 << 5,           // skin layers and main hand
    ResourcePacks = 1 << 6,  // which packs are on, and their order
    ModSettings = 1 << 7,    // OptiFine, Iris, Sodium
    ServerList = 1 << 8,     // servers.dat, as a whole file
};
Q_DECLARE_FLAGS(Categories, Category)
Q_DECLARE_OPERATORS_FOR_FLAGS(Categories)

inline Categories allCategories()
{
    return Categories::fromInt(0x1ff);
}

enum class ConflictPolicy {
    LastPlayedWins,  // whoever exited the game most recently has the say
    FixedSource,     // one chosen instance is copied to all the others
};

/** An instance as the launcher describes it. The engine never looks instances up itself. */
struct Participant {
    QString id;
    QString name;
    QString gameDir;
    QString minecraftVersion;
};

/** The launcher keeps this in its own settings and hands it over. */
struct Config {
    Categories enabled = allCategories();
    ConflictPolicy policy = ConflictPolicy::LastPlayedWins;
    QString fixedSourceId;                       // only read under FixedSource
    QSet<QString> optedOut;                      // instance ids that take no part at all
    QHash<QString, Categories> categoryOptOuts;  // instance id -> categories that instance sits out
    Categories heldBack;                         // still collected, but left out of every plan
    int historyLimit = 20;                       // applies kept for undo, never less than one; older backups are deleted

    /** What an instance really takes part in: the global switches minus its own opt-outs. */
    Categories categoriesFor(const QString& instanceId) const { return enabled & ~categoryOptOuts.value(instanceId); }
};

enum class Outcome {
    Ok,
    NotStartedYet,  // no options.txt yet, the game has never run
    OptedOut,
    FixedSourceOnly,  // the policy leaves this instance out of this step
    Conflict,         // files changed under us; plan again, or force the undo
    Failed,           // see the error text
};

/** One value that changes. For servers.dat the key is empty and from/to are content hashes. */
struct Change {
    QString file;  // relative to the game dir, forward slashes
    QString key;
    Category category = Category::None;
    QString from;
    QString to;
    int additions = 0;  // whole-file items only: entries the merge would add

    bool operator==(const Change&) const = default;
};

enum class SkipReason {
    KeyNotInTarget,    // the instance's file has no such key
    FileNotInTarget,   // the instance has no such file at all
    ShapeMismatch,     // the two values are written in different ways
    PackNotInstalled,  // resource pack missing from this instance
    ShaderPackNotInstalled,
    FileUnparseable,
    OutOfRange,   // the instance's game would throw the value away, or has done so
    NoMergeHook,  // server list, and the launcher gave us no merger
    StoreNewer,   // harvest only: the shared value was set after this instance was played
    NoBaseline,   // harvest only: first time we see this instance, so its values are not "changes"
};

struct Skip {
    QString file;
    QString key;
    Category category = Category::None;
    SkipReason reason = SkipReason::KeyNotInTarget;
    QString storeValue;
    QString currentValue;
    QString detail;  // one sentence for the UI
};

struct Plan {
    Outcome outcome = Outcome::Ok;
    QString error;
    Participant instance;
    QList<Change> changes;
    QList<Skip> skipped;
    /** SHA-1 of every file the plan touches, as it was when the plan was made. */
    QMap<QString, QByteArray> fileHashes;

    bool isEmpty() const { return changes.isEmpty(); }
};

struct BackedUpFile {
    QString file;
    bool existedBefore = true;
    QByteArray hashAfter;  // lets undo notice that the game has rewritten the file since
};

struct HistoryEntry {
    QString id;
    QDateTime when;
    Participant instance;
    QString backupDir;
    QList<Change> changes;
    QList<BackedUpFile> files;
    bool undone = false;
};

struct HarvestResult {
    Outcome outcome = Outcome::Ok;
    QString error;
    QList<Change> stored;   // from = the previous shared value, empty when the key was new
    QList<Skip> notStored;  // StoreNewer, OutOfRange and NoBaseline
};

struct ApplyResult {
    Outcome outcome = Outcome::Ok;
    QString error;
    QString historyId;  // empty when nothing had to change
    QString backupDir;
    QList<Change> applied;
    QList<Skip> skipped;
};

/** What the pre-launch step did: it first catches up on changes nobody harvested. */
struct LaunchStepResult {
    HarvestResult harvest;
    ApplyResult apply;
};

struct UndoResult {
    Outcome outcome = Outcome::Ok;
    QString error;
    QStringList restoredFiles;
    QList<Change> undone;  // the changes that were taken back
    QList<Change> kept;    // changed again since, so they stay as they are now
};

/** A shared value with its provenance. */
struct StoredValue {
    QString value;
    QString sourceId;
    QString sourceName;
    QString sourceVersion;
    QDateTime updatedAt;
};

/** A shared value on its way to or from the other PCs of the player's account. */
struct SharedValue {
    QString file;
    QString key;
    StoredValue value;
};

/** Stands where an instance's id does for what another PC of the account set. No folder can be called that. */
inline const QString AccountSource = QStringLiteral("/account");

/**
 * The launcher's servers.dat helper, seen from here. servers.dat is NBT and
 * every entry carries an icon, so the engine never reads it: it only moves the
 * file around and asks this for what it needs to know.
 */
class WholeFileMerger {
   public:
    virtual ~WholeFileMerger() = default;
    /** What of an instance's file other instances may have. Nothing when that cannot be told; the shared copy stays as it is then. */
    virtual std::optional<QByteArray> toShare(const QByteArray& file) { return file; }

    /** How many entries of `from` are missing in `into`. 0 means a merge would do
     *  nothing, -1 means `from` could not be read, -2 that `into` could not. `into` may not exist. */
    virtual int missingCount(const QString& from, const QString& into) = 0;

    /** Whether the file is what it should be. One that is not is never taken for a change. */
    virtual bool readable(const QString& /*path*/) { return true; }

    /** Add what is missing. `into` is already backed up when this is called. */
    virtual bool merge(const QString& from, const QString& into, QString* error) = 0;
};

}  // namespace Sync
