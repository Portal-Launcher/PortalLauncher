import QtQuick
import Portal
import "StatsWords.js" as Words

// The days played over the last year, a column for each week: deeper on days with more play,
// today ringed. It starts at the week of the first game (with a few weeks before it, drawn fainter,
// for a new instance), and as many weeks as the width holds, the newest on the right; with fewer
// weeks the squares stay as large and begin under the heading. Its rows are as tall as those of
// StatsHeat beside it.
FocusScope {
    id: calendar

    // Local midnight of the first day, ms, and one number a day from it to today, seconds.
    property real start: 0
    property var days: []
    property int firstDay: 1
    // When the first game was, ms; 0 when not known.
    property real since: 0
    property color tone: Theme.series[0]

    readonly property real gap: 3
    readonly property real labelWidth: 34
    readonly property int allWeeks: Math.ceil(days.length / 7)
    // The week of the first game, counted from the first day.
    readonly property int sinceWeek: since > start ? Math.min(allWeeks - 1, Math.floor((since - start) / (7 * 86400000))) : 0
    readonly property int fits: Math.max(1, Math.floor((width - labelWidth + gap) / (9 + gap)))
    readonly property int weeks: Math.max(1, Math.min(allWeeks, fits, Math.max(16, allWeeks - sinceWeek)))
    // One size for every calendar of this width, the size a whole year would have, so a short history
    // is drawn as the same squares as a long one.
    readonly property real cell: Math.max(9, Math.min(14, Math.floor((width - labelWidth - (Math.max(weeks, 52) - 1) * gap) / Math.max(weeks, 52))))
    readonly property real cellWidth: cell
    // Where the last week ends.
    readonly property real reach: labelWidth + weeks * (cell + gap) - gap
    // The first day drawn: whole weeks, the last of them this one.
    readonly property int offset: Math.max(0, (allWeeks - weeks) * 7)
    // The first day that counts: days before the first game are drawn fainter.
    readonly property int counted: Math.max(offset, sinceWeek * 7)
    readonly property real headroom: 18

    property int hovered: -1
    property int picked: -1
    // Set while focus arrives: the screen reader is saying the chart's name and description then, so the
    // first pick is not announced over it.
    property bool entering: false
    onPickedChanged: if (picked >= 0 && grid.activeFocus && !entering) grid.Accessible.announce(detail(picked))
    readonly property int shown: grid.activeFocus ? picked : hovered

    readonly property int played: {
        let n = 0
        for (let i = offset; i < days.length; i++) {
            if (days[i] >= 60)
                n++
        }
        return n
    }

    function dayAt(index) {
        // Days are counted from local midnight; a day with a clock change is still one step.
        const d = new Date(start)
        d.setDate(d.getDate() + index)
        return d.getTime()
    }
    function level(seconds) {
        if (seconds < 60)
            return 0
        if (seconds < 1800)
            return 1
        if (seconds < 3600)
            return 2
        if (seconds < 7200)
            return 3
        return 4
    }
    function detail(index) {
        if (index < 0 || index >= days.length)
            return ""
        const s = days[index]
        const when = Words.longDate(dayAt(index))
        return s < 60 ? qsTr("%1: nothing played").arg(when) : qsTr("%1: %2").arg(when).arg(Words.span(s))
    }

    // A day that was played was pressed.
    signal opened(string title, real from, real to, real seconds)
    function press(index) {
        if (index >= 0 && index < days.length && days[index] >= 60)
            opened(Words.longDate(dayAt(index)), dayAt(index), dayAt(index + 1), days[index])
    }
    function indexAt(point) {
        const w = Math.floor(point.x / (cellWidth + gap))
        const d = Math.floor(point.y / (cell + gap))
        const at = offset + w * 7 + d
        return w >= 0 && w < weeks && d >= 0 && d < 7 && at < days.length ? at : -1
    }

    implicitHeight: grid.height + 30

    Item {
        id: grid
        objectName: "statsCalendar"
        width: parent.width
        height: calendar.headroom + 7 * calendar.cell + 6 * calendar.gap
        activeFocusOnTab: true
        focus: true

        Accessible.role: Accessible.Chart
        Accessible.name: qsTr("Days played, %1 in the last %2 weeks").arg(calendar.played).arg(calendar.weeks)
        Accessible.description: calendar.shown >= 0 ? calendar.detail(calendar.shown) : ""

        onActiveFocusChanged: {
            calendar.entering = true
            calendar.picked = activeFocus ? calendar.days.length - 1 : -1
            calendar.entering = false
        }
        // The arrows read the chart, and let go at its ends so a controller moves on from there.
        readonly property bool padArrows: true
        function step(by, event) {
            const to = calendar.picked + by
            // Up and down stay in the week; left and right in the days drawn.
            const sameWeek = Math.abs(by) !== 1 || Math.floor((to - calendar.offset) / 7) === Math.floor((calendar.picked - calendar.offset) / 7)
            event.accepted = to >= calendar.offset && to < calendar.days.length && sameWeek
            if (event.accepted)
                calendar.picked = to
        }
        // With a controller, up and down go on to what is above and below, and left and right read the
        // days one after another; the keyboard moves by week as well.
        function walk(by, event) {
            const to = calendar.picked + by
            event.accepted = to >= calendar.offset && to < calendar.days.length
            if (event.accepted)
                calendar.picked = to
        }
        Keys.onLeftPressed: event => Pad.active ? walk(-1, event) : step(-7, event)
        Keys.onRightPressed: event => Pad.active ? walk(1, event) : step(7, event)
        Keys.onUpPressed: event => Pad.active ? (event.accepted = false) : step(-1, event)
        Keys.onDownPressed: event => Pad.active ? (event.accepted = false) : step(1, event)

        Keys.onReturnPressed: calendar.press(calendar.picked)
        Keys.onEnterPressed: calendar.press(calendar.picked)
        Keys.onSpacePressed: calendar.press(calendar.picked)
        Accessible.onPressAction: calendar.press(calendar.shown)

        // Every other row is named, as a paper calendar would.
        Repeater {
            model: [1, 3, 5]

            Label {
                required property var modelData
                y: calendar.headroom + modelData * (calendar.cell + calendar.gap) + (calendar.cell - height) / 2
                text: Qt.locale().dayName((calendar.firstDay + modelData) % 7, Locale.ShortFormat)
                role: "meta"
                color: Theme.textDim
            }
        }

        // The month's name over the first week that ends in it.
        Repeater {
            model: {
                const out = []
                let last = -1
                for (let w = 0; w < calendar.weeks; w++) {
                    const end = new Date(calendar.dayAt(calendar.offset + w * 7 + 6))
                    if (end.getMonth() !== last && (w > 0 || end.getDate() <= 7))
                        out.push({ x: calendar.labelWidth + w * (calendar.cellWidth + calendar.gap), text: Words.shortMonth(end.getTime()) })
                    last = end.getMonth()
                }
                return out
            }

            Label {
                required property var modelData
                visible: modelData.x + implicitWidth <= calendar.width
                x: modelData.x
                text: modelData.text
                role: "meta"
                color: Theme.textDim
            }
        }

        // Every day in one picture: three hundred and seventy items would cost more to make than to draw.
        Canvas {
            id: squares
            x: calendar.labelWidth
            y: calendar.headroom
            width: calendar.weeks * (calendar.cellWidth + calendar.gap)
            height: 7 * (calendar.cell + calendar.gap)
            renderStrategy: Canvas.Cooperative

            readonly property color ink: calendar.tone
            readonly property color empty: Theme.alpha(Theme.text, Theme.dark ? 0.05 : 0.06)
            readonly property color ring: Theme.textMuted
            readonly property color before: Theme.alpha(Theme.text, Theme.dark ? 0.02 : 0.025)
            onInkChanged: requestPaint()
            onEmptyChanged: requestPaint()
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            Connections {
                target: calendar
                function onDaysChanged() { squares.requestPaint() }
                function onOffsetChanged() { squares.requestPaint() }
                function onCellChanged() { squares.requestPaint() }
                function onCellWidthChanged() { squares.requestPaint() }
                function onCountedChanged() { squares.requestPaint() }
            }

            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                const steps = [0, 0.32, 0.55, 0.78, 1]
                const n = calendar.days.length
                for (let at = calendar.offset; at < n; at++) {
                    const i = at - calendar.offset
                    const x = Math.floor(i / 7) * (calendar.cellWidth + calendar.gap)
                    const y = (i % 7) * (calendar.cell + calendar.gap)
                    const step = calendar.level(calendar.days[at] || 0)
                    ctx.fillStyle = step > 0 ? Theme.alpha(ink, steps[step]) : at < calendar.counted ? before : empty
                    ctx.beginPath()
                    ctx.roundedRect(x, y, calendar.cellWidth, calendar.cell, 3, 3)
                    ctx.fill()
                    if (at === n - 1) {
                        ctx.strokeStyle = ring
                        ctx.lineWidth = 1
                        ctx.beginPath()
                        ctx.roundedRect(x + 0.5, y + 0.5, calendar.cellWidth - 1, calendar.cell - 1, 3, 3)
                        ctx.stroke()
                    }
                }
            }

            TapHandler { onTapped: eventPoint => calendar.press(calendar.indexAt(eventPoint.position)) }
            HoverHandler {
                cursorShape: calendar.hovered >= 0 && calendar.days[calendar.hovered] >= 60 ? Qt.PointingHandCursor : Qt.ArrowCursor
                onPointChanged: if (hovered) calendar.hovered = calendar.indexAt(point.position)
                onHoveredChanged: if (!hovered) calendar.hovered = -1
            }
        }

        // The day being read.
        Rectangle {
            readonly property int i: calendar.shown - calendar.offset
            visible: calendar.shown >= 0 && i >= 0
            x: calendar.labelWidth + Math.floor(i / 7) * (calendar.cellWidth + calendar.gap) - 1
            y: calendar.headroom + (i % 7) * (calendar.cell + calendar.gap) - 1
            width: calendar.cellWidth + 2
            height: calendar.cell + 2
            radius: 4
            color: "transparent"
            border.width: 2
            border.color: Theme.text
        }

        FocusRing {
            visible: grid.activeFocus
            anchors.margins: -6
        }
    }

    Item {
        y: grid.height + 10
        width: parent.width
        height: 18

        Label {
            visible: calendar.shown >= 0
            width: parent.width
            text: calendar.detail(calendar.shown)
            role: "small"
            elide: Text.ElideRight
        }
        // The key, at rest: less to more.
        Row {
            visible: calendar.shown < 0
            x: Math.max(0, calendar.reach - width)
            spacing: 3

            Label {
                text: qsTr("Less")
                role: "meta"
                color: Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
            Item { width: 3; height: 1 }
            Repeater {
                model: 5

                Rectangle {
                    required property int index
                    width: 10
                    height: 10
                    radius: 2
                    anchors.verticalCenter: parent.verticalCenter
                    color: index === 0 ? Theme.alpha(Theme.text, Theme.dark ? 0.05 : 0.06) : Theme.alpha(calendar.tone, [0, 0.32, 0.55, 0.78, 1][index])
                }
            }
            Item { width: 3; height: 1 }
            Label {
                text: qsTr("More")
                role: "meta"
                color: Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
}
