import QtQuick
import Portal
import Portal.Backend

// Your week: how long you played on each of the last seven days, the total,
// and what you played most. Point at a day, or use the arrow keys, to read it.
FocusScope {
    id: week

    property var days: []
    property int total: 0
    property int previous: 0
    // The instance played most this week: { instanceId, seconds }.
    property var favorite: null

    signal opened(var instance)

    readonly property var topInstance: favorite ? Library.byId(favorite.instanceId) : null
    readonly property int peak: days.reduce((m, d) => Math.max(m, d.seconds), 0)
    // The day being read, -1 for the week as a whole.
    property int picked: -1
    readonly property int shown: chart.activeFocus ? picked : hovered
    property int hovered: -1

    function span(seconds) {
        const minutes = Math.round(seconds / 60)
        if (minutes < 60)
            return qsTr("%1 min").arg(minutes)
        const h = Math.floor(minutes / 60)
        const m = minutes % 60
        return m === 0 ? qsTr("%1 h").arg(h) : qsTr("%1 h %2 min").arg(h).arg(m)
    }

    function dayName(day, format) {
        return Qt.locale().dayName(new Date(day).getDay(), format)
    }

    readonly property string summary: {
        if (shown >= 0 && shown < days.length) {
            const d = days[shown]
            const name = shown === days.length - 1 ? qsTr("Today") : dayName(d.day, Locale.LongFormat)
            if (d.seconds < 60)
                return qsTr("%1: nothing played").arg(name)
            const inst = d.top ? Library.byId(d.top) : null
            return inst ? qsTr("%1: %2, mostly %3").arg(name).arg(span(d.seconds)).arg(inst.name) : qsTr("%1: %2").arg(name).arg(span(d.seconds))
        }
        if (previous <= 0)
            return qsTr("Played over the last seven days")
        const diff = total - previous
        if (Math.abs(diff) < 300)
            return qsTr("About the same as the week before")
        return diff > 0 ? qsTr("%1 more than the week before").arg(span(diff)) : qsTr("%1 less than the week before").arg(span(-diff))
    }

    implicitHeight: column.height

    Column {
        id: column
        width: parent.width
        spacing: 0

        HomeSection {
            width: parent.width
            title: qsTr("Your week")
        }

        Item { width: 1; height: 4 }

        Label {
            text: week.total >= 60 ? week.span(week.total) : qsTr("Nothing yet")
            role: "display"
        }
        Item { width: 1; height: 2 }
        Label {
            width: parent.width
            text: week.summary
            role: "small"
            color: week.shown >= 0 ? Theme.text : Theme.textMuted
        }

        Item { width: 1; height: 18 }

        Item {
            id: chart
            objectName: "homeWeekChart"
            width: parent.width
            height: 96
            activeFocusOnTab: true

            readonly property real slot: width / 7
            readonly property real barWidth: Math.min(44, slot - 10)

            Accessible.role: Accessible.Chart
            Accessible.name: qsTr("Playtime by day, %1 this week").arg(week.span(week.total))
            Accessible.description: week.summary

            onActiveFocusChanged: week.picked = activeFocus ? week.days.length - 1 : -1
            Keys.onLeftPressed: week.picked = Math.max(0, week.picked - 1)
            Keys.onRightPressed: week.picked = Math.min(week.days.length - 1, week.picked + 1)

            Rectangle {
                y: 71
                width: parent.width
                height: 1
                color: Theme.line
            }

            Repeater {
                model: week.days

                Item {
                    id: day

                    required property var modelData
                    required property int index
                    readonly property bool today: index === week.days.length - 1
                    readonly property bool marked: week.shown === index

                    x: index * chart.slot
                    width: chart.slot
                    height: chart.height

                    HoverHandler {
                        onHoveredChanged: {
                            if (hovered)
                                week.hovered = day.index
                            else if (week.hovered === day.index)
                                week.hovered = -1
                        }
                    }

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 70 - height
                        width: chart.barWidth
                        height: day.modelData.seconds < 60 || week.peak <= 0 ? 3 : Math.max(6, Math.round(66 * day.modelData.seconds / week.peak))
                        radius: 3
                        color: day.modelData.seconds < 60 ? Theme.lineStrong
                             : day.today ? (day.marked ? Theme.accentHover : Theme.accent)
                             : day.marked ? Theme.textDim : Theme.pressed

                        Behavior on color {
                            ColorAnimation { duration: Theme.fast }
                        }
                    }
                    Label {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 80
                        text: week.dayName(day.modelData.day, Locale.ShortFormat)
                        role: "meta"
                        color: day.today || day.marked ? Theme.text : Theme.textDim
                    }
                }
            }

            FocusRing {
                visible: chart.activeFocus
                anchors.margins: -6
            }
        }

        Item { width: 1; height: 14 }

        HomeRow {
            id: most
            objectName: "homeWeekTop"
            visible: week.topInstance !== null
            x: -10
            width: parent.width + 20
            height: 56
            current: activeFocus
            activeFocusOnTab: true
            onActivated: week.opened(week.topInstance)
            Keys.onReturnPressed: activated()
            Keys.onEnterPressed: activated()

            Accessible.role: Accessible.Button
            Accessible.name: week.topInstance ? qsTr("Most played: %1").arg(week.topInstance.name) : ""

            Cover {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                width: 64
                height: 40
                radius: Theme.radiusSm
                source: week.topInstance ? week.topInstance.cover : ""
                decodeSize: Qt.size(128, 72)
            }
            Label {
                x: 86
                y: 10
                width: parent.width - x - 12
                text: week.topInstance ? week.topInstance.name : ""
                role: "strong"
            }
            Label {
                x: 86
                y: 31
                width: parent.width - x - 12
                text: week.favorite ? qsTr("Most played, %1 this week").arg(week.span(week.favorite.seconds)) : ""
                role: "small"
                color: Theme.textMuted
            }
        }
    }
}
