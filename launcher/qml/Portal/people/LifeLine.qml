import QtQuick
import Portal
import "PeopleWords.js" as PeopleWords

// A life in Minecraft as one picture: a bar for every year, and the firsts standing where they happened. Point at a
// year, or walk through them with the arrow keys, to read it.
Item {
    id: line

    property var years: ({})           // { "2019": seconds }
    property var firsts: []            // [{ key, at }]
    property real since: 0
    property color tone: Theme.accent
    property color toneDeep: Theme.accent
    property bool byMonth: false       // strangers get the month of a date, not the day

    readonly property int now: new Date().getFullYear()
    readonly property var all: {
        const keys = Object.keys(years).map(Number).filter(y => years[y] > 0)
        const first = Math.min(now, since > 0 ? new Date(since).getFullYear() : now, ...keys, ...marks.map(m => new Date(m.at).getFullYear()))
        const out = []
        for (let y = first; y <= now; y++)
            out.push({ year: y, seconds: years[y] || 0 })
        return out
    }
    readonly property var marks: firsts.map(f => ({ at: f.at, about: PeopleWords.first(f.key) })).filter(f => f.about !== null && f.at > 0).sort((a, b) => a.at - b.at)
    readonly property int n: all.length
    readonly property real peak: all.reduce((m, y) => Math.max(m, y.seconds), 1)
    readonly property real slot: n > 0 ? width / n : width
    readonly property real gap: Math.max(2, Math.min(8, slot * 0.12))
    readonly property int laneHeight: 24
    readonly property int barsHeight: 104
    readonly property bool hasYears: Object.keys(years).length > 0

    // Where each first stands: at its own date. The earliest stands highest, so that no line crosses the words of
    // another: a line runs down on the left of everything that came later. Words that have to go to the left of their
    // line, at the end of the row, take a row of their own. Past six rows a first gives up its words.
    readonly property var places: {
        const out = []
        for (const m of marks) {
            const d = new Date(m.at)
            const start = new Date(d.getFullYear(), 0, 1).getTime()
            const part = (m.at - start) / (new Date(d.getFullYear() + 1, 0, 1).getTime() - start)
            const x = Math.max(1, Math.min(width - 1, (d.getFullYear() - (n > 0 ? all[0].year : 0) + part) * slot))
            const w = Math.ceil(measure.advanceWidth(m.about.label)) + 28
            const back = x + w > width
            out.push({ x: x, lane: 0, back: back, from: back ? x - w : x, width: w, about: m.about, at: m.at })
        }
        // From the last to the first: each as low as it can stand over what came after it.
        for (let i = out.length - 1; i >= 0; i--) {
            const m = out[i]
            for (let j = i + 1; j < out.length; j++) {
                const other = out[j]
                const meets = other.from < m.from + m.width + 8 && m.from < other.from + other.width + 8
                if (meets && other.lane >= m.lane)
                    m.lane = other.lane + 1
            }
        }
        return out.map(m => m.lane < 6 ? m : Object.assign(m, { lane: -1 }))
    }
    readonly property int lanes: places.reduce((m, p) => Math.max(m, p.lane + 1), 0)
    readonly property real floorY: lanes * laneHeight + (lanes > 0 ? 10 : 22) + barsHeight

    property int hovered: -1
    property int picked: -1
    readonly property int shown: activeFocus ? picked : hovered

    function say(i) {
        if (i < 0 || i >= n)
            return ""
        const y = all[i]
        return y.seconds < 3600 ? qsTr("%1: not played").arg(y.year) : qsTr("%1: %2").arg(y.year).arg(PeopleWords.hoursLong(y.seconds))
    }

    implicitHeight: floorY + 24
    activeFocusOnTab: hasYears

    Accessible.role: Accessible.Chart
    Accessible.name: qsTr("Hours by year")
    Accessible.description: shown >= 0 ? say(shown) : all.filter(y => y.seconds >= 3600).map((y, i) => qsTr("%1: %2").arg(y.year).arg(PeopleWords.hoursLong(y.seconds))).join(". ")

    onActiveFocusChanged: picked = activeFocus ? n - 1 : -1
    onPickedChanged: if (activeFocus && picked >= 0) line.Accessible.announce(say(picked))

    readonly property bool padArrows: true
    Keys.onLeftPressed: event => {
        event.accepted = picked > 0
        if (event.accepted)
            picked--
    }
    Keys.onRightPressed: event => {
        event.accepted = picked < n - 1
        if (event.accepted)
            picked++
    }

    FontMetrics {
        id: measure
        font.family: Theme.fontUi
        font.pixelSize: 12
    }
    HoverHandler {
        onPointChanged: line.hovered = hovered && line.slot > 0 && point.position.y > line.floorY - line.barsHeight - 20 ? Math.max(0, Math.min(line.n - 1, Math.floor(point.position.x / line.slot))) : -1
        onHoveredChanged: if (!hovered) line.hovered = -1
    }

    // The years.
    Repeater {
        model: line.hasYears ? line.all : []

        Item {
            id: year
            required property var modelData
            required property int index

            readonly property bool lit: line.shown === index
            readonly property real tall: modelData.seconds > 0 ? Math.max(4, Math.round(line.barsHeight * modelData.seconds / line.peak)) : 2

            x: index * line.slot
            width: line.slot
            height: line.implicitHeight

            Rectangle {
                id: bar
                x: line.gap / 2
                width: parent.width - line.gap
                y: line.floorY - height
                height: year.tall * grow
                radius: Math.min(4, width / 3, height / 2)
                opacity: year.modelData.seconds > 0 ? 1 : 0.35

                property real grow: 1
                NumberAnimation on grow {
                    running: !Theme.reduceMotion
                    from: 0.1
                    to: 1
                    duration: 420 + year.index * 26
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Theme.emphasized
                }
                gradient: Gradient {
                    GradientStop { position: 0; color: year.modelData.seconds > 0 ? (year.lit ? Qt.lighter(line.tone, 1.12) : line.tone) : Theme.line }
                    GradientStop { position: 1; color: year.modelData.seconds > 0 ? Theme.mix(line.toneDeep, Theme.window, year.lit ? 0.3 : 0.62) : Theme.line }
                }
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                y: bar.y - height - 4
                visible: year.lit && year.modelData.seconds >= 3600
                text: PeopleWords.hours(year.modelData.seconds)
                role: "strong"
                tabular: true
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                y: line.floorY + 6
                // Every year while there is room for it, else every second or fourth, counted back from now.
                visible: year.lit || (line.n - 1 - year.index) % (line.slot >= 34 ? 1 : line.slot >= 17 ? 2 : 4) === 0
                text: line.slot >= 34 ? year.modelData.year : "'" + String(year.modelData.year).slice(2)
                role: "caption"
                tabular: true
                color: year.lit ? Theme.text : Theme.textDim
            }
        }
    }

    // The firsts, over the years they fell in.
    Repeater {
        model: line.places

        Item {
            id: mark
            required property var modelData
            required property int index

            readonly property real wordsY: (line.lanes - 1 - modelData.lane) * line.laneHeight
            visible: modelData.lane >= 0

            Rectangle {
                x: Math.round(mark.modelData.x)
                y: mark.wordsY + 9
                width: 1
                height: line.floorY - y
                color: Theme.alpha(Theme.text, over.hovered ? 0.6 : 0.2)
            }
            Rectangle {
                x: mark.modelData.back ? mark.modelData.x - width + 1 : mark.modelData.x
                y: mark.wordsY
                width: mark.modelData.width
                height: 20
                radius: 5
                color: over.hovered ? Theme.hover : Theme.window

                Row {
                    x: 5
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 5

                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: mark.modelData.about.icon
                        size: 12
                        color: line.tone
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: mark.modelData.about.label
                        role: "small"
                        color: over.hovered ? Theme.text : Theme.textMuted
                    }
                }
                HoverHandler { id: over }
                Tip {
                    text: line.byMonth ? PeopleWords.month(mark.modelData.at) : PeopleWords.day(mark.modelData.at)
                    shown: over.hovered
                }
            }
        }
    }

    FocusRing {
        visible: line.activeFocus
        anchors.margins: -6
    }
}
