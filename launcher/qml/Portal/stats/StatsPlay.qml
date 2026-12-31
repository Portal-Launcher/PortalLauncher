import QtQuick
import Portal
import Portal.Backend
import "StatsWords.js" as Words

// The play history as the statistics views show it: play time over days, weeks or months, the
// days played over the year, and the hours of the week played in. `play` is Stats.play().
Column {
    id: section

    property var play: ({})
    // The whole library: bars split by the instances played most, with their names under the chart.
    property bool stacked: false
    property real gap: 44
    // What gives each instance its color (tintOf(id)), the same as elsewhere on the page; the series by order when not given.
    property var tinter: null
    // The color of one instance's bars: the one it has on the page of every instance.
    property color tone: Theme.series[0]
    // Whose numbers these are, for what a bar opens; empty for one instance or for everybody.
    property string instanceId: ""
    property string player: ""

    // Kept between visits, the same for every view.
    property string chosen: String(Library.pref("statsRange", "days"))
    // What is drawn: the span chosen, or the next longer one that has play in it when the chosen one has
    // none (an instance last played months ago opens on its months, not on thirty empty days).
    readonly property string range: {
        const order = ["days", "weeks", "months"]
        const played = r => (play[r] || []).some(b => b.seconds >= 60)
        for (let i = Math.max(0, order.indexOf(chosen)); i < order.length; i++) {
            if (played(order[i]))
                return order[i]
        }
        return chosen
    }
    readonly property var buckets: play[range] || []
    readonly property var leaders: stacked && play.leaders ? (play.leaders[range] || []) : []
    readonly property real inRange: buckets.reduce((s, b) => s + b.seconds, 0)
    // Set beside the 30 days before only when the history reaches back over all of them: a history that began
    // inside them would make any span look like more. Weeks are not set beside each other, as this one is not over.
    readonly property bool reachesBack: (play.first || 0) > 0 && buckets.length > 0 && play.first <= buckets[0].start - 30 * 86400000
    readonly property real before: range === "days" && reachesBack ? (play.daysBefore || 0) : -1
    readonly property bool wide: width >= 860

    spacing: gap

    InstancePanel {

        id: timePanel
        framed: true
        objectName: "statsPlayTime"
        width: parent.width
        title: qsTr("Play time")
        spacing: 14

        trailing: Segmented {
            objectName: "statsRange"
            implicitHeight: Theme.controlHeightSm
            value: section.range
            options: [
                { value: "days", label: qsTr("30 days") },
                { value: "weeks", label: qsTr("12 weeks") },
                { value: "months", label: qsTr("12 months") }
            ]
            onPicked: value => {
                section.chosen = value
                barDay.clear()
                Library.setPref("statsRange", value)
            }
            Accessible.name: qsTr("Time span")
        }

        // The total of the span, and how it compares with the span before.
        Row {
            spacing: 10

            Label {
                text: section.inRange >= 60 ? Words.span(section.inRange) : qsTr("Nothing played")
                role: "display"
                tabular: true

            }
            Row {
                id: compareRow
                visible: section.before > 0 && section.inRange >= 60
                spacing: 4
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 2

                readonly property real change: section.inRange - section.before
                readonly property bool notable: Math.abs(change) >= Math.max(600, section.before * 0.1)

                Icon {
                    visible: compareRow.notable
                    name: compareRow.change > 0 ? "trending-up" : "trending-down"
                    size: 13
                    color: compareRow.change > 0 ? Theme.positive : Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    id: compare
                    text: {
                        const what = section.range === "days" ? qsTr("the 30 days before") : qsTr("the 12 weeks before")
                        if (!compareRow.notable)
                            return qsTr("About the same as %1").arg(what)
                        return compareRow.change > 0 ? qsTr("%1 more than %2").arg(Words.span(compareRow.change)).arg(what)
                                                     : qsTr("%1 less than %2").arg(Words.span(-compareRow.change)).arg(what)
                    }
                    role: "small"
                    color: Theme.textMuted
                }
            }
        }

        Item { width: 1; height: 6 }

        StatsBars {
            id: bars
            width: parent.width
            buckets: section.buckets
            kind: section.range
            leaders: section.leaders
            tinter: section.tinter
            tone: section.tone
            emptyText: section.range === "days" ? qsTr("Nothing played in the last 30 days")
                     : section.range === "weeks" ? qsTr("Nothing played in the last 12 weeks") : qsTr("Nothing played in the last 12 months")
            onOpened: (title, from, to, seconds) => barDay.show(title, from, to, seconds, bars)
        }
        StatsDay {
            id: barDay
            objectName: "statsBarDay"
            width: parent.width
            instanceId: section.instanceId
            player: section.player
        }

        // Which color is which instance, for the whole library.
        Flow {
            visible: section.leaders.length > 0
            width: parent.width
            spacing: 16

            Repeater {
                model: section.leaders.concat(section.buckets.some(b => b.parts && b.parts[b.parts.length - 1] > 0) ? [""] : [])

                Row {
                    required property var modelData
                    required property int index
                    readonly property var inst: modelData.length > 0 ? Library.byId(modelData) : null
                    spacing: 6
                    height: 20

                    Rectangle {
                        width: 8
                        height: 8
                        radius: 2
                        anchors.verticalCenter: parent.verticalCenter
                        color: index >= section.leaders.length ? Theme.alpha(Theme.textDim, 0.55)
                             : section.tinter ? section.tinter.tintOf(section.leaders[index], section.leaders) : Theme.series[index % Theme.series.length]
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: parent.modelData.length === 0 ? qsTr("Everything else") : parent.inst ? parent.inst.name : qsTr("A removed instance")
                        role: "small"
                        color: Theme.textMuted
                        width: Math.min(implicitWidth, 220)
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }

    Flow {
        width: parent.width
        spacing: section.gap

        InstancePanel {

            id: daysPanel
            framed: true
            objectName: "statsDaysPlayed"
            width: section.wide ? Math.round((section.width - section.gap) * 0.6) : section.width
            height: section.wide ? Math.max(implicitHeight, whenPanel.implicitHeight) : implicitHeight
            title: qsTr("Days played")
            note: (section.play.daysPlayed || 0) > 0 ? qsTr("%1 in all").arg(Words.days(section.play.daysPlayed)) : ""
            spacing: 12

            StatsCalendar {
                id: calendar
                width: parent.width
                start: section.play.calendarStart || 0
                days: section.play.calendar || []
                firstDay: section.play.firstDay || 1
                since: section.play.first || 0
                tone: section.tone
                onOpened: (title, from, to, seconds) => pressedDay.show(title, from, to, seconds, calendar)
            }
        }

        InstancePanel {

            id: whenPanel
            framed: true
            objectName: "statsWhen"
            width: section.wide ? section.width - section.gap - Math.round((section.width - section.gap) * 0.6) : section.width
            height: section.wide ? Math.max(implicitHeight, daysPanel.implicitHeight) : implicitHeight
            title: qsTr("When you play")
            spacing: 12

            StatsHeat {
                id: heat
                width: parent.width
                hours: section.play.hours || []
                firstDay: section.play.firstDay || 1
                tone: section.tone
                onOpened: (title, slot) => pressedDay.showHour(title, slot, heat)
            }
        }
        // Under both of them, as wide as the page: one day at a time.
        StatsDay {
            id: pressedDay
            objectName: "statsPressedDay"
            width: section.width
            instanceId: section.instanceId
            player: section.player
        }
    }
}
