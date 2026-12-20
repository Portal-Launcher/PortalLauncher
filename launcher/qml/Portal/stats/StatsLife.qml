import QtQuick
import QtQuick.Shapes
import Portal
import Portal.Backend
import "StatsWords.js" as Words

// What changed in the instance itself: its life on one line (the mods that changed between games that
// closed cleanly, the crashes and whether a clean game came after), how long it takes to start, and how
// its games ended. Each part only when there is something to show. Only what was recorded: the dates mod
// files carry are not a record of when they came, so they are not used.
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
    // The changes between good games and the crashes, one mark a day for each, so a day of several reads as one.
    readonly property var events: {
        const byDay = {}
        const dayOf = at => { const d = new Date(at); d.setHours(0, 0, 0, 0); return d.getTime() }
        for (const c of changes) {
            const key = "m" + dayOf(c.at)
            const e = byDay[key] || (byDay[key] = { at: c.at, kind: "mods", added: 0, updated: 0, removed: 0 })
            e.added += c.added || 0
            e.updated += c.updated || 0
            e.removed += c.removed || 0
        }
        for (const c of (play.crashList || [])) {
            const key = "c" + dayOf(c.at)
            const e = byDay[key] || (byDay[key] = { at: c.at, kind: "crash", count: 0, fixed: true })
            e.count++
            e.fixed = e.fixed && c.fixed === true
        }
        return Object.keys(byDay).map(k => byDay[k])
    }
    // The line starts at the first game, or the first mod when that came before.
    readonly property real since: {
        let first = play.first || 0
        for (const t of events.map(e => e.at)) {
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

    function seconds(s) {
        if (s < 60)
            return qsTr("%1 s").arg(Math.round(s))
        return qsTr("%1 min %2 s").arg(Math.floor(s / 60)).arg(Math.round(s % 60))
    }

    visible: launches.length > 0 || noted > 0 || changes.length > 0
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
                        color: index === life.launches.length - 1 ? Theme.accent : Theme.alpha(Theme.textDim, 0.45)
                    }
                }
            }
        }

        // Crashes, of the games that say how they ended, and how many a clean game came after. A clean
        // game after one is all that is known: not that anything was fixed.
        StatsTile {
            visible: life.noted > 0
            width: life.cellWidth
            iconName: "heart-pulse"
            label: qsTr("Crashes")
            value: Words.whole(life.play.crashes || 0)
            detail: (life.play.crashes || 0) === 0 ? (life.noted === 1 ? qsTr("None in the 1 game that says how it ended")
                                                                       : qsTr("None in the %1 games that say how they ended").arg(Words.whole(life.noted)))
                  : life.play.recovered >= life.play.crashes ? qsTr("A clean game came after each")
                  : life.play.recovered > 0 ? qsTr("A clean game came after %1 of %2").arg(life.play.recovered).arg(life.play.crashes)
                  : qsTr("No clean game since")
            detailTone: (life.play.crashes || 0) === 0 || life.play.recovered >= life.play.crashes ? Theme.positive : life.play.recovered > 0 ? Theme.textDim : Theme.warning
            detailIcon: (life.play.crashes || 0) === 0 || life.play.recovered >= life.play.crashes ? "circle-check" : ""
        }

    }

    // What changed between the sets of mods that closed the game cleanly.
    Column {
        visible: life.changes.length > 0
        width: parent.width
        spacing: 0

        Item { width: 1; height: 20 }
        Label {
            text: qsTr("Mods changed between games that closed cleanly")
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
