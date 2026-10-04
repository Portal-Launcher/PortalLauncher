// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>

namespace Runtime {
struct LaunchRecord;
}

namespace Portal {

class InstanceItem;

// What Portal Runtime has measured about this instance: how long its launches
// took to reach the title screen. The runtime writes a launch down when its
// boost and launch timing are on, so an instance that never ran with them has
// nothing here and the card says so. Frame rates are not measured on an
// ordinary launch and nothing runs a benchmark yet; those figures stay at 0
// and the page leaves them out (has("benchmark") on the detail is false).
class InstancePerformance : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    // When the last launch that reached the title screen was measured, ms since epoch; 0 until one has.
    Q_PROPERTY(double measuredAt READ measuredAt NOTIFY changed)
    // That launch, from the start of Java to the title screen.
    Q_PROPERTY(int startupSeconds READ startupSeconds NOTIFY changed)
    // The median of the launches before it; 0 with fewer than three to go by.
    Q_PROPERTY(int usualStartupSeconds READ usualStartupSeconds NOTIFY changed)
    // How many measured launches are kept.
    Q_PROPERTY(int launchCount READ launchCount NOTIFY changed)
    Q_PROPERTY(int averageFps READ none CONSTANT)
    Q_PROPERTY(int lowFps READ none CONSTANT)
    Q_PROPERTY(int baselineStartupSeconds READ none CONSTANT)
    Q_PROPERTY(int baselineFps READ none CONSTANT)
    Q_PROPERTY(bool benchmarking READ no CONSTANT)
    Q_PROPERTY(double progress READ zero CONSTANT)
    Q_PROPERTY(QString stage READ stage CONSTANT)

   public:
    struct Facts {
        double measuredAt = 0;
        int startupSeconds = 0;
        int usualStartupSeconds = 0;
        int launchCount = 0;
        bool operator==(const Facts&) const = default;
    };

    explicit InstancePerformance(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);
    double measuredAt() const { return m_facts.measuredAt; }
    int startupSeconds() const { return m_facts.startupSeconds; }
    int usualStartupSeconds() const { return m_facts.usualStartupSeconds; }
    int launchCount() const { return m_facts.launchCount; }
    double zero() const { return 0; }
    int none() const { return 0; }
    bool no() const { return false; }
    QString stage() const { return {}; }
    Q_INVOKABLE void runBenchmark() {}
    Q_INVOKABLE void cancelBenchmark() {}

    // What the card shows, from the launches the runtime kept (oldest first). Launches that never
    // reached the title screen measured nothing and are passed over.
    static Facts factsFrom(const QList<::Runtime::LaunchRecord>& records);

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
