// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include "portalsocial/RunNotes.h"

namespace Runtime {
struct LaunchRecord;
}

namespace Portal {

class InstanceItem;

// What Portal Runtime has measured about this instance: how long its launches
// took to reach the title screen. The runtime writes a launch down when its
// boost and launch timing are on, so an instance that never ran with them has
// nothing here and the card says so. How smoothly the last games ran comes from
// RunNotes, for every game that ran with the runtime's helper. All of it stays
// on this PC.
class InstancePerformance : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    // When the last launch that reached the title screen was measured, ms since epoch; 0 until one has.
    Q_PROPERTY(double measuredAt READ measuredAt NOTIFY changed)
    // That launch, from the start of Java to the title screen.
    Q_PROPERTY(int startupSeconds READ startupSeconds NOTIFY changed)
    // The median of the launches before it; 0 with fewer than three to go by.
    Q_PROPERTY(int usualStartupSeconds READ usualStartupSeconds NOTIFY changed)
    // Which part of the launch made the difference, when one did: "Most of it while the mods were loading".
    Q_PROPERTY(QString startupPart READ startupPart NOTIFY changed)
    // How many measured launches are kept.
    Q_PROPERTY(int launchCount READ launchCount NOTIFY changed)
    // The last few games together, from a minute after the title screen on: how many they are, frames a second, that in
    // the slow moments, and how often the picture stood still. 0 games when nothing was measured.
    Q_PROPERTY(int games READ games NOTIFY changed)
    Q_PROPERTY(int averageFps READ averageFps NOTIFY changed)
    Q_PROPERTY(int lowFps READ lowFps NOTIFY changed)
    Q_PROPERTY(int freezes READ freezes NOTIFY changed)
    // "Slower since Tuesday (120 before). New then: Distant Horizons." Empty when there is nothing to compare.
    Q_PROPERTY(QString shift READ shift NOTIFY changed)
    // "5 of them were in Create's code.", when one mod had many of the freezes; otherwise empty.
    Q_PROPERTY(QString stoodIn READ stoodIn NOTIFY changed)
    // Why it stands still, when that was measured and a setting may help: { text, from, to } in MB. Empty otherwise.
    Q_PROPERTY(QVariantMap advice READ advice NOTIFY changed)
    // The games that are kept, oldest first: [{ at, fps, lowFps, freezes, minutes, changed }].
    Q_PROPERTY(QVariantList runs READ runs NOTIFY changed)

   public:
    struct Facts {
        double measuredAt = 0;
        int startupSeconds = 0;
        int usualStartupSeconds = 0;
        int launchCount = 0;
        QString startupPart;
        int games = 0;
        int fps = 0;
        int lowFps = 0;
        int freezes = 0;
        QString shift;
        QString stoodIn;
        QVariantMap advice;
        QVariantList runs;
        bool operator==(const Facts&) const = default;
    };

    explicit InstancePerformance(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);
    double measuredAt() const { return m_facts.measuredAt; }
    int startupSeconds() const { return m_facts.startupSeconds; }
    int usualStartupSeconds() const { return m_facts.usualStartupSeconds; }
    int launchCount() const { return m_facts.launchCount; }
    QString startupPart() const { return m_facts.startupPart; }
    int games() const { return m_facts.games; }
    int averageFps() const { return m_facts.fps; }
    int lowFps() const { return m_facts.lowFps; }
    int freezes() const { return m_facts.freezes; }
    QString shift() const { return m_facts.shift; }
    QString stoodIn() const { return m_facts.stoodIn; }
    QVariantMap advice() const { return m_facts.advice; }
    QVariantList runs() const { return m_facts.runs; }

    // What the card shows, from the launches the runtime kept (oldest first). Launches that never
    // reached the title screen measured nothing and are passed over.
    static Facts factsFrom(const QList<::Runtime::LaunchRecord>& records);
    // Adds how the last games ran. `with` is what the last one was played with, `given` and `system` the memory in MB the
    // game may take now and the PC has.
    static void addRuns(Facts& facts, const QList<PortalSocial::Run>& runs, const PortalSocial::RunWith& with, int given, int system, const QDateTime& now);

   signals:
    void instanceChanged();
    void changed();

   private:
    void refresh();

    QPointer<InstanceItem> m_item;
    Facts m_facts;
    int m_generation = 0;
};

}  // namespace Portal
