// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

#include <optional>

// How the last games of a shared pack ran on this PC: how smoothly, how often the picture stood still and whether that
// was Java tidying its memory. The agent writes a line a second while the game runs. The next launch, or a report for a
// friend, adds that up and throws the lines away. The notes lie beside the instance and leave the PC only in a report,
// which shows them first. The averages of one game also go with its start while somebody helps make Portal better
// (PlayStats::stopped).
namespace PortalSocial {

struct Run {
    qint64 at = 0;  // when it began, ms since epoch
    // From a minute after the title screen on, so loading does not count. All 0 when nothing was measured.
    int measured = 0;      // seconds
    int fps = 0;           // frames a second, over all of them
    int lowFps = 0;        // in a typical second, all but one in a hundred frames were at least this quick
    int pauses = 0;        // times the picture stood still for a quarter of a second or longer
    int memoryPauses = 0;  // of those, the ones in which Java was tidying memory for most of it
    int longestMs = 0;
    // What was different from the game before, by the keys of RunWith, the first few of them, and how many it was in all.
    // One without a name when nobody knows what it was.
    // Stays on this PC.
    QStringList changed;
    int changes = 0;
    // The mods whose code the picture stood in, by name, and how often. Stays on this PC.
    QMap<QString, int> stoodIn;

    bool operator==(const Run&) const = default;

    QJsonObject toJson() const;
    // Every number is held to what is possible; false for something that is no run at all.
    static bool fromJson(const QJsonObject& json, Run& run);
};

// Adds up what the agent wrote.
Run runOf(const QByteArray& frames);

// What a game was played with: a mod by its name ("mod:Sodium" is "0.6.2") and the settings that decide how it runs
// ("memory", "render", ...).
using RunWith = QMap<QString, QString>;

// The notes of one instance. Written whole through a temporary file; one that cannot be read starts anew, as nothing
// in it is worth more than the next few games.
class RunNotes {
   public:
    static constexpr int Kept = 20;

    explicit RunNotes(const QString& instanceRoot);
    // Where the agent writes for this instance.
    static QString framesPath(const QString& instanceRoot);
    static void forget(const QString& instanceRoot);

    // Takes in the lines of the last game, which has ended. While one runs its lines are only read, not kept.
    // `with` is what it was played with; without it nothing can be said about what changed before the next one.
    // `mods` is the folder of its mods, to tell in whose code it froze.
    void gather(bool running, const RunWith& with = {}, const QString& mods = {});
    QList<Run> runs() const { return m_runs; }  // oldest first
    // What the last game was played with, when that is known.
    RunWith with() const { return m_with; }

   private:
    QString m_root;
    QList<Run> m_runs;
    RunWith m_with;
};

// The last few of them together: enough to say something, and all from about the same time.
constexpr int kTogether = 5;
struct RunSum {
    int minutes = 0;
    int fps = 0;
    int lowFps = 0;
    int pauses = 0;
    int memoryPauses = 0;
    int longestMs = 0;
};
RunSum lastRuns(const QList<Run>& runs);

// The mod the last few games froze in again and again, when there is one. `times` of `pauses` freezes were in its code.
struct RunStood {
    QString mod;
    int times = 0;
    int pauses = 0;
};
std::optional<RunStood> stoodIn(const QList<Run>& runs);

// Since when it runs clearly slower or faster, and what changed right then. Only of the last change, with three games of
// some minutes or more on each side of it and no other change in between. That the one came with the other is all this
// says: the world may have grown meanwhile.
struct RunShift {
    qint64 since = 0;
    int before = 0;
    int after = 0;
    QStringList changed;
    int changes = 0;
};
std::optional<RunShift> shiftIn(const QList<Run>& runs);

}  // namespace PortalSocial
