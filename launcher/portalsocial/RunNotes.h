// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>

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

    bool operator==(const Run&) const = default;

    QJsonObject toJson() const;
    // Every number is held to what is possible; false for something that is no run at all.
    static bool fromJson(const QJsonObject& json, Run& run);
};

// Adds up what the agent wrote.
Run runOf(const QByteArray& frames);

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
    void gather(bool running);
    QList<Run> runs() const { return m_runs; }  // oldest first

   private:
    QString m_root;
    QList<Run> m_runs;
};

// The last few of them together.
struct RunSum {
    int minutes = 0;
    int fps = 0;
    int lowFps = 0;
    int pauses = 0;
    int memoryPauses = 0;
    int longestMs = 0;
};
RunSum lastRuns(const QList<Run>& runs);

}  // namespace PortalSocial
