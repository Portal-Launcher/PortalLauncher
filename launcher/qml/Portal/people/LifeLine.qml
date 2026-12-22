import QtQuick
import Portal
import "PeopleWords.js" as PeopleWords

// A life in Minecraft as one picture: a bar for every year on one ground, the fullest year named. Under it stand the
// firsts, as things, each with when it was; pointing at one shows its year. Read the years with the pointer or the
// arrow keys.
Column {
    id: line

    property var years: ({})           // { "2019": seconds }
    property var firsts: []            // [{ key, at }]
    property real total: 0            // all of the hours, also those without a year
    property real since: 0
    property color tone: Theme.accent
    property bool byMonth: false       // strangers get the month of a date, not the day

    readonly property int now: new Date().getFullYear()
    readonly property var marks: firsts.map(f => ({ key: f.key, at: f.at, year: new Date(f.at).getFullYear(), about: PeopleWords.first(f.key) }))
                                       .filter(f => f.about !== null && f.at > 0).sort((a, b) => a.at - b.at)
    readonly property var all: {
        const keys = Object.keys(years).map(Number).filter(y => years[y] > 0)
        const first = Math.min(now, since > 0 ? new Date(since).getFullYear() : now, ...keys, ...marks.map(m => m.year))
        const out = []
        for (let y = first; y <= now; y++)
            out.push({ year: y, seconds: years[y] || 0 })
        return out
    }
    readonly property int n: all.length
    readonly property real peak: all.reduce((m, y) => Math.max(m, y.seconds), 1)
    readonly property int fullest: all.findIndex(y => y.seconds === peak)
    readonly property bool hasYears: Object.keys(years).length > 0

    // Rounded ones never add up exactly, so little is not worth a word.
    readonly property real rest: Math.floor(total / 3600) - Math.floor(Object.values(years).reduce((sum, s) => sum + s, 0) / 3600)

    property int hovered: -1
    property int picked: -1
    property int pointed: -1           // the year of the first under the pointer
    readonly property int shown: plot.activeFocus ? picked : hovered >= 0 ? hovered : pointed

    function say(i) {
        if (i < 0 || i >= n)
            return ""
        const y = all[i]
        return y.seconds < 3600 ? qsTr("%1: not played").arg(y.year) : qsTr("%1: %2").arg(y.year).arg(PeopleWords.hoursLong(y.seconds))
    }

    spacing: 0

    Item {
        id: plot
        readonly property int barsHeight: 112
        readonly property int floorY: barsHeight + 26
        // Whole pixels, so every bar is as sharp as the next. A short life does not get bars like doors.
        readonly property real slot: line.n > 0 ? Math.min(92, width / line.n) : width
        readonly property int wide: Math.max(3, Math.round(slot - Math.max(2, Math.min(10, slot * 0.16))))

        visible: line.hasYears
        width: parent.width
        height: floorY + 26
        activeFocusOnTab: visible

        Accessible.role: Accessible.Chart
        Accessible.name: qsTr("Hours by year")
        Accessible.description: line.shown >= 0 ? line.say(line.shown) : line.all.filter(y => y.seconds >= 3600).map(y => qsTr("%1: %2").arg(y.year).arg(PeopleWords.hoursLong(y.seconds))).join(". ")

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

        HoverHandler {
            onPointChanged: {
                const i = Math.floor(point.position.x / plot.slot)
                line.hovered = hovered && i >= 0 && i < line.n ? i : -1
            }
            onHoveredChanged: if (!hovered) line.hovered = -1
        }

        Repeater {
            model: line.hasYears ? line.all : []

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
                    id: bar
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
                    // Over its own bar, and never past the ends of the row.
                    x: Math.max(-year.x, Math.min(plot.width - year.x - width, (year.width - width) / 2))
                    y: bar.y - height - 5
                    visible: year.said && (year.modelData.seconds >= 3600 || year.lit)
                    text: year.modelData.seconds < 3600 ? qsTr("Not played") : qsTr("%1 hours").arg(PeopleWords.hours(year.modelData.seconds))
                    role: "strong"
                    tabular: true
                }
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: plot.floorY + 8
                    // Every year while there is room for it, else every second or fourth, counted back from now.
                    visible: year.lit || (line.n - 1 - year.index) % (plot.slot >= 42 ? 1 : plot.slot >= 21 ? 2 : 4) === 0
                    text: plot.slot >= 42 ? year.modelData.year : "'" + String(year.modelData.year).slice(2)
                    font.family: Theme.fontMono
                    font.pixelSize: 11
                    color: year.lit ? Theme.text : Theme.textMuted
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

    Label {
        objectName: "lifeRest"
        visible: line.hasYears && line.rest >= Math.max(1, line.total / 3600 * (line.byMonth ? 0.1 : 0.01))
        width: parent.width
        topPadding: 10
        text: visible ? qsTr("%1 more from before Portal kept dates").arg(PeopleWords.hoursLong(line.rest * 3600)) : ""
        role: "small"
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }

    Item { width: 1; height: 22; visible: line.hasYears && line.marks.length > 0 }

    Grid {
        id: shelf
        objectName: "personFirsts"
        visible: line.marks.length > 0
        width: parent.width
        columns: Math.max(1, Math.min(4, Math.floor((width + 16) / 186)))
        columnSpacing: 16
        rowSpacing: 14

        Repeater {
            model: line.marks

            Item {
                id: first
                required property var modelData

                width: Math.floor((shelf.width - (shelf.columns - 1) * shelf.columnSpacing) / shelf.columns)
                height: 48

                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("%1, %2").arg(modelData.about.label).arg(when.text)

                Image {
                    id: thing
                    width: 48
                    height: 48
                    source: "../images/firsts/" + first.modelData.key + ".webp"
                    sourceSize: Qt.size(160, 160)
                    mipmap: true
                    asynchronous: true
                    scale: over.hovered && !Theme.reduceMotion ? 1.12 : 1
                    Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
                }
                Column {
                    anchors.left: thing.right
                    anchors.leftMargin: 10
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1

                    Label {
                        width: parent.width
                        text: first.modelData.about.label
                        role: "strong"
                    }
                    Label {
                        id: when
                        width: parent.width
                        text: line.byMonth ? PeopleWords.month(first.modelData.at) : PeopleWords.day(first.modelData.at)
                        role: "small"
                        color: Theme.textMuted
                    }
                }
                HoverHandler {
                    id: over
                    onHoveredChanged: line.pointed = hovered ? line.all.findIndex(y => y.year === first.modelData.year) : -1
                }
            }
        }
    }
}
