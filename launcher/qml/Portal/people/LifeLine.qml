import QtQuick
import Portal
import Portal.Backend
import "PeopleWords.js" as PeopleWords

// A life in Minecraft as one picture: a bar for every year on one ground, the fullest named. A life of under three years
// is told by the month, as far as the months are known; with fewer than three bars there is no picture, and the firsts
// carry it. Under it stand the firsts, with their day: pointing at one shows its bar, and pointing at a bar lifts its firsts.
// Read the bars with the pointer or the arrow keys. Where the bars leave half the width free, the firsts stand beside them.
Item {
    id: line

    property var years: ({})           // { "2019": seconds }
    property var months: ({})          // { "24303": seconds }, year * 12 + month from 0; only your own record has them
    property var firsts: []            // [{ key, at }]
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
    // Only where these are the player's own numbers: a bar and a first can be pressed, and a first says where it was. That
    // stands in no profile and on no server, so nobody else can be told it by this.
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
    function pressFirst(at) {
        const from = new Date(at)
        from.setHours(0, 0, 0, 0)
        const to = new Date(from.getTime())
        to.setDate(to.getDate() + 1)
        opened(PeopleWords.day(at), from.getTime(), to.getTime(), 0)
    }

    readonly property int now: new Date().getFullYear()
    readonly property var marks: firsts.map(f => ({ key: f.key, at: f.at, about: PeopleWords.first(f.key) })).filter(f => f.about !== null && f.at > 0).sort((a, b) => a.at - b.at)
    readonly property var played: Object.keys(years).map(Number).filter(y => years[y] > 0)
    readonly property int firstYear: Math.min(now, since > 0 ? new Date(since).getFullYear() : now, ...played, ...marks.map(m => new Date(m.at).getFullYear()))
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
            const tick = day.toLocaleDateString(Qt.locale(), "MMM")
            out.push({ at: m, seconds: months[m] || 0, name: day.toLocaleDateString(Qt.locale(), "MMMM yyyy"), tick: tick, brief: tick, year: out.length === 0 || m % 12 === 0 ? String(day.getFullYear()) : "" })
        }
        return out.length < 3 ? [] : out
    }
    readonly property int n: all.length
    readonly property real peak: all.reduce((m, y) => Math.max(m, y.seconds), 1)
    readonly property int fullest: all.findIndex(y => y.seconds === peak)

    property int hovered: -1
    property int picked: -1
    property int pointed: -1           // the bar of the first under the pointer
    readonly property int shown: plot.activeFocus ? picked : hovered >= 0 ? hovered : pointed

    function barOf(at) {
        const day = new Date(at)
        const which = byYear ? day.getFullYear() : day.getFullYear() * 12 + day.getMonth()
        return all.findIndex(y => y.at === which)
    }
    function say(i) {
        if (i < 0 || i >= n)
            return ""
        const y = all[i]
        return y.seconds < 60 ? qsTr("%1: not played").arg(y.name) : qsTr("%1: %2").arg(y.name).arg(PeopleWords.hoursLong(y.seconds))
    }

    readonly property int across: n > 0 ? Math.round((n - 1) * plot.slot) + plot.wide : 0
    readonly property bool beside: n > 0 && marks.length > 1 && width >= 900 && width - across >= 440

    implicitHeight: beside ? Math.max(plot.height, shelf.y + shelf.height) : (plot.visible ? plot.height : 0) + (shelf.visible ? shelf.height + (plot.visible ? 22 : 0) : 0)

    Item {
        id: plot
        // Beside the firsts, both end on one line.
        readonly property int barsHeight: line.beside ? Math.max(line.barsHeight, Math.min(170, shelf.height - (line.byYear ? 26 : 40))) : line.barsHeight
        readonly property int floorY: barsHeight + 26
        // Whole pixels, so every bar is as sharp as the next. A short life does not get bars like doors.
        readonly property real slot: line.n > 0 ? Math.min(line.byYear ? 92 : 62, (line.barsWidth > 0 ? line.barsWidth : line.width) / line.n) : line.width
        readonly property int wide: Math.max(3, Math.round(slot - Math.max(2, Math.min(10, slot * 0.16))))
        // A name under every bar while there is room for it, else under every second or fourth, counted back from now.
        readonly property int every: slot >= (line.byYear ? 42 : 34) ? 1 : slot >= 21 ? 2 : 4

        visible: line.n > 0
        width: line.beside ? line.across : line.width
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
            return floorY - (tall > 0 ? Math.max(4, Math.round(barsHeight * tall / line.peak)) : 0)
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
                readonly property int tall: modelData.seconds > 0 ? Math.max(4, Math.round(plot.barsHeight * modelData.seconds / line.peak)) : 0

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
                    font.family: Theme.fontMono
                    font.pixelSize: 11
                    color: year.lit ? Theme.text : Theme.textMuted
                }
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: plot.floorY + 23
                    visible: text.length > 0
                    text: year.modelData.year
                    font.family: Theme.fontMono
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

    Grid {
        id: shelf
        objectName: "personFirsts"
        visible: line.marks.length > 0
        x: line.beside ? line.across + 48 : 0
        y: line.beside ? 26 : plot.visible ? plot.height + 22 : 0
        width: Math.min(line.width - x, line.beside ? 520 : line.width)
        columns: Math.max(1, Math.min(line.beside ? 2 : 4, Math.floor((width + 16) / 186)))
        columnSpacing: 16
        rowSpacing: 14

        Repeater {
            model: line.marks

            Item {
                id: first
                objectName: "first-" + modelData.key
                required property var modelData
                readonly property int bar: line.barOf(modelData.at)
                // Held up by the pointer, or by the bar it belongs to.
                readonly property bool lifted: over.hovered || activeFocus || bar >= 0 && bar === line.shown

                // Where it was: { name, pack }, when that is known on this PC.
                readonly property var place: line.own && line.player.length > 0 && Evenings.revision >= 0 ? Evenings.firstAt(line.player, modelData.key, modelData.at) : ({})

                width: Math.floor((shelf.width - (shelf.columns - 1) * shelf.columnSpacing) / shelf.columns)
                height: there.visible ? 60 : 40

                activeFocusOnTab: true
                onActiveFocusChanged: attend(activeFocus)
                function attend(on) {
                    line.pointed = on ? bar : -1
                    if (on)
                        line.hold(modelData.key)
                    else if (linger.key === modelData.key)
                        line.hold("")
                }

                Keys.onReturnPressed: if (line.own) line.pressFirst(modelData.at)
                Keys.onEnterPressed: if (line.own) line.pressFirst(modelData.at)
                Keys.onSpacePressed: if (line.own) line.pressFirst(modelData.at)
                Accessible.role: line.own ? Accessible.Button : Accessible.StaticText
                Accessible.name: there.visible ? qsTr("%1, %2, %3").arg(modelData.about.label).arg(when.text).arg(there.text) : qsTr("%1, %2").arg(modelData.about.label).arg(when.text)
                Accessible.onPressAction: if (line.own) line.pressFirst(modelData.at)
                TapHandler {
                    enabled: line.own
                    onTapped: line.pressFirst(first.modelData.at)
                }

                FocusRing {
                    visible: first.activeFocus
                    anchors.margins: -4
                }

                Column {
                    width: parent.width
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1

                    Label {
                        width: parent.width
                        text: first.modelData.about.label
                        role: "strong"
                        color: first.lifted ? line.tone : Theme.text
                        Behavior on color { enabled: !Theme.reduceMotion; ColorAnimation { duration: Theme.fast } }
                    }
                    Label {
                        id: when
                        width: parent.width
                        text: line.byMonth ? PeopleWords.month(first.modelData.at) : PeopleWords.day(first.modelData.at)
                        role: "small"
                        color: first.lifted ? Theme.text : Theme.textMuted
                    }
                    Label {
                        id: there
                        visible: (first.place.name || "").length > 0
                        width: parent.width
                        text: visible ? qsTr("in %1, %2").arg(first.place.name).arg(first.place.pack) : ""
                        role: "small"
                        color: Theme.textDim
                        elide: Text.ElideRight
                    }
                }
                HoverHandler {
                    id: over
                    cursorShape: line.own ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onHoveredChanged: first.attend(hovered)
                }
            }
        }
    }
}
