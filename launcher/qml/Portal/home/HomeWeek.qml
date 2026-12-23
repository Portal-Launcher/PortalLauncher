import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// Your week: the total in the display face, a bar for each of the last seven
// days with today marked, and what you played most. Point at a day, or use the
// arrow keys, to see how long you played and in what.
FocusScope {
    id: week

    property var days: []
    property int total: 0
    property int previous: 0
    // The instance played most this week: { instanceId, seconds }.
    property var favorite: null

    signal opened(var instance)
    signal statsRequested()
    property bool statsAvailable: false

    readonly property var topInstance: favorite ? Library.byId(favorite.instanceId) : null
    readonly property int peak: days.reduce((m, d) => Math.max(m, d.seconds), 0)
    // The day being read, -1 for none.
    property int picked: -1
    readonly property int shown: chart.activeFocus ? picked : hovered
    property int hovered: -1
    readonly property int change: total - previous
    readonly property bool notable: previous > 0 && Math.abs(change) >= 300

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

    // What the day is called when it is read: Today, Yesterday, then the weekday.
    function dayTitle(index) {
        if (index === days.length - 1)
            return qsTr("Today")
        if (index === days.length - 2)
            return qsTr("Yesterday")
        return dayName(days[index].day, Locale.LongFormat)
    }

    // The instances played on a day with their names and time, longest first.
    function playedOn(index) {
        if (index < 0 || index >= days.length)
            return []
        const out = []
        for (const p of (days[index].played || [])) {
            const inst = Library.byId(p.instanceId)
            if (inst)
                out.push({ instance: inst, seconds: p.seconds })
        }
        return out
    }

    readonly property string dayText: {
        if (shown < 0 || shown >= days.length)
            return ""
        const d = days[shown]
        if (d.seconds < 60)
            return qsTr("%1: nothing played").arg(dayTitle(shown))
        const names = playedOn(shown).map(p => p.instance.name)
        return names.length > 0 ? qsTr("%1: %2, in %3").arg(dayTitle(shown)).arg(span(d.seconds)).arg(names.join(", ")) : qsTr("%1: %2").arg(dayTitle(shown)).arg(span(d.seconds))
    }

    readonly property string comparison: {
        if (previous <= 0)
            return total < 60 ? qsTr("Nothing played in the last seven days") : qsTr("Played over the last seven days")
        if (!notable)
            return qsTr("About the same as the seven before")
        return change > 0 ? qsTr("%1 more than the seven before").arg(span(change)) : qsTr("%1 less than the seven before").arg(span(-change))
    }

    implicitHeight: column.height

    Column {
        id: column
        width: parent.width
        spacing: 0

        HomeSection {
            width: parent.width
            title: qsTr("Your last seven days")

            // The week is the first page of the whole story.
            Button {
                objectName: "homeStatsLink"
                visible: week.statsAvailable
                size: "sm"
                variant: "ghost"
                text: qsTr("All statistics")
                trailingIconName: "arrow-right"
                onClicked: week.statsRequested()
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
                Accessible.onPressAction: clicked()
            }
        }

        // The large figure is for a week that has one. An empty week is one quiet line.
        Label {
            visible: week.total >= 60
            text: week.span(week.total)
            role: "hero"
            font.pixelSize: 44
            color: Theme.text
            lineHeightMode: Text.FixedHeight
            lineHeight: 50
        }
        Item { width: 1; height: 6 }
        Row {
            spacing: 6

            Icon {
                visible: week.notable
                name: week.change > 0 ? "trending-up" : "trending-down"
                size: 14
                color: week.change > 0 ? Theme.positive : Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: week.comparison
                role: "small"
                color: Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        Item { width: 1; height: week.peak >= 60 ? 20 : 12 }

        Item {
            id: chart
            objectName: "homeWeekChart"
            width: parent.width
            height: floorY + 28
            activeFocusOnTab: true

            readonly property real slot: width / 7
            readonly property real barWidth: Math.min(40, slot - 12)
            // A week with nothing in it keeps its seven days but not the room bars would need.
            readonly property real floorY: week.peak >= 60 ? 84 : 18
            readonly property real reach: floorY - 6
            // How far above itself the page should keep room for, when it scrolls this into view.
            readonly property real revealAbove: card.height + 16
            readonly property color ink: Theme.series[0]
            // A controller's Left and Right read the days too, before moving on past the chart.
            readonly property bool padArrows: true

            Accessible.role: Accessible.Chart
            Accessible.name: qsTr("Playtime by day, %1 in the last seven days").arg(week.span(week.total))
            Accessible.description: week.dayText.length > 0 ? week.dayText : week.comparison

            onActiveFocusChanged: week.picked = activeFocus ? week.days.length - 1 : -1
            // Past the first or last day the key goes on to whatever is beside the chart.
            Keys.onLeftPressed: event => {
                event.accepted = week.picked > 0
                if (event.accepted)
                    week.picked--
            }
            Keys.onRightPressed: event => {
                event.accepted = week.picked < week.days.length - 1
                if (event.accepted)
                    week.picked++
            }

            // A day that was played opens under the chart.
            function press(index) {
                const one = week.days[index]
                if (!one || one.seconds < 60)
                    return
                const from = new Date(one.day)
                const to = new Date(one.day)
                to.setDate(to.getDate() + 1)
                dayPanel.show(week.dayTitle(index), from.getTime(), to.getTime(), one.seconds, chart)
            }
            Keys.onReturnPressed: press(week.picked)
            Keys.onEnterPressed: press(week.picked)
            Keys.onSpacePressed: press(week.picked)
            Accessible.onPressAction: press(week.shown)

            Rectangle {
                y: chart.floorY
                width: parent.width
                height: 1
                color: Theme.line
            }

            Repeater {
                model: week.days

                Item {
                    id: dayBar

                    required property var modelData
                    required property int index
                    readonly property bool today: index === week.days.length - 1
                    readonly property bool marked: week.shown === index
                    readonly property bool empty: modelData.seconds < 60
                    readonly property real barHeight: empty || week.peak <= 0 ? 3 : Math.max(8, Math.round(chart.reach * modelData.seconds / week.peak))

                    x: index * chart.slot
                    width: chart.slot
                    height: chart.height

                    TapHandler { onTapped: chart.press(dayBar.index) }
                    HoverHandler {
                        cursorShape: dayBar.empty ? Qt.ArrowCursor : Qt.PointingHandCursor
                        onHoveredChanged: {
                            if (hovered)
                                week.hovered = dayBar.index
                            else if (week.hovered === dayBar.index)
                                week.hovered = -1
                        }
                    }

                    // The dayBar under the pointer.
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 0
                        width: parent.width - 6
                        height: chart.floorY + 26
                        radius: Theme.radiusSm
                        color: Theme.raised
                        opacity: dayBar.marked ? 1 : 0

                        Behavior on opacity {
                            NumberAnimation { duration: Theme.fast }
                        }
                    }

                    Rectangle {
                        id: bar
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: chart.floorY - height
                        width: chart.barWidth
                        height: dayBar.barHeight
                        topLeftRadius: 4
                        topRightRadius: 4
                        opacity: dayBar.empty || dayBar.today || dayBar.marked ? 1 : 0.62
                        gradient: Gradient {
                            GradientStop { position: 0; color: dayBar.empty ? Theme.lineStrong : Theme.accentText }
                            GradientStop { position: 1; color: dayBar.empty ? Theme.lineStrong : Theme.mix(Theme.window, Theme.accent, 0.5) }
                        }

                        Behavior on height {
                            NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                        }
                        Behavior on opacity {
                            NumberAnimation { duration: Theme.fast }
                        }
                    }

                    Label {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: chart.floorY + 10
                        text: dayBar.today ? qsTr("Today") : week.dayName(dayBar.modelData.day, Locale.ShortFormat)
                        role: "meta"
                        color: dayBar.today ? Theme.accentText : dayBar.marked ? Theme.text : Theme.textDim
                    }
                }
            }

            // Opens above the day being read, kept inside the chart's width.
            Rectangle {
                id: card
                readonly property var rows: week.playedOn(week.shown)
                readonly property var day: week.shown >= 0 && week.shown < week.days.length ? week.days[week.shown] : null
                readonly property int visibleRows: Math.min(3, rows.length)
                readonly property real anchorX: (week.shown + 0.5) * chart.slot
                readonly property real anchorTop: day ? chart.floorY - Math.max(3, Math.min(chart.reach, chart.reach * day.seconds / Math.max(1, week.peak))) : chart.floorY

                objectName: "homeWeekCard"
                z: 5
                width: 236
                height: 14 + 20 + (day && day.seconds < 60 ? 18 : visibleRows * 22 + (rows.length > 3 ? 18 : 0) + 4) + 10
                x: Math.max(0, Math.min(chart.width - width, anchorX - width / 2))
                y: anchorTop - height - 10
                radius: Theme.radius
                color: Theme.surface
                border.width: 1
                border.color: Theme.lineStrong
                opacity: week.shown >= 0 ? 1 : 0
                visible: opacity > 0

                Behavior on opacity {
                    NumberAnimation { duration: Theme.fast }
                }
                Behavior on x {
                    NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic }
                }
                Behavior on y {
                    NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic }
                }

                Label {
                    x: 12
                    y: 12
                    width: parent.width - 24 - timeLabel.width - 8
                    text: card.day ? week.dayTitle(week.shown) : ""
                    role: "strong"
                }
                Label {
                    id: timeLabel
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    y: 12
                    text: card.day && card.day.seconds >= 60 ? week.span(card.day.seconds) : ""
                    role: "strong"
                    tabular: true
                }
                Label {
                    visible: card.day !== null && card.day.seconds < 60
                    x: 12
                    y: 34
                    text: qsTr("Nothing played")
                    role: "small"
                    color: Theme.textDim
                }

                Column {
                    x: 12
                    y: 38
                    width: parent.width - 24
                    visible: card.day !== null && card.day.seconds >= 60

                    Repeater {
                        model: card.rows.slice(0, 3)

                        Item {
                            required property var modelData
                            width: parent.width
                            height: 22

                            Image {
                                id: icon
                                width: 16
                                height: 16
                                anchors.verticalCenter: parent.verticalCenter
                                source: modelData.instance.icon
                                sourceSize: Qt.size(32, 32)
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                            }
                            Label {
                                anchors.left: icon.right
                                anchors.leftMargin: 8
                                anchors.right: spent.left
                                anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.instance.name
                                role: "small"
                            }
                            Label {
                                id: spent
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                text: week.span(modelData.seconds)
                                role: "small"
                                tabular: true
                                color: Theme.textMuted
                            }
                        }
                    }
                    Label {
                        visible: card.rows.length > 3
                        height: 18
                        verticalAlignment: Text.AlignVCenter
                        text: qsTr("and %1 more").arg(card.rows.length - 3)
                        role: "small"
                        color: Theme.textDim
                    }
                }
            }

            FocusRing {
                visible: chart.activeFocus
                anchors.margins: -6
            }
        }

        Item { width: 1; height: dayPanel.shown ? 10 : 0 }
        StatsDay {
            id: dayPanel
            objectName: "homeWeekDay"
            width: parent.width
        }
        Item { width: 1; height: 14 }

        HomeRow {
            id: most
            objectName: "homeWeekTop"
            // A session of a few seconds is not what you played most.
            visible: week.topInstance !== null && week.favorite.seconds >= 60
            x: -10
            width: parent.width + 20
            height: 56
            current: activeFocus
            activeFocusOnTab: true
            onActivated: week.opened(week.topInstance)
            Keys.onReturnPressed: activated()
            Keys.onEnterPressed: activated()
            Keys.onSpacePressed: activated()

            Accessible.role: Accessible.Button
            Accessible.name: week.topInstance ? qsTr("Most played: %1").arg(week.topInstance.name) : ""

            InstanceArt {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                width: 64
                height: 40
                radius: Theme.radiusSm
                instance: week.topInstance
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
                text: week.favorite ? qsTr("Most played, %1 in the last seven days").arg(Format.playtime(week.favorite.seconds)) : ""
                role: "small"
                color: Theme.textMuted
            }
        }
    }
}
