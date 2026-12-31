import QtQuick
import Portal
import "StatsWords.js" as Words

// An instance's life on one line, from its first game to today: the mods that changed above it and
// the crashes below, one mark a day, a ring for a day a clean game came after. Point at a mark, or
// use the arrow keys, to read it.
FocusScope {
    id: line

    // [{ at, kind: "mods", added, updated, removed } or { at, kind: "crash", count, fixed }], any order.
    property var events: []
    property real from: 0
    property real to: Date.now()

    // Marks of one kind closer than a ring's width are drawn and read as one, so none hide each other.
    readonly property var marks: {
        const sorted = events.filter(e => e.at >= from).sort((a, b) => a.at - b.at)
        const near = 12 * span / Math.max(1, width - 12)
        const out = []
        const lastOf = {}
        for (const e of sorted) {
            const prev = lastOf[e.kind]
            if (prev && e.at - prev.at < near) {
                if (e.kind === "crash") {
                    prev.count = (prev.count || 1) + (e.count || 1)
                    prev.fixed = prev.fixed && e.fixed
                } else {
                    prev.added += e.added || 0
                    prev.updated += e.updated || 0
                    prev.removed += e.removed || 0
                }
                prev.until = e.at
                continue
            }
            const copy = Object.assign({}, e)
            out.push(copy)
            lastOf[e.kind] = copy
        }
        return out
    }
    readonly property real plotHeight: 40
    readonly property real middle: 20
    readonly property real span: Math.max(86400000, to - from)

    property int hovered: -1
    property int picked: -1
    // Set while focus arrives: the screen reader is saying the chart's name and description then, so the
    // first pick is not announced over it.
    property bool entering: false
    onPickedChanged: if (picked >= 0 && plot.activeFocus && !entering) plot.Accessible.announce(words(marks[picked]))
    readonly property int shown: plot.activeFocus ? picked : hovered

    function xOf(at) {
        return 6 + (width - 12) * (at - from) / span
    }
    function words(e) {
        if (!e)
            return ""
        const when = e.until && Words.date(e.until) !== Words.date(e.at) ? qsTr("%1 to %2").arg(Words.date(e.at)).arg(Words.date(e.until)) : Words.date(e.at)
        if (e.kind === "crash") {
            const crashed = (e.count || 1) === 1 ? qsTr("crashed") : qsTr("crashed %Ln times", "", e.count)
            return e.fixed ? qsTr("%1: %2, then the game ran normally").arg(when).arg(crashed) : qsTr("%1: %2, hasn't run normally since").arg(when).arg(crashed)
        }
        const parts = []
        if (e.added > 0)
            parts.push(qsTr("%Ln mods added", "", e.added))
        if (e.updated > 0)
            parts.push(qsTr("%Ln updated", "", e.updated))
        if (e.removed > 0)
            parts.push(qsTr("%Ln removed", "", e.removed))
        return qsTr("%1: %2").arg(when).arg(parts.join(", "))
    }

    // A mark was pressed: the day, or the days it stands for.
    signal opened(string title, real from, real to)
    function press(index) {
        const mark = marks[index]
        if (!mark)
            return
        const first = new Date(mark.at)
        first.setHours(0, 0, 0, 0)
        const last = new Date(mark.until || mark.at)
        last.setHours(0, 0, 0, 0)
        const one = last.getTime() === first.getTime()
        last.setDate(last.getDate() + 1)
        opened(one ? Words.longDate(first.getTime()) : qsTr("%1 to %2").arg(Words.date(mark.at)).arg(Words.date(mark.until)), first.getTime(), last.getTime())
    }
    function markAt(point) {
        let best = -1
        let bestDistance = 8
        for (let i = 0; i < marks.length; i++) {
            const d = Math.abs(xOf(marks[i].at) - point.x)
            if (d <= bestDistance) {
                best = i
                bestDistance = d
            }
        }
        return best
    }

    implicitHeight: plotHeight + 46

    Item {
        id: plot
        objectName: "statsTimeline"
        width: parent.width
        height: line.plotHeight
        activeFocusOnTab: line.marks.length > 0
        focus: true

        Accessible.role: Accessible.Chart
        Accessible.name: qsTr("What changed since %1").arg(Words.date(line.from))
        Accessible.description: line.shown >= 0 ? line.words(line.marks[line.shown]) : ""

        onActiveFocusChanged: {
            line.entering = true
            line.picked = activeFocus ? line.marks.length - 1 : -1
            line.entering = false
        }
        // The arrows read the chart, and let go at its ends so a controller moves on from there.
        readonly property bool padArrows: true
        Keys.onLeftPressed: event => {
            event.accepted = line.picked > 0
            if (event.accepted)
                line.picked--
        }
        Keys.onRightPressed: event => {
            event.accepted = line.picked < line.marks.length - 1
            if (event.accepted)
                line.picked++
        }

        Keys.onReturnPressed: line.press(line.picked)
        Keys.onEnterPressed: line.press(line.picked)
        Keys.onSpacePressed: line.press(line.picked)
        Accessible.onPressAction: line.press(line.shown)

        Canvas {
            id: canvas
            anchors.fill: parent
            renderStrategy: Canvas.Cooperative

            readonly property color rule: Theme.line
            readonly property color added: Theme.positive
            readonly property color removed: Theme.textDim
            readonly property color crash: Theme.warning
            readonly property color fixed: Theme.textMuted
            onRuleChanged: requestPaint()
            onCrashChanged: requestPaint()
            onWidthChanged: requestPaint()
            Connections {
                target: line
                function onMarksChanged() { canvas.requestPaint() }
                function onFromChanged() { canvas.requestPaint() }
            }

            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                ctx.fillStyle = rule
                ctx.fillRect(0, line.middle, width, 1)
                for (const e of line.marks) {
                    const x = Math.round(line.xOf(e.at))
                    if (e.kind === "crash") {
                        ctx.beginPath()
                        ctx.arc(x, line.middle + 10, 3.5, 0, Math.PI * 2)
                        if (e.fixed) {
                            ctx.strokeStyle = fixed
                            ctx.lineWidth = 1.5
                            ctx.stroke()
                        } else {
                            ctx.fillStyle = crash
                            ctx.fill()
                        }
                    } else {
                        // A tick as tall as the change, from 4 to 16 px.
                        const n = (e.added || 0) + (e.updated || 0) + (e.removed || 0)
                        const h = Math.min(16, 4 + 3 * Math.sqrt(n))
                        ctx.fillStyle = (e.added || 0) + (e.updated || 0) >= (e.removed || 0) ? added : removed
                        ctx.beginPath()
                        ctx.roundedRect(x - 1.5, line.middle - 3 - h, 3, h, 1.5, 1.5)
                        ctx.fill()
                    }
                }
            }
        }

        // The mark being read.
        Rectangle {
            readonly property var mark: line.shown >= 0 ? line.marks[line.shown] : null
            visible: mark !== null && mark !== undefined
            x: mark ? Math.round(line.xOf(mark.at)) - 0.5 : 0
            y: 0
            width: 1
            height: line.plotHeight
            color: Theme.text
            opacity: 0.6
        }

        TapHandler { onTapped: eventPoint => line.press(line.markAt(eventPoint.position)) }
        HoverHandler {
            cursorShape: line.hovered >= 0 ? Qt.PointingHandCursor : Qt.ArrowCursor
            onPointChanged: if (hovered) line.hovered = line.markAt(point.position)
            onHoveredChanged: if (!hovered) line.hovered = -1
        }

        FocusRing {
            visible: plot.activeFocus
            anchors.margins: -6
        }
    }

    // The ends of the line, and what is under the pointer.
    Item {
        y: line.plotHeight + 4
        width: parent.width
        height: 18

        Label {
            visible: line.shown < 0
            text: Words.date(line.from)
            role: "meta"
            color: Theme.textDim
        }
        Label {
            visible: line.shown < 0
            anchors.right: parent.right
            text: qsTr("Today")
            role: "meta"
            color: Theme.textDim
        }
    }
    Item {
        y: line.plotHeight + 26
        width: parent.width
        height: 18

        Label {
            visible: line.shown >= 0
            width: parent.width
            text: line.words(line.marks[line.shown])
            role: "small"
            elide: Text.ElideRight
        }
        // The key, at rest.
        Row {
            visible: line.shown < 0
            spacing: 16

            Repeater {
                model: [
                    { text: qsTr("Mods changed"), kind: "mods" },
                    { text: qsTr("Crashed"), kind: "crash" },
                    { text: qsTr("Crashed, then ran normally"), kind: "fixed" }
                ].filter(k => k.kind === "mods" ? line.marks.some(m => m.kind === "mods")
                            : k.kind === "crash" ? line.marks.some(m => m.kind === "crash" && !m.fixed)
                            : line.marks.some(m => m.kind === "crash" && m.fixed))

                Row {
                    required property var modelData
                    spacing: 6
                    height: 18

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.modelData.kind === "mods" ? 3 : 7
                        height: parent.modelData.kind === "mods" ? 10 : 7
                        radius: parent.modelData.kind === "mods" ? 1.5 : 3.5
                        color: parent.modelData.kind === "mods" ? Theme.positive : parent.modelData.kind === "crash" ? Theme.warning : "transparent"
                        border.width: parent.modelData.kind === "fixed" ? 1.5 : 0
                        border.color: Theme.textMuted
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: parent.modelData.text
                        role: "caption"
                        color: Theme.textDim
                    }
                }
            }
        }
    }
}
