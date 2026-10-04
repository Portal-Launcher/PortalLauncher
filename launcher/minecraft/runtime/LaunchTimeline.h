// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime
 *
 *  LaunchTimeline: reads the marker lines the in-game side writes into the
 *  game's log and turns them into phase durations.
 *
 *      [portal] <event> <milliseconds since the JVM started>
 *
 *  The events are jvm-start, main-class, loader-ready, window-create,
 *  first-frame, title-screen, and for a pre-launched game gate-waiting and
 *  gate-released. A marker may sit anywhere in an ordinary log line
 *  ("[12:00:01] [main/INFO]: [portal] main-class 812"), so every line is
 *  searched. The first marker of an event counts; later ones only warn.
 *
 *  Time held at the gate (a pre-launched game waiting for the player) is not
 *  startup time, so it is reported on its own and taken out of the total and
 *  out of the phase it falls into.
 */
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace Runtime {

enum class LaunchEvent {
    JvmStart,
    MainClass,
    LoaderReady,
    GateWaiting,
    GateReleased,
    WindowCreate,
    FirstFrame,
    TitleScreen,
};

QString launchEventId(LaunchEvent event);
std::optional<LaunchEvent> launchEventFromId(const QString& id);

struct LaunchMarker {
    LaunchEvent event = LaunchEvent::JvmStart;
    qint64 millis = 0;
};

struct LaunchPhase {
    /** "jvm-boot", "loading", "setup", "window" or "title" */
    QString id;
    /** "JVM startup", "Loader and mods", ... */
    QString label;
    LaunchEvent from = LaunchEvent::JvmStart;
    LaunchEvent to = LaunchEvent::MainClass;
    qint64 millis = 0;
};

struct LaunchTimeline {
    /** One per event, in the order of the launch (not of the log). */
    QList<LaunchMarker> markers;
    /** Only phases whose both ends were seen. */
    QList<LaunchPhase> phases;
    /** Time held at the gate, 0 when there was none. */
    qint64 gateWaitMillis = 0;
    /** JVM start to title screen without the gate wait. 0 when the title screen was never reached. */
    qint64 totalMillis = 0;
    bool complete = false;
    QStringList warnings;

    std::optional<qint64> at(LaunchEvent event) const;
    /** -1 when the phase has no data. */
    qint64 phaseMillis(const QString& id) const;
};

class LaunchTimelineParser {
   public:
    /** True when the line carries a marker. Anything else is ignored. */
    bool addLine(const QString& line);
    /** A block of text with any line endings. Returns how many markers it held. */
    int addText(const QString& text);

    LaunchTimeline timeline() const;

    static std::optional<LaunchMarker> parseMarker(const QString& line);

   private:
    QList<LaunchMarker> m_markers;
    QStringList m_warnings;
};

LaunchTimeline buildTimeline(const QList<LaunchMarker>& markers, const QStringList& parseWarnings = {});

/** Seconds with one decimal and no locale: "18.2 s". */
QString formatSeconds(qint64 millis);

}  // namespace Runtime
