// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/runtime/LaunchTimeline.h"

#include <QMap>
#include <QRegularExpression>

#include <algorithm>

namespace Runtime {

namespace {

struct EventName {
    LaunchEvent event;
    const char* id;
};

constexpr EventName s_events[] = {
    { LaunchEvent::JvmStart, "jvm-start" },         { LaunchEvent::MainClass, "main-class" },
    { LaunchEvent::LoaderReady, "loader-ready" },   { LaunchEvent::GateWaiting, "gate-waiting" },
    { LaunchEvent::GateReleased, "gate-released" }, { LaunchEvent::WindowCreate, "window-create" },
    { LaunchEvent::FirstFrame, "first-frame" },     { LaunchEvent::TitleScreen, "title-screen" },
};

int orderOf(LaunchEvent event)
{
    return static_cast<int>(event);
}

}  // namespace

QString launchEventId(LaunchEvent event)
{
    for (const EventName& name : s_events) {
        if (name.event == event)
            return QString::fromLatin1(name.id);
    }
    return QString();
}

std::optional<LaunchEvent> launchEventFromId(const QString& id)
{
    const QString lower = id.trimmed().toLower();
    for (const EventName& name : s_events) {
        if (lower == QLatin1String(name.id))
            return name.event;
    }
    return std::nullopt;
}

std::optional<qint64> LaunchTimeline::at(LaunchEvent event) const
{
    for (const LaunchMarker& marker : markers) {
        if (marker.event == event)
            return marker.millis;
    }
    return std::nullopt;
}

qint64 LaunchTimeline::phaseMillis(const QString& id) const
{
    for (const LaunchPhase& phase : phases) {
        if (phase.id == id)
            return phase.millis;
    }
    return -1;
}

std::optional<LaunchMarker> LaunchTimelineParser::parseMarker(const QString& line)
{
    // the marker can sit anywhere in a log line, and the number may carry a unit
    static const QRegularExpression s_regex(QStringLiteral("\\[portal\\]\\s+([A-Za-z][A-Za-z-]*)\\s+(\\d{1,15})"));
    const QRegularExpressionMatch match = s_regex.match(line);
    if (!match.hasMatch())
        return std::nullopt;
    const std::optional<LaunchEvent> event = launchEventFromId(match.captured(1));
    if (!event)
        return std::nullopt;
    bool ok = false;
    const qint64 millis = match.captured(2).toLongLong(&ok);
    if (!ok)
        return std::nullopt;
    return LaunchMarker{ *event, millis };
}

bool LaunchTimelineParser::addLine(const QString& line)
{
    static const QRegularExpression s_any(QStringLiteral("\\[portal\\]\\s+([A-Za-z][A-Za-z-]*)"));
    const std::optional<LaunchMarker> marker = parseMarker(line);
    if (!marker) {
        // a portal line that is not one of ours is worth a note, a game line is not
        const QRegularExpressionMatch any = s_any.match(line);
        if (any.hasMatch() && !launchEventFromId(any.captured(1)))
            m_warnings.append(QStringLiteral("Unknown portal event \"%1\" was ignored.").arg(any.captured(1)));
        return false;
    }
    m_markers.append(*marker);
    return true;
}

int LaunchTimelineParser::addText(const QString& text)
{
    int found = 0;
    const QStringList lines = text.split(QRegularExpression(QStringLiteral("\\r\\n|\\n|\\r")));
    for (const QString& line : lines) {
        if (addLine(line))
            ++found;
    }
    return found;
}

LaunchTimeline LaunchTimelineParser::timeline() const
{
    return buildTimeline(m_markers, m_warnings);
}

LaunchTimeline buildTimeline(const QList<LaunchMarker>& input, const QStringList& parseWarnings)
{
    LaunchTimeline timeline;
    timeline.warnings = parseWarnings;

    QMap<int, qint64> first;
    for (const LaunchMarker& marker : input) {
        const int key = orderOf(marker.event);
        if (first.contains(key)) {
            timeline.warnings.append(QStringLiteral("\"%1\" was logged more than once, the first one (%2 ms) was used.")
                                         .arg(launchEventId(marker.event))
                                         .arg(first.value(key)));
            continue;
        }
        first.insert(key, marker.millis);
    }
    for (auto it = first.cbegin(); it != first.cend(); ++it)
        timeline.markers.append({ static_cast<LaunchEvent>(it.key()), it.value() });

    // events that should come in order but did not point at a broken log or a restarted clock
    qint64 previous = -1;
    LaunchEvent previousEvent = LaunchEvent::JvmStart;
    for (const LaunchMarker& marker : timeline.markers) {
        if (marker.event == LaunchEvent::GateWaiting || marker.event == LaunchEvent::GateReleased)
            continue;
        if (previous >= 0 && marker.millis < previous) {
            timeline.warnings.append(QStringLiteral("\"%1\" (%2 ms) is earlier than \"%3\" (%4 ms), so some durations were set to 0.")
                                         .arg(launchEventId(marker.event))
                                         .arg(marker.millis)
                                         .arg(launchEventId(previousEvent))
                                         .arg(previous));
        }
        previous = std::max(previous, marker.millis);
        previousEvent = marker.event;
    }

    const std::optional<qint64> waiting = timeline.at(LaunchEvent::GateWaiting);
    const std::optional<qint64> released = timeline.at(LaunchEvent::GateReleased);
    if (waiting && released) {
        timeline.gateWaitMillis = std::max<qint64>(0, *released - *waiting);
    } else if (waiting && !released) {
        timeline.warnings.append(QStringLiteral("The game reached the gate and was never released, so no gate wait could be measured."));
    }

    // the gate sits between the loader and the window, so its wait comes out of whichever phase spans it
    auto span = [&](LaunchEvent from, LaunchEvent to) -> std::optional<qint64> {
        const std::optional<qint64> start = timeline.at(from);
        const std::optional<qint64> end = timeline.at(to);
        if (!start || !end)
            return std::nullopt;
        qint64 length = std::max<qint64>(0, *end - *start);
        if (waiting && released && *start <= *waiting && *released <= *end)
            length = std::max<qint64>(0, length - timeline.gateWaitMillis);
        return length;
    };
    struct PhaseSpec {
        const char* id;
        const char* label;
        LaunchEvent from;
        LaunchEvent to;
    };
    static const PhaseSpec s_phases[] = {
        { "jvm-boot", "JVM startup", LaunchEvent::JvmStart, LaunchEvent::MainClass },
        { "loading", "Loader and mods", LaunchEvent::MainClass, LaunchEvent::LoaderReady },
        { "setup", "Game setup", LaunchEvent::LoaderReady, LaunchEvent::WindowCreate },
        { "window", "Window to first frame", LaunchEvent::WindowCreate, LaunchEvent::FirstFrame },
        { "title", "First frame to title screen", LaunchEvent::FirstFrame, LaunchEvent::TitleScreen },
    };
    for (const PhaseSpec& spec : s_phases) {
        if (const std::optional<qint64> length = span(spec.from, spec.to))
            timeline.phases.append({ QString::fromLatin1(spec.id), QString::fromLatin1(spec.label), spec.from, spec.to, *length });
    }

    if (const std::optional<qint64> title = timeline.at(LaunchEvent::TitleScreen)) {
        const qint64 start = timeline.at(LaunchEvent::JvmStart).value_or(0);
        qint64 total = std::max<qint64>(0, *title - start);
        total = std::max<qint64>(0, total - timeline.gateWaitMillis);
        timeline.totalMillis = total;
        timeline.complete = true;
    }
    return timeline;
}

QString formatSeconds(qint64 millis)
{
    return QString::number(static_cast<double>(millis) / 1000.0, 'f', 1) + QStringLiteral(" s");
}

}  // namespace Runtime
