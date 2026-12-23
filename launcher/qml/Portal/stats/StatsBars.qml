import QtQuick
import QtQuick.Shapes
import Portal
import Portal.Backend
import "StatsWords.js" as Words

// Play time over days, weeks or months: a bar for each, the current one marked, a line at the
// average, and hours along the side. With leaders each bar is split by the instances played most
// (in the series colors, the rest in a quiet tone). Point at a bar, or use the arrow keys, to read it.
FocusScope {
    id: chart

    // [{ start, seconds, parts, played, more }], oldest first; the last is the current one.
    property var buckets: []
    // days, weeks or months
    property string kind: "days"
    // Instance ids the parts of each bar belong to, in order; empty for one instance.
    property var leaders: []
    // What gives each instance its color (tintOf(id)), so it has one color across a page; the series by order when not.
    property var tinter: null
    // The color of the bars of one instance.
    property color tone: Theme.series[0]
    // With nothing played in the span that is now, no bar stands for now: all are drawn full.
    readonly property bool nowEmpty: !endsNow || buckets.length > 0 && (buckets[buckets.length - 1].seconds || 0) < 60
    property real barsHeight: 132
    // Off for a time that is over: its last bar is not the current one.
    property bool endsNow: true
    property string emptyText: qsTr("Nothing played in this time")
    // A bar with something in it was pressed: it is told what it is called, from when to when it goes, and what it holds.
    signal opened(string title, real from, real to, real seconds)
    function press(index) {
        const b = buckets[index]
        if (!b || b.seconds < 60)
            return
        const end = new Date(b.start)
        if (kind === "days")
            end.setDate(end.getDate() + 1)
        else if (kind === "weeks")
            end.setDate(end.getDate() + 7)
        else
            end.setMonth(end.getMonth() + 1)
        opened(Words.bucketTitle(kind, b.start, endsNow && index === n - 1), b.start, end.getTime(), b.seconds)
    }
    function indexAt(point) {
        const i = slot > 0 ? Math.floor(point.x / slot) : -1
        return i >= 0 && i < n && point.y <= barsHeight + 22 ? i : -1
    }

    readonly property bool stacked: leaders.length > 0
    readonly property int n: buckets.length
    readonly property real peak: buckets.reduce((m, b) => Math.max(m, b.seconds), 0)
    // The average of the buckets before the current one, which is not over yet.
    readonly property real average: {
        if (n < 2)
            return 0
        let sum = 0
        for (let i = 0; i < n - 1; i++)
            sum += buckets[i].seconds
        return sum / (n - 1)
    }
    // A round step for the lines along the side, two to four of them under the peak.
    readonly property real step: {
        const top = Math.max(peak, average)
        const steps = [900, 1800, 3600, 7200, 10800, 18000, 36000, 72000, 108000, 180000, 360000, 720000, 1800000]
        for (const s of steps) {
            if (top / s <= 3.2)
                return s
        }
        return steps[steps.length - 1]
    }
    readonly property real scaleTop: Math.max(step, Math.ceil(Math.max(peak, average) / step) * step)
    readonly property bool empty: peak < 60

    property int hovered: -1
    property int picked: -1
    // Set while focus arrives: the screen reader is saying the chart's name and description then, so the
    // first pick is not announced over it.
    property bool entering: false
    readonly property int shown: plot.activeFocus ? picked : hovered

    readonly property real axisWidth: 46
    readonly property real slot: n > 0 ? (width - axisWidth) / n : 0
    readonly property real barWidth: Math.max(3, Math.min(28, Math.round(slot * (n > 20 ? 0.62 : 0.56))))

    function colorOf(part) {
        if (!stacked)
            return tone
        if (part >= leaders.length)
            return Theme.alpha(Theme.textDim, 0.55)
        return tinter ? tinter.tintOf(leaders[part], leaders) : Theme.series[part % Theme.series.length]
    }

    function nameOf(id) {
        const inst = Library.byId(id)
        return inst ? inst.name : qsTr("A removed instance")
    }

    function summaryOf(index) {
        if (index < 0 || index >= n)
            return ""
        const b = buckets[index]
        const title = Words.bucketTitle(kind, b.start, endsNow && index === n - 1)
        if (b.seconds < 60)
            return qsTr("%1: nothing played").arg(title)
        const names = (b.played || []).map(p => nameOf(p.instanceId))
        return stacked && names.length > 0 ? qsTr("%1: %2, in %3").arg(title).arg(Words.span(b.seconds)).arg(names.join(", "))
                                           : qsTr("%1: %2").arg(title).arg(Words.span(b.seconds))
    }

    function labelAt(index) {
        // A Repeater can still ask for a bar of the list before, for a moment, when the list changes.
        const b = buckets[index]
        if (!b)
            return ""
        const last = index === n - 1
        if (kind === "days") {
            if (last)
                return qsTr("Today")
            return (n - 1 - index) % 7 === 0 ? Words.date(b.start) : ""
        }
        if (kind === "weeks")
            return (n - 1 - index) % 3 === 0 ? Words.date(b.start) : ""
        if (slot < 30 && (n - 1 - index) % 2 !== 0)
            return ""
        return Words.shortMonth(b.start)
    }

    implicitHeight: barsHeight + 26
    activeFocusOnTab: false

    Item {
        id: plot
        objectName: "statsBars"
        width: parent.width
        height: chart.barsHeight + 26
        activeFocusOnTab: true
        focus: true

        readonly property real floorY: chart.barsHeight
        readonly property real reach: floorY - 8

        Accessible.role: Accessible.Chart
        Accessible.name: chart.kind === "days" ? qsTr("Play time by day") : chart.kind === "weeks" ? qsTr("Play time by week") : qsTr("Play time by month")
        Accessible.description: chart.shown >= 0 ? chart.summaryOf(chart.shown)
                                                 : chart.empty ? chart.emptyText : qsTr("Average %1").arg(Words.span(chart.average))

        onActiveFocusChanged: {
            chart.entering = true
            chart.picked = activeFocus ? chart.n - 1 : -1
            chart.entering = false
        }
        // A screen reader hears each bar as it is reached, not only when it asks.
        Connections {
            target: chart
            function onPickedChanged() {
                if (chart.picked >= 0 && plot.activeFocus && !chart.entering)
                    plot.Accessible.announce(chart.summaryOf(chart.picked))
            }
        }
        // The arrows read the chart, and let go at its ends so a controller moves on from there.
        readonly property bool padArrows: true
        Keys.onLeftPressed: event => {
            event.accepted = chart.picked > 0
            if (event.accepted)
                chart.picked--
        }
        Keys.onRightPressed: event => {
            event.accepted = chart.picked < chart.n - 1
            if (event.accepted)
                chart.picked++
        }
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Home)
                chart.picked = 0
            else if (event.key === Qt.Key_End)
                chart.picked = chart.n - 1
            else
                return
            event.accepted = true
        }

        // Enter, Space and a controller's A open what the bar stands for, as a press does.
        Keys.onReturnPressed: chart.press(chart.picked)
        Keys.onEnterPressed: chart.press(chart.picked)
        Keys.onSpacePressed: chart.press(chart.picked)
        Accessible.onPressAction: chart.press(chart.shown)
        TapHandler { onTapped: eventPoint => chart.press(chart.indexAt(eventPoint.position)) }

        HoverHandler {
            id: hover
            cursorShape: chart.hovered >= 0 && chart.buckets[chart.hovered] && chart.buckets[chart.hovered].seconds >= 60 ? Qt.PointingHandCursor : Qt.ArrowCursor
            onPointChanged: if (hovered) chart.hovered = chart.indexAt(point.position)
            onHoveredChanged: if (!hovered) chart.hovered = -1
        }

        // The lines along the side, at round hours.
        Repeater {
            model: chart.empty ? 0 : Math.round(chart.scaleTop / chart.step)

            Item {
                required property int index
                readonly property real value: (index + 1) * chart.step
                y: plot.floorY - Math.round(plot.reach * value / chart.scaleTop)
                width: plot.width
                height: 1

                Rectangle {
                    width: plot.width - chart.axisWidth
                    height: 1
                    color: Theme.line
                }
                Label {
                    // Steps aside for the average when the two would touch.
                    visible: chart.empty || chart.average < 60
                             || Math.abs(plot.reach * (parent.value - chart.average) / chart.scaleTop) > 16
                    x: plot.width - chart.axisWidth + 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: Words.spanShort(parent.value)
                    // Hours as they are written, 9 h, not in the capitals of the day names.
                    role: "caption"
                    color: Theme.textDim
                    tabular: true
                }
            }
        }

        Rectangle {
            y: plot.floorY
            width: plot.width - chart.axisWidth
            height: 1
            color: Theme.lineStrong
        }

        Repeater {
            model: chart.buckets

            Item {
                id: column

                required property var modelData
                required property int index
                readonly property bool current: index === chart.n - 1
                readonly property bool marked: chart.shown === index
                readonly property bool dimmed: chart.shown >= 0 && !marked
                readonly property real full: modelData.seconds < 60 || chart.scaleTop <= 0 ? 0 : Math.max(3, plot.reach * modelData.seconds / chart.scaleTop)
                property real grown: 0

                x: index * chart.slot
                width: chart.slot
                height: plot.height
                Component.onCompleted: grown = 1

                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.max(chart.barWidth + 8, parent.width - 2)
                    height: plot.floorY + 4
                    radius: Theme.radiusSm
                    color: Theme.raised
                    opacity: column.marked ? 1 : 0

                    Behavior on opacity {
                        NumberAnimation { duration: Theme.fast }
                    }
                }

                // An empty bucket keeps a stub, so the days are still counted out.
                Rectangle {
                    visible: column.modelData.seconds < 60
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: plot.floorY - 2
                    width: chart.barWidth
                    height: 2
                    radius: 1
                    color: Theme.lineStrong
                }

                Item {
                    id: bar
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: chart.barWidth
                    height: column.full * column.grown
                    y: plot.floorY - height
                    opacity: column.dimmed ? 0.45 : 1

                    Behavior on height {
                        NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                    }
                    Behavior on opacity {
                        NumberAnimation { duration: Theme.fast }
                    }

                    // One piece per part, bottom up; the top one rounded. A single instance is one piece in the
                    // series color, full for the current bucket and lighter for the rest, as on Home.
                    Repeater {
                        model: chart.stacked ? column.modelData.parts : [column.modelData.seconds]

                        Rectangle {
                            required property var modelData
                            required property int index
                            readonly property var parts: chart.stacked ? column.modelData.parts : [column.modelData.seconds]
                            readonly property real below: {
                                let s = 0
                                for (let i = 0; i < index; i++)
                                    s += parts[i]
                                return s
                            }
                            readonly property bool isTop: {
                                for (let i = index + 1; i < parts.length; i++) {
                                    if (parts[i] > 0)
                                        return false
                                }
                                return true
                            }
                            readonly property real share: column.modelData.seconds > 0 ? modelData / column.modelData.seconds : 0
                            visible: modelData > 0
                            width: bar.width
                            height: Math.max(0, Math.round(bar.height * share) - (isTop ? 0 : 1))
                            y: bar.height - Math.round(bar.height * (below + modelData) / Math.max(1, column.modelData.seconds))
                            topLeftRadius: isTop ? Math.min(4, width / 2) : 0
                            topRightRadius: isTop ? Math.min(4, width / 2) : 0
                            color: chart.stacked ? chart.colorOf(index)
                                 : column.current || column.marked || chart.nowEmpty ? chart.tone
                                 : Theme.alpha(chart.tone, 0.5)

                            Behavior on color {
                                ColorAnimation { duration: Theme.fast }
                            }
                        }
                    }
                }

                Label {
                    readonly property string words: chart.labelAt(column.index)
                    visible: words.length > 0
                    // Kept inside the chart at both ends.
                    x: Math.max(-column.x, Math.min(plot.width - chart.axisWidth - column.x - width, (parent.width - width) / 2))
                    y: plot.floorY + 9
                    text: words
                    role: "meta"
                    color: column.current && chart.kind === "days" ? Theme.text : column.marked ? Theme.text : Theme.textDim
                }
            }
        }

        // The average, dashed, with its value at the side.
        Shape {
            visible: !chart.empty && chart.average >= 60
            y: plot.floorY - Math.round(plot.reach * chart.average / chart.scaleTop)
            width: plot.width - chart.axisWidth
            height: 1
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                strokeColor: Theme.alpha(Theme.text, 0.55)
                strokeWidth: 1
                strokeStyle: ShapePath.DashLine
                dashPattern: [3, 3]
                fillColor: "transparent"
                startX: 0
                startY: 0.5
                PathLine { x: plot.width - chart.axisWidth; y: 0.5 }
            }
        }
        Rectangle {
            visible: !chart.empty && chart.average >= 60
            x: plot.width - chart.axisWidth + 4
            y: plot.floorY - Math.round(plot.reach * chart.average / chart.scaleTop) - height / 2
            width: avgLabel.implicitWidth + 8
            height: 16
            radius: 4
            color: Theme.alpha(Theme.text, 0.1)

            Label {
                id: avgLabel
                anchors.centerIn: parent
                text: qsTr("avg")
                role: "meta"
                color: Theme.textMuted
            }
        }

        Label {
            visible: chart.empty
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.horizontalCenterOffset: -chart.axisWidth / 2
            y: plot.floorY - 34
            text: chart.emptyText
            role: "small"
            color: Theme.textDim
        }

        // Opens above the bar being read, kept inside the chart.
        Rectangle {
            id: card
            readonly property var bucket: chart.shown >= 0 && chart.shown < chart.n ? chart.buckets[chart.shown] : null
            readonly property var rows: bucket && chart.stacked ? (bucket.played || []) : []
            readonly property int visibleRows: Math.min(4, rows.length)
            readonly property real anchorX: (chart.shown + 0.5) * chart.slot
            readonly property real barTop: bucket ? plot.floorY - Math.max(3, plot.reach * bucket.seconds / Math.max(1, chart.scaleTop)) : plot.floorY

            z: 5
            width: 248
            height: 12 + 20 + (bucket && bucket.seconds >= 60 && visibleRows > 0 ? 6 + visibleRows * 22 + ((bucket.more || 0) + rows.length > 4 ? 18 : 0) : 0) + 12
            x: Math.max(0, Math.min(plot.width - width, anchorX - width / 2))
            // Over the bar when there is room, else beside the top of the chart.
            y: Math.max(-height - 6, barTop - height - 10)
            radius: Theme.radius
            color: Theme.surface
            border.width: 1
            border.color: Theme.lineStrong
            opacity: bucket ? 1 : 0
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
                width: parent.width - 24 - cardTime.implicitWidth - 8
                text: card.bucket ? Words.bucketTitle(chart.kind, card.bucket.start, chart.endsNow && chart.shown === chart.n - 1) : ""
                role: "strong"
                elide: Text.ElideRight
            }
            Label {
                id: cardTime
                anchors.right: parent.right
                anchors.rightMargin: 12
                y: 12
                text: card.bucket ? (card.bucket.seconds >= 60 ? Words.span(card.bucket.seconds) : qsTr("Nothing played")) : ""
                role: "strong"
                tabular: true
                color: card.bucket && card.bucket.seconds >= 60 ? Theme.text : Theme.textDim
            }

            Column {
                x: 12
                y: 38
                width: parent.width - 24
                visible: card.visibleRows > 0 && card.bucket && card.bucket.seconds >= 60

                Repeater {
                    model: card.rows.slice(0, 4)

                    Item {
                        required property var modelData
                        readonly property var inst: Library.byId(modelData.instanceId)
                        readonly property int lead: chart.leaders.indexOf(modelData.instanceId)
                        width: parent.width
                        height: 22

                        Rectangle {
                            id: swatch
                            width: 8
                            height: 8
                            radius: 2
                            anchors.verticalCenter: parent.verticalCenter
                            color: parent.lead >= 0 ? chart.colorOf(parent.lead) : chart.colorOf(chart.leaders.length)
                        }
                        Label {
                            anchors.left: swatch.right
                            anchors.leftMargin: 8
                            anchors.right: rowTime.left
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            text: parent.inst ? parent.inst.name : qsTr("A removed instance")
                            role: "small"
                            elide: Text.ElideRight
                        }
                        Label {
                            id: rowTime
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            text: Words.span(modelData.seconds)
                            role: "small"
                            tabular: true
                            color: Theme.textMuted
                        }
                    }
                }
                Label {
                    readonly property int others: (card.bucket ? card.bucket.more || 0 : 0) + Math.max(0, card.rows.length - 4)
                    visible: others > 0
                    height: 18
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("and %1 more").arg(others)
                    role: "small"
                    color: Theme.textDim
                }
            }
        }

        FocusRing {
            visible: plot.activeFocus
            anchors.margins: -6
        }
    }
}
