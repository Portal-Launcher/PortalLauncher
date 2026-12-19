import QtQuick
import QtQuick.Shapes
import Portal
import Portal.Backend
import "StatsWords.js" as Words

// What changed in the instance itself: its life on one line (mods changed, crashes and whether a
// later game fixed them), how long it takes to start, and how its mods grew. Each part only when
// there is something to show.
InstancePanel {
    id: life

    property var instance: null
    // Stats.play(id) and Stats.life(id)
    property var play: ({})
    property var facts: ({})

    readonly property var launches: facts.launches || []
    readonly property var mods: facts.mods || []
    readonly property var changes: facts.changes || []
    readonly property int noted: (play.crashes || 0) + (play.closed || 0) + (play.killed || 0)
    // The changes between good games, the days mods came into the folder (when no such change says it
    // already), and the crashes.
    readonly property var events: {
        const out = changes.map(c => ({ at: c.at, kind: "mods", added: c.added, updated: c.updated, removed: c.removed }))
        for (let i = 1; i < mods.length; i++) {
            const added = mods[i].n - mods[i - 1].n
            if (added > 0 && !changes.some(c => Math.abs(c.at - mods[i].at) < 86400000))
                out.push({ at: mods[i].at, kind: "mods", added: added, updated: 0, removed: 0 })
        }
        return out.concat((play.crashList || []).map(c => ({ at: c.at, kind: "crash", fixed: c.fixed })))
    }
    // The line starts at the first game, or the first mod when that came before.
    readonly property real since: {
        let first = play.first || 0
        for (const t of [mods.length > 0 ? mods[0].at : 0].concat(events.map(e => e.at))) {
            if (t > 0 && (first === 0 || t < first))
                first = t
        }
        return first
    }
    readonly property int columns: width >= 820 ? 3 : width >= 520 ? 2 : 1
    readonly property real cellWidth: (width - pad * 2 - (columns - 1) * 28) / columns
    readonly property real launchTrend: {
        if (launches.length < 6)
            return 0
        const early = launches.slice(0, 3).reduce((s, l) => s + l.seconds, 0) / 3
        const late = launches.slice(-3).reduce((s, l) => s + l.seconds, 0) / 3
        return early > 0 ? (late - early) / early : 0
    }
    readonly property int modsLately: {
        if (mods.length === 0)
            return 0
        const since = Date.now() - 30 * 86400000
        let before = 0
        for (const m of mods) {
            if (m.at < since)
                before = m.n
        }
        return mods[mods.length - 1].n - before
    }

    function seconds(s) {
        if (s < 60)
            return qsTr("%1 s").arg(Math.round(s))
        return qsTr("%1 min %2 s").arg(Math.floor(s / 60)).arg(Math.round(s % 60))
    }

    visible: launches.length > 0 || noted > 0 || mods.length > 1 || changes.length > 0
    objectName: "statsLife"
    title: qsTr("What changed")
    iconName: "history"
    spacing: 20

    StatsTimeline {
        visible: life.events.length > 0 && life.since > 0
        width: parent.width
        events: life.events
        from: life.since
    }

    Grid {
        width: parent.width
        columns: life.columns
        columnSpacing: 28
        rowSpacing: 24

        // How long a launch takes, the last ten.
        Column {
            visible: life.launches.length > 0
            width: life.cellWidth
            spacing: 10

            StatsTile {
                width: parent.width
                iconName: "rocket"
                label: qsTr("Usual time to start")
                value: life.seconds(life.facts.usualLaunch || 0)
                detail: life.launchTrend <= -0.1 ? qsTr("Quicker than it was") : life.launchTrend >= 0.1 ? qsTr("Slower than it was") : qsTr("Steady")
                detailTone: life.launchTrend <= -0.1 ? Theme.positive : life.launchTrend >= 0.1 ? Theme.warning : Theme.textDim
                detailIcon: life.launchTrend <= -0.1 ? "trending-down" : life.launchTrend >= 0.1 ? "trending-up" : ""
            }
            Item {
                width: parent.width
                height: 34

                readonly property real most: life.launches.reduce((m, l) => Math.max(m, l.seconds), 0)

                Accessible.role: Accessible.Chart
                Accessible.name: qsTr("The last %1 launches").arg(life.launches.length)
                Accessible.description: life.launches.map(l => life.seconds(l.seconds)).join(", ")

                Repeater {
                    model: life.launches

                    Rectangle {
                        required property var modelData
                        required property int index
                        // Narrow ticks, not slabs, however wide the column is.
                        readonly property real slot: Math.min(22, parent.width / Math.max(10, life.launches.length))
                        x: index * slot
                        width: Math.max(3, slot - 8)
                        height: Math.max(3, parent.height * modelData.seconds / Math.max(1, parent.most))
                        y: parent.height - height
                        topLeftRadius: 2
                        topRightRadius: 2
                        color: index === life.launches.length - 1 ? Theme.series[2] : Theme.alpha(Qt.color(Theme.series[2]), 0.45)
                    }
                }
            }
        }

        // Crashes, and how many of them a later clean game put behind it.
        StatsTile {
            visible: life.noted > 0
            width: life.cellWidth
            iconName: "heart-pulse"
            label: qsTr("Crashes")
            value: Words.whole(life.play.crashes || 0)
            detail: (life.play.crashes || 0) === 0 ? qsTr("Every game closed cleanly")
                  : life.play.recovered >= life.play.crashes ? qsTr("All fixed by a later game")
                  : life.play.recovered > 0 ? qsTr("%1 of %2 fixed by a later game").arg(life.play.recovered).arg(life.play.crashes)
                  : qsTr("Not fixed yet")
            detailTone: (life.play.crashes || 0) === 0 || life.play.recovered >= life.play.crashes ? Theme.positive : life.play.recovered > 0 ? Theme.textDim : Theme.warning
            detailIcon: (life.play.crashes || 0) === 0 || life.play.recovered >= life.play.crashes ? "circle-check" : ""
        }

        // How the mods grew, from when each file came into the folder.
        Column {
            visible: life.mods.length > 1
            width: life.cellWidth
            spacing: 10

            StatsTile {
                width: parent.width
                iconName: "blocks"
                label: qsTr("Mods")
                value: Words.whole(life.instance ? life.instance.modCount : (life.mods.length > 0 ? life.mods[life.mods.length - 1].n : 0))
                detail: life.modsLately > 0 ? (life.modsLately === 1 ? qsTr("1 added in the last 30 days") : qsTr("%1 added in the last 30 days").arg(life.modsLately))
                                            : qsTr("Since %1").arg(Words.date(life.mods.length > 0 ? life.mods[0].at : 0))
            }
            Shape {
                id: growth
                width: parent.width
                height: 34
                preferredRendererType: Shape.CurveRenderer

                readonly property real from: life.mods.length > 0 ? life.mods[0].at : 0
                readonly property real to: Date.now()
                readonly property real most: life.mods.length > 0 ? life.mods[life.mods.length - 1].n : 1
                function px(at) { return (at - from) / Math.max(1, to - from) * width }
                function py(n) { return height - 1 - (height - 2) * n / Math.max(1, most) }

                Accessible.role: Accessible.Chart
                Accessible.name: qsTr("Mods over time")

                ShapePath {
                    strokeColor: Theme.series[4]
                    strokeWidth: 2
                    fillColor: Theme.alpha(Qt.color(Theme.series[4]), 0.14)
                    joinStyle: ShapePath.RoundJoin
                    capStyle: ShapePath.RoundCap
                    startX: 0
                    startY: growth.height

                    PathPolyline {
                        path: {
                            const pts = [Qt.point(0, growth.height), Qt.point(0, growth.py(life.mods.length > 0 ? life.mods[0].n : 0))]
                            for (let i = 1; i < life.mods.length; i++) {
                                const x = growth.px(life.mods[i].at)
                                pts.push(Qt.point(x, growth.py(life.mods[i - 1].n)))
                                pts.push(Qt.point(x, growth.py(life.mods[i].n)))
                            }
                            pts.push(Qt.point(growth.width, growth.py(growth.most)))
                            pts.push(Qt.point(growth.width, growth.height))
                            return pts
                        }
                    }
                }
            }
        }
    }

    // What changed between the sets of mods that closed the game cleanly.
    Column {
        visible: life.changes.length > 0
        width: parent.width
        spacing: 0

        Item { width: 1; height: 20 }
        Label {
            text: qsTr("Changes between good games")
            role: "strong"
        }
        Item { width: 1; height: 6 }

        Repeater {
            model: life.changes.slice(0, 4)

            Item {
                required property var modelData
                width: parent.width
                height: 30

                Label {
                    id: changeDate
                    width: 96
                    anchors.verticalCenter: parent.verticalCenter
                    text: Words.date(modelData.at)
                    role: "small"
                    tabular: true
                    color: Theme.textMuted
                }
                Row {
                    anchors.left: changeDate.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 14

                    Repeater {
                        model: [
                            { n: modelData.added, text: modelData.added === 1 ? qsTr("1 added") : qsTr("%1 added").arg(modelData.added), tone: Theme.positive, icon: "plus" },
                            { n: modelData.updated, text: modelData.updated === 1 ? qsTr("1 updated") : qsTr("%1 updated").arg(modelData.updated), tone: Theme.info, icon: "arrow-up" },
                            { n: modelData.removed, text: modelData.removed === 1 ? qsTr("1 removed") : qsTr("%1 removed").arg(modelData.removed), tone: Theme.textDim, icon: "minus" }
                        ].filter(c => c.n > 0)

                        Row {
                            required property var modelData
                            spacing: 4

                            Icon {
                                name: modelData.icon
                                size: 12
                                color: modelData.tone
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            Label {
                                text: modelData.text
                                role: "small"
                                anchors.verticalCenter: parent.verticalCenter
                            }
                        }
                    }
                }
            }
        }
    }
}
