import QtQuick
import Portal
import "StatsWords.js" as Words

// When you play: a square for each hour of each day of the week, deeper where more was played.
// The line under it says the pattern in words, or what the square under the pointer holds. Its
// rows line up with those of StatsCalendar beside it: the hours are named above, as the months are.
FocusScope {
    id: heat

    // Seconds by hour of the week: (day, Monday 0) * 24 + hour.
    property var hours: []
    // Qt's first day of the week: 1 Monday ... 7 Sunday.
    property int firstDay: 1
    property color tone: Theme.series[0]

    readonly property real peak: hours.reduce((m, s) => Math.max(m, s), 0)
    readonly property real labelWidth: 34
    readonly property real gap: 3
    readonly property real headroom: 18
    readonly property real cell: Math.max(6, Math.floor((width - labelWidth - 23 * gap) / 24))
    readonly property real cellHeight: Math.min(14, Math.max(9, cell))
    property int hovered: -1
    property int picked: -1
    // Set while focus arrives: the screen reader is saying the chart's name and description then, so the
    // first pick is not announced over it.
    property bool entering: false
    // A screen reader hears each hour as it is reached, not only when it asks.
    onPickedChanged: if (picked >= 0 && grid.activeFocus && !entering) grid.Accessible.announce(detail(picked))
    readonly property int shown: grid.activeFocus ? picked : hovered

    // The day of the week a row shows, Monday 0.
    function dayOfRow(row) {
        return (firstDay - 1 + row) % 7
    }
    function dayName(day, format) {
        return Qt.locale().dayName((day + 1) % 7, format)
    }
    function detail(slot) {
        if (slot < 0)
            return ""
        const day = Math.floor(slot / 24)
        const hour = slot % 24
        const s = hours[slot] || 0
        const when = qsTr("%1, %2").arg(dayName(day, Locale.LongFormat)).arg(Words.hourLabel(hour))
        return s < 60 ? qsTr("%1: nothing played").arg(when) : qsTr("%1: %2 in all").arg(when).arg(Words.span(s))
    }

    // An hour of the week that was played in was pressed.
    signal opened(string title, int slot)
    function press(slot) {
        if (slot >= 0 && (hours[slot] || 0) >= 60)
            opened(qsTr("%1, %2").arg(dayName(Math.floor(slot / 24), Locale.LongFormat)).arg(Words.hourLabel(slot % 24)), slot)
    }
    function slotAt(point) {
        const hour = Math.floor(point.x / (cell + gap))
        const row = Math.floor(point.y / (cellHeight + gap))
        return hour >= 0 && hour < 24 && row >= 0 && row < 7 ? dayOfRow(row) * 24 + hour : -1
    }

    implicitHeight: grid.y + grid.height + 30

    Item {
        id: grid
        objectName: "statsHeat"
        width: parent.width
        height: heat.headroom + 7 * heat.cellHeight + 6 * heat.gap
        activeFocusOnTab: true
        focus: true

        Accessible.role: Accessible.Chart
        Accessible.name: qsTr("When you play, by day of the week and hour")
        Accessible.description: heat.shown >= 0 ? heat.detail(heat.shown) : Words.rhythm(heat.hours, heat.firstDay)

        // The keys move by hour and by day, in the order the rows are drawn.
        onActiveFocusChanged: {
            if (!activeFocus) {
                heat.picked = -1
                return
            }
            // The busiest hour first: a controller's up and down still leave at once.
            let best = 0
            for (let i = 1; i < heat.hours.length; i++) {
                if (heat.hours[i] > heat.hours[best])
                    best = i
            }
            heat.entering = true
            heat.picked = best
            heat.entering = false
        }
        // The arrows read the chart, and let go at its ends so a controller moves on from there.
        readonly property bool padArrows: true
        function move(dRow, dHour, event) {
            const day = Math.floor(heat.picked / 24)
            let row = 0
            for (let r = 0; r < 7; r++) {
                if (heat.dayOfRow(r) === day)
                    row = r
            }
            const toRow = row + dRow
            const hour = heat.picked % 24 + dHour
            event.accepted = toRow >= 0 && toRow <= 6 && hour >= 0 && hour <= 23
            if (event.accepted)
                heat.picked = heat.dayOfRow(toRow) * 24 + hour
        }
        // With a controller, up and down go on to what is above and below, and left and right read the
        // whole week, hour by hour, on into the next day; the keyboard moves by day as well.
        function walk(by, event) {
            let row = 0
            for (let r = 0; r < 7; r++) {
                if (heat.dayOfRow(r) === Math.floor(heat.picked / 24))
                    row = r
            }
            const at = row * 24 + heat.picked % 24 + by
            event.accepted = at >= 0 && at < 7 * 24
            if (event.accepted)
                heat.picked = heat.dayOfRow(Math.floor(at / 24)) * 24 + at % 24
        }
        Keys.onLeftPressed: event => Pad.active ? walk(-1, event) : move(0, -1, event)
        Keys.onRightPressed: event => Pad.active ? walk(1, event) : move(0, 1, event)
        Keys.onUpPressed: event => Pad.active ? (event.accepted = false) : move(-1, 0, event)
        Keys.onDownPressed: event => Pad.active ? (event.accepted = false) : move(1, 0, event)

        Keys.onReturnPressed: heat.press(heat.picked)
        Keys.onEnterPressed: heat.press(heat.picked)
        Keys.onSpacePressed: heat.press(heat.picked)
        Accessible.onPressAction: heat.press(heat.shown)

        Repeater {
            model: 7

            Label {
                required property int index
                y: heat.headroom + index * (heat.cellHeight + heat.gap) + (heat.cellHeight - height) / 2
                // Rows too low for seven names have every other one, as the days beside them.
                visible: heat.cellHeight + heat.gap >= height + 2 || index % 2 === 1
                text: heat.dayName(heat.dayOfRow(index), Locale.ShortFormat)
                role: "meta"
                color: Theme.textDim
            }
        }

        // All the squares in one picture: a hundred and sixty-eight items would cost more to make than to draw.
        Canvas {
            id: squares
            x: heat.labelWidth
            y: heat.headroom
            width: 24 * (heat.cell + heat.gap)
            height: 7 * (heat.cellHeight + heat.gap)
            renderStrategy: Canvas.Cooperative

            readonly property color ink: heat.tone
            readonly property color empty: Theme.alpha(Theme.text, Theme.dark ? 0.05 : 0.06)
            onInkChanged: requestPaint()
            onEmptyChanged: requestPaint()
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            Connections {
                target: heat
                function onHoursChanged() { squares.requestPaint() }
                function onFirstDayChanged() { squares.requestPaint() }
            }

            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                for (let row = 0; row < 7; row++) {
                    for (let hour = 0; hour < 24; hour++) {
                        const slot = heat.dayOfRow(row) * 24 + hour
                        const s = heat.hours[slot] || 0
                        ctx.fillStyle = s < 60 ? empty : Theme.alpha(ink, 0.18 + 0.82 * Math.sqrt(s / heat.peak))
                        const x = hour * (heat.cell + heat.gap)
                        const y = row * (heat.cellHeight + heat.gap)
                        ctx.beginPath()
                        ctx.roundedRect(x, y, heat.cell, heat.cellHeight, 3, 3)
                        ctx.fill()
                    }
                }
            }

            TapHandler { onTapped: eventPoint => heat.press(heat.slotAt(eventPoint.position)) }
            HoverHandler {
                id: squaresHover
                cursorShape: heat.hovered >= 0 && (heat.hours[heat.hovered] || 0) >= 60 ? Qt.PointingHandCursor : Qt.ArrowCursor
                onPointChanged: if (hovered) heat.hovered = heat.slotAt(point.position)
                onHoveredChanged: if (!hovered) heat.hovered = -1
            }
        }

        // The square being read.
        Rectangle {
            readonly property int day: Math.floor(heat.shown / 24)
            readonly property int row: (day - (heat.firstDay - 1) + 7) % 7
            visible: heat.shown >= 0
            x: heat.labelWidth + (heat.shown % 24) * (heat.cell + heat.gap) - 1
            y: heat.headroom + row * (heat.cellHeight + heat.gap) - 1
            width: heat.cell + 2
            height: heat.cellHeight + 2
            radius: 4
            color: "transparent"
            border.width: 2
            border.color: Theme.text
        }

        Repeater {
            model: [0, 6, 12, 18]

            Label {
                required property var modelData
                x: heat.labelWidth + modelData * (heat.cell + heat.gap)
                y: 0
                text: Words.hourLabel(modelData)
                role: "meta"
                color: Theme.textDim
            }
        }

        FocusRing {
            visible: grid.activeFocus
            anchors.margins: -6
        }
    }

    Label {
        y: grid.y + grid.height + 10
        width: parent.width
        text: heat.shown >= 0 ? heat.detail(heat.shown) : (Words.rhythm(heat.hours, heat.firstDay) || qsTr("Play a little more to see a pattern"))
        role: "small"
        color: heat.shown >= 0 ? Theme.text : Theme.textMuted
        elide: Text.ElideRight
    }
}
