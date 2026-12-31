// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>

#include <optional>

#include "crashfix/PlaySetup.h"

class BaseInstance;
class LaunchTask;

namespace Portal {

class Library;

// The mods of an instance as they were each time it was played well, some minutes in a
// world without a crash: the "last known good" sets. Every set is a small list plus hard
// links to the jars it names (they cost no room on the same drive, and they
// stay when a mod is updated or removed), so going back to a set can put the
// very files back. What else the game was played with (Java, memory, settings files)
// is noted with it. Kept in `backups/good-sets` inside the instance folder.
namespace GoodSets {

struct Mod {
    // What says two files are the same mod: the id the mod gives itself, or the file name when it has none.
    QString key;
    QString name;
    QString version;
    // The file name without ".disabled".
    QString file;
    bool enabled = true;
    // The launcher's metadata file for it, when it has one ("sodium.pw.toml").
    QString index;
    bool operator==(const Mod&) const = default;
};

struct Set {
    QString id;
    double when = 0;
    QString reason;
    QList<Mod> mods;
    // Seconds in a world the last time it was played, and the longest time. 0 for a set from an older Portal.
    int seconds = 0;
    int longest = 0;
    PlaySetup::Setup setup;
    int enabledCount() const;
};

// A set played this long in one go is not pushed out by one that was played shorter.
constexpr int kProvenSeconds = 10 * 60;

// One thing going back to a set would do. kind: "version" (swap the file), "on", "off".
struct Step {
    QString key;
    QString name;
    QString kind;
    QString from;
    QString to;
    // The file there now, and for a version step the one that comes back and whether it comes back switched on.
    QString file;
    QString thenFile;
    QString thenIndex;
    bool thenEnabled = true;
    bool operator==(const Step&) const = default;
};

QString keyOf(const QString& modId, const QString& file);
// The name of the metadata file for a slug. The launcher's slugs come with or without the ending,
// depending on whether they were read from the folder or made by a download.
QString indexName(const QString& slug);

// What going back to `then` would change, given what is there `now`. Mods added since are switched
// off, not deleted; mods removed since stay removed; pinned mods are left alone. A file is only
// swapped when the set still holds the one to put back (`kept`, by file name).
QList<Step> diff(const QList<Mod>& now, const Set& then, const QSet<QString>& pinnedKeys, const QSet<QString>& kept);

// The newest set saved before a moment; nothing when there is none.
std::optional<Set> lastBefore(const QList<Set>& newestFirst, double when);

QByteArray toJson(const Set& set);
std::optional<Set> fromJson(const QByteArray& json);

QString rootFor(const QString& instanceRoot);
QString storedFile(const QString& instanceRoot, const QString& setId, const QString& file);
QString storedIndex(const QString& instanceRoot, const QString& setId, const QString& index);
// The files a set still holds, by name.
QSet<QString> keptFiles(const QString& instanceRoot, const QString& setId);

// Every set of an instance, newest first. Reads the disk.
QList<Set> list(const QString& instanceRoot);
// Saves a set: the list, a hard link to every jar (a copy where links do not work) and the metadata
// files. When the newest set already has the same mods, it is brought up to date instead. Keeps the `keep` newest, see
// tooMany. With `gameRoot`, the settings files of the game that began at `launched` are read and the small ones kept.
// Slow; call it off the GUI thread.
bool capture(const QString& instanceRoot, const QString& modsDir, const QString& indexDir, Set set, int keep = 3, const QString& gameRoot = {}, double launched = 0);
// The ids of the sets that make room for the newest: short ones first, the oldest first. A newest one that was itself
// only played shortly gets a place of its own rather than taking a proven one's.
QStringList tooMany(const QList<Set>& newestFirst, int keep);
QString storedConfig(const QString& instanceRoot, const QString& setId);
// Puts one kept file back into a folder under `name`: a hard link, or a copy when that fails.
bool deploy(const QString& stored, const QString& target);

}  // namespace GoodSets

// Watches every instance of the library and saves a set whenever its game went well (see RunStage::kGoodWorldSeconds).
class GoodSetRecorder : public QObject {
    Q_OBJECT

   public:
    explicit GoodSetRecorder(Library* library, QObject* parent = nullptr);
    ~GoodSetRecorder() override;

    // The one the window made; null before there is a window.
    static GoodSetRecorder* current() { return s_current; }

    // What the folder model says is in the instance's mods folder now.
    static QList<GoodSets::Mod> modsOf(BaseInstance* instance);
    // What its settings say. The files are not read here, see PlaySetup::readFiles.
    static PlaySetup::Setup setupOf(BaseInstance* instance);

   signals:
    // A set was saved (or its time moved) for this instance.
    void captured(const QString& instanceId);

   private:
    void watchAll();
    void watch(BaseInstance* instance);
    void attach(BaseInstance* instance, LaunchTask* task);
    void save(BaseInstance* instance, double playedMs);

    static GoodSetRecorder* s_current;

    Library* m_library;
    QSet<BaseInstance*> m_watched;
    // When the game of an instance came up, in ms; 0 while it has not.
    QHash<BaseInstance*, double> m_upSince;
};

}  // namespace Portal
