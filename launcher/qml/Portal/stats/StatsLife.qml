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
    framed: true

    property var instance: null
    // Stats.play(id) and Stats.life(id)
    property var play: ({})
    property var facts: ({})

    readonly property var launches: facts.launches || []
    // What packs like this one take on PCs like this one; 0 when that is not known.
    readonly property real othersStart: Together.startsKnown >= 0 && instance && launches.length > 0 ? Together.usualStart(instance.modCount, instance.loader) : 0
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
    // The line covers the last 90 days, from the first change in them (a little before it); when nothing
    // changed in them, all of the instance's changes.
    readonly property real since: {
        const window = Date.now() - 90 * 86400000
        const recent = events.filter(e => e.at >= window)
        const base = recent.length > 0 ? recent : events
        if (base.length === 0)
            return 0
        const first = base.reduce((m, e) => Math.min(m, e.at), base[0].at)
        return Math.max(recent.length > 0 ? window : 0, first - 3 * 86400000)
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
        const whole = Math.round(s)
        if (whole < 60)
            return qsTr("%1 s").arg(whole)
        return qsTr("%1 min %2 s").arg(Math.floor(whole / 60)).arg(whole % 60)
    }

    visible: launches.length > 0 || noted > 0 || changes.length > 0
    objectName: "statsLife"
    title: qsTr("What changed")
    spacing: 20

    StatsTimeline {
        id: timeline
        visible: life.events.length > 0 && life.since > 0
        width: parent.width
        events: life.events
        from: life.since
        onOpened: (title, from, to) => day.show(title, from, to, 0, timeline)
    }
    StatsDay {
        id: day
        objectName: "statsLifeDay"
        width: parent.width
        instanceId: life.instance ? life.instance.instanceId : ""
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
                detail: life.launchTrend <= -0.1 ? qsTr("Faster than before") : life.launchTrend >= 0.1 ? qsTr("Slower than before") : qsTr("No change")
                detailTone: life.launchTrend <= -0.1 ? Theme.positive : life.launchTrend >= 0.1 ? Theme.warning : Theme.textDim
                detailIcon: life.launchTrend <= -0.1 ? "trending-down" : life.launchTrend >= 0.1 ? "trending-up" : ""
            }
            Label {
                visible: life.othersStart > 0
                width: parent.width
                text: qsTr("Packs of this size take about %1 on PCs with as much memory as yours.").arg(life.seconds(life.othersStart))
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                maximumLineCount: 3
            }
            Item {
                width: parent.width
                height: 34

                readonly property real most: life.launches.reduce((m, l) => Math.max(m, l.seconds), 0)

                // A stop of its own, read whole: ten times at most.
                activeFocusOnTab: true
                Accessible.role: Accessible.Chart
                Accessible.name: qsTr("The last %1 launches").arg(life.launches.length)
                Accessible.description: life.launches.map(l => life.seconds(l.seconds)).join(", ")

                FocusRing {
                    visible: parent.activeFocus
                    anchors.margins: -6
                }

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
            detail: (life.play.crashes || 0) === 0 ? qsTr("None in %Ln recorded games", "", life.noted)
                  : life.play.recovered >= life.play.crashes ? qsTr("The game ran normally after each one")
                  : life.play.recovered > 0 ? qsTr("The game ran normally after %1 of %2").arg(life.play.recovered).arg(life.play.crashes)
                  : qsTr("The game hasn't run normally since")
            detailTone: (life.play.crashes || 0) === 0 || life.play.recovered >= life.play.crashes ? Theme.positive : life.play.recovered > 0 ? Theme.textDim : Theme.warning
            detailIcon: (life.play.crashes || 0) === 0 || life.play.recovered >= life.play.crashes ? "check" : ""
        }

        // The last change to the mods between two games that closed cleanly; the line above holds the others.
        StatsTile {
            readonly property var last: life.changes.length > 0 ? life.changes.reduce((a, c) => c.at > a.at ? c : a, life.changes[0]) : null
            visible: last !== null
            width: life.cellWidth
            iconName: "blocks"
            label: qsTr("Mods last changed")
            value: last ? Words.date(last.at) : ""
            detail: !last ? "" : [last.added > 0 ? (qsTr("%Ln added", "", last.added)) : "",
                                  last.updated > 0 ? (qsTr("%Ln updated", "", last.updated)) : "",
                                  last.removed > 0 ? (qsTr("%Ln removed", "", last.removed)) : ""]
                                 .filter(t => t.length > 0).join(", ")
        }

    }
}
