import QtQuick
import Portal
import Portal.Backend
import "PeopleWords.js" as PeopleWords
import "../Dates.js" as Dates

// A life in Minecraft as one picture: a bar for every year on one ground, the fullest named. A life of under three years
// is told by the month, as far as the months are known; with fewer than three bars there is no picture (`any`).
// Read the bars with the pointer or the arrow keys.
Item {
    id: line

    property var years: ({})           // { "2019": seconds }
    property var months: ({})          // { "24303": seconds }, year * 12 + month from 0; only your own record has them
    property real since: 0
    property color tone: Theme.accent
    property int barsHeight: 112
    property real barsWidth: 0         // the most room for the bars, so the firsts can stand beside them; 0 for all
    property string held: ""          // the first somebody stays on, by its key
    // Passing over one is not pointing at it.
    function hold(key) {
        held = ""
        linger.key = key
        if (key.length > 0)
            linger.restart()
        else
            linger.stop()
    }
    Timer {
        id: linger
        property string key: ""
        interval: 180
        onTriggered: line.held = key
    }
    property bool byMonth: false       // strangers get the month of a date, not the day
    // Only where these are the player's own numbers: a bar can be pressed.
    property bool own: false
    property string player: ""
    readonly property alias chart: plot
    signal opened(string title, real from, real to, real seconds)
    function press(i) {
        const bar = all[i]
        if (!own || !bar || bar.seconds < 60)
            return
        const from = byYear ? new Date(bar.at, 0, 1) : new Date(Math.floor(bar.at / 12), bar.at % 12, 1)
        const to = byYear ? new Date(bar.at + 1, 0, 1) : new Date(Math.floor(bar.at / 12), bar.at % 12 + 1, 1)
        opened(bar.name, from.getTime(), to.getTime(), bar.seconds)
    }
    function barAt(point) {
        const i = Math.floor(point.x / plot.slot)
        return i >= 0 && i < n ? i : -1
    }

    readonly property int now: new Date().getFullYear()
    readonly property var played: Object.keys(years).map(Number).filter(y => years[y] > 0)
    readonly property int firstYear: Math.min(now, since > 0 ? new Date(since).getFullYear() : now, ...played)
    readonly property bool byYear: now - firstYear >= 2

    // [{ at: which year or month, seconds, name: how it is said, tick: under the bar, year: a second line under it }]
    readonly property var all: {
        const out = []
        if (byYear) {
            if (played.length === 0)
                return out
            for (let y = firstYear; y <= now; y++)
                out.push({ at: y, seconds: years[y] || 0, name: String(y), tick: String(y), brief: "'" + String(y).slice(2), year: "" })
            return out
        }
        const known = Object.keys(months).map(Number).filter(m => months[m] > 0)
        if (known.length === 0)
            return out
        const today = new Date()
        for (let m = Math.min(...known); m <= today.getFullYear() * 12 + today.getMonth(); m++) {
            const day = new Date(Math.floor(m / 12), m % 12, 1)
            const tick = Dates.say(day, "shortMonth")
            out.push({ at: m, seconds: months[m] || 0, name: Dates.monthTitle(day, true), tick: tick, brief: tick, year: out.length === 0 || m % 12 === 0 ? String(day.getFullYear()) : "" })
        }
        return out.length < 3 ? [] : out
    }
    readonly property int n: all.length
    readonly property bool any: n > 0
    readonly property real peak: all.reduce((m, y) => Math.max(m, y.seconds), 1)
    readonly property int fullest: all.findIndex(y => y.seconds === peak)

    property int hovered: -1
    property int picked: -1
    readonly property int shown: plot.activeFocus ? picked : hovered

    function say(i) {
        if (i < 0 || i >= n)
            return ""
        const y = all[i]
        return y.seconds < 60 ? qsTr("%1: not played").arg(y.name) : qsTr("%1: %2").arg(y.name).arg(PeopleWords.hoursLong(y.seconds))
    }

    implicitHeight: any ? plot.height : 0

    Item {
        id: plot
        readonly property int floorY: line.barsHeight + 26
        // Whole pixels, so every bar is as sharp as the next. A short life does not get bars like doors: they stand further
        // apart, up to the end of the row, and a very short one ends before it.
        readonly property int widest: 112
        readonly property real share: line.width / Math.max(1, line.n)
        readonly property real gap: Math.max(2, Math.min(10, share * 0.16))
        readonly property int wide: Math.max(3, Math.min(widest, Math.floor((line.width + gap) / Math.max(1, line.n) - gap)))
        readonly property real slot: Math.min(160, (line.width - wide) / Math.max(1, line.n - 1))
        // A name under every bar while there is room for it, else under every second or fourth, counted back from now.
        readonly property int every: slot >= (line.byYear ? 42 : 34) ? 1 : slot >= 21 ? 2 : 4

        visible: line.any
        width: line.width
        height: floorY + (line.byYear ? 26 : 40)
        activeFocusOnTab: visible

        // Over its own bar and clear of every other one it is wider than.
        function clearOf(from, to) {
            let tall = 0
            for (let i = 0; i < line.n; i++) {
                const x = Math.round(i * slot)
                if (x < to && x + wide > from)
                    tall = Math.max(tall, line.all[i].seconds)
            }
            return floorY - (tall > 0 ? Math.max(4, Math.round(line.barsHeight * tall / line.peak)) : 0)
        }

        Accessible.role: Accessible.Chart
        Accessible.name: line.byYear ? qsTr("Hours by year") : qsTr("Hours by month")
        Accessible.description: line.shown >= 0 ? line.say(line.shown) : line.all.filter(y => y.seconds >= 3600).map(y => qsTr("%1: %2").arg(y.name).arg(PeopleWords.hoursLong(y.seconds))).join(". ")

        onActiveFocusChanged: line.picked = activeFocus ? line.n - 1 : -1
        Connections {
            target: line
            function onPickedChanged() {
                if (plot.activeFocus && line.picked >= 0)
                    plot.Accessible.announce(line.say(line.picked))
            }
        }

        readonly property bool padArrows: true
        Keys.onLeftPressed: event => {
            event.accepted = line.picked > 0
            if (event.accepted)
                line.picked--
        }
        Keys.onRightPressed: event => {
            event.accepted = line.picked < line.n - 1
            if (event.accepted)
                line.picked++
        }

        Keys.onReturnPressed: line.press(line.picked)
        Keys.onEnterPressed: line.press(line.picked)
        Keys.onSpacePressed: line.press(line.picked)
        Accessible.onPressAction: line.press(line.shown)
        TapHandler {
            enabled: line.own
            onTapped: eventPoint => line.press(line.barAt(eventPoint.position))
        }

        HoverHandler {
            cursorShape: line.own && line.hovered >= 0 && line.all[line.hovered].seconds >= 60 ? Qt.PointingHandCursor : Qt.ArrowCursor
            onPointChanged: line.hovered = hovered ? line.barAt(point.position) : -1
            onHoveredChanged: if (!hovered) line.hovered = -1
        }

        Repeater {
            model: line.all

            Item {
                id: year
                required property var modelData
                required property int index

                readonly property bool lit: line.shown === index
                readonly property bool said: lit || line.shown < 0 && index === line.fullest
                readonly property int tall: modelData.seconds > 0 ? Math.max(4, Math.round(line.barsHeight * modelData.seconds / line.peak)) : 0

                x: Math.round(index * plot.slot)
                // Its hours are wider than a thin bar, and lie over the ones beside it.
                z: said ? 1 : 0
                width: plot.wide
                height: plot.height

                Rectangle {
                    y: plot.floorY - height
                    width: parent.width
                    height: Math.round(year.tall * grow)
                    topLeftRadius: Math.min(4, width / 3, height)
                    topRightRadius: topLeftRadius
                    color: year.said ? line.tone : Theme.mix(line.tone, Theme.window, Theme.dark ? 0.58 : 0.5)
                    Behavior on color { enabled: !Theme.reduceMotion; ColorAnimation { duration: Theme.fast } }

                    property real grow: 1
                    NumberAnimation on grow {
                        running: !Theme.reduceMotion
                        from: 0
                        to: 1
                        duration: 420 + year.index * 26
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: Theme.emphasized
                    }
                }
                Label {
                    // Never past the ends of the row.
                    x: Math.max(-year.x, Math.min(plot.width - year.x - width, (year.width - width) / 2))
                    // Over its own bar while it fits there; over thin bars it goes above every one it lies across.
                    y: !visible ? 0 : (width <= plot.slot + 6 ? plot.floorY - year.tall : plot.clearOf(year.x + x - 4, year.x + x + width + 4)) - height - 5
                    visible: year.said && (year.modelData.seconds >= 3600 || year.lit)
                    text: year.modelData.seconds < 60 ? qsTr("None") : year.modelData.seconds < 3600 ? qsTr("< 1 h") : qsTr("%1 h").arg(PeopleWords.hours(year.modelData.seconds))
                    role: "strong"
                    tabular: true
                }
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: plot.floorY + 8
                    visible: year.lit || (line.n - 1 - year.index) % plot.every === 0
                    text: plot.every === 1 ? year.modelData.tick : year.modelData.brief
                    tabular: true
                    font.pixelSize: 11
                    color: year.lit ? Theme.text : Theme.textMuted
                }
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: plot.floorY + 23
                    visible: text.length > 0
                    text: year.modelData.year
                    tabular: true
                    font.pixelSize: 11
                    color: Theme.textMuted
                }
            }
        }
        Rectangle {
            y: plot.floorY
            width: Math.round((line.n - 1) * plot.slot) + plot.wide
            height: 1
            color: Theme.lineStrong
        }
        FocusRing {
            visible: plot.activeFocus
            anchors.margins: -6
        }
    }
}
