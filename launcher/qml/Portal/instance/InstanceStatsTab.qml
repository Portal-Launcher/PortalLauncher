import QtQuick
import Portal
import Portal.Backend
import "../stats/StatsWords.js" as Words

// This instance's statistics: how much and when it was played, what was done in its worlds and on
// its servers, and the instance itself over time. Everything is read from this PC.
Item {
    id: tab

    property var host: null
    readonly property var inst: host.instance
    readonly property string instanceId: inst ? inst.instanceId : ""
    readonly property real scrollY: flick.contentY - flick.originY + flick.topMargin
    readonly property int gap: 16

    readonly property var play: {
        Stats.revision
        return instanceId.length > 0 ? Stats.play(instanceId) : ({})
    }
    readonly property var game: {
        Stats.revision
        Stats.waiting
        return instanceId.length > 0 ? Stats.game(instanceId) : ({ state: "unread", places: [] })
    }
    readonly property var facts: {
        Stats.revision
        return instanceId.length > 0 ? Stats.life(instanceId) : ({})
    }
    readonly property bool shown: host.active && host.tab === "stats"
    readonly property bool played: (play.total || 0) >= 60 || (play.sessions || 0) > 0
    readonly property bool fresh: !played && game.state === "ready" && (game.counted || 0) === 0 && (game.unreadable || 0) === 0
    readonly property var thisWeek: play.weeks && play.weeks.length > 0 ? play.weeks[play.weeks.length - 1] : null
    readonly property real weekAverage: {
        const w = play.weeks || []
        if (w.length < 2)
            return 0
        let sum = 0
        let n = 0
        for (let i = 0; i < w.length - 1; i++) {
            sum += w[i].seconds
            if (w[i].seconds > 0 || n > 0)
                n++
        }
        return n > 0 ? sum / n : 0
    }

    // Set by the page a turn after the tab is made.
    property bool built: false

    // For scripted runs: how long it took from the tab being made to everything in it being read.
    property real madeAt: 0
    property real readyAt: 0

    function probe() {
        return { instanceId: instanceId, sessions: play.sessions, total: play.total, state: game.state, places: (game.places || []).length,
                 counted: game.counted, unreadable: game.unreadable, openMs: readyAt > 0 ? readyAt - madeAt : -1, fresh: fresh, ready: readyAt > 0 || fresh }
    }

    // For scripted runs: { what: "scroll", to: 0..1 } of the way down, or "list" to open the whole list of a kind.
    function lab(c) {
        if (c.what === "scroll")
            flick.contentY = flick.originY - flick.topMargin + Math.max(0, flick.contentHeight + flick.topMargin + flick.bottomMargin - flick.height) * c.to
        else if (c.what === "list")
            listDialog.openFor(instanceId, c.place || "", c.kind || "mined", facts.modNames || ({}))
    }

    // The one way to have this instance's servers counted: its own setting, or the account's.
    function reachTo(what) {
        if (what === "agent") {
            SettingsUi.landInstance = instanceId
            SettingsUi.landKey = "noPortalAgent"
            host.openTab("settings")
        } else if (what === "account") {
            host.navigate("settings", { section: "portal" })
        }
    }

    function want() {
        if (shown && instanceId.length > 0)
            Stats.want(instanceId)
    }

    onShownChanged: want()
    onInstanceIdChanged: {
        flick.contentY = flick.originY - flick.topMargin
        madeAt = Date.now()
        readyAt = 0
        want()
    }
    Component.onCompleted: {
        madeAt = Date.now()
        want()
    }
    Connections {
        target: Stats
        function onRevisionChanged() {
            if (tab.readyAt === 0 && tab.game.state === "ready")
                tab.readyAt = Date.now()
        }
    }

    StatsListDialog {
        id: listDialog
    }

    Flickable {
        id: flick
        objectName: "statsScroll"
        anchors.fill: parent
        topMargin: tab.host.fullInset + 20
        bottomMargin: 28
        contentWidth: width
        contentHeight: column.height
        boundsBehavior: Flickable.StopAtBounds

        property real lastTop: topMargin
        onTopMarginChanged: {
            contentY -= topMargin - lastTop
            lastTop = topMargin
        }
        Component.onCompleted: contentY = originY - topMargin

        SmoothWheel {
            flickable: flick
        }
        ScrollBar.vertical: ScrollBar {
            topPadding: tab.host.inset + 3
        }

        Column {
            id: column
            x: tab.host.gutter
            width: tab.host.usable
            spacing: tab.gap

            // Nothing played and nothing counted: one calm line about what will be here.
            Panel {
                visible: tab.fresh
                width: parent.width
                height: 188

                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Your numbers start with your next game")

                Column {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 48, 440)
                    spacing: 10

                    Icon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        name: "chart-column"
                        size: 28
                        color: tab.host.tint
                    }
                    Label {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("Your numbers start with your next game")
                        role: "title"
                    }
                    Label {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("Play time, the days you play and what you do in each world show up here.")
                        role: "small"
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                    }
                }
            }

            // Play time is not being kept for this instance, or the file of it could not be read.
            Row {
                visible: tab.play.recording === false || Stats.historySetAside
                width: parent.width
                spacing: 8

                Icon {
                    name: "info"
                    size: 14
                    color: Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    width: parent.width - 22
                    text: tab.play.recording === false ? qsTr("Play time is not kept for this instance. Its settings can turn it back on.")
                                                       : qsTr("The play history could not be read, so days before now are missing.")
                    role: "small"
                    color: Theme.textMuted
                    elide: Text.ElideRight
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            // The figures the view leads with.
            Panel {
                id: summary
                visible: tab.played
                objectName: "statsSummary"
                width: parent.width
                height: summaryGrid.height + 40

                readonly property int columns: width >= 760 ? 4 : 2

                Grid {
                    id: summaryGrid
                    x: 20
                    y: 20
                    width: parent.width - 40
                    columns: summary.columns
                    columnSpacing: 24
                    rowSpacing: 20

                    readonly property real cellWidth: (width - (columns - 1) * columnSpacing) / columns

                    StatsTile {
                        width: parent.cellWidth
                        big: true
                        label: qsTr("Played")
                        value: Words.spanParts(tab.play.total)[0]
                        unit: Words.spanParts(tab.play.total)[1]
                        detail: (tab.play.sessions || 0) > 0 ? qsTr("In %1").arg(Words.sessions(tab.play.sessions)) : ""
                    }
                    StatsTile {
                        width: parent.cellWidth
                        big: true
                        label: qsTr("This week")
                        value: Words.spanParts(tab.thisWeek ? tab.thisWeek.seconds : 0)[0]
                        unit: Words.spanParts(tab.thisWeek ? tab.thisWeek.seconds : 0)[1]
                        readonly property real change: (tab.thisWeek ? tab.thisWeek.seconds : 0) - tab.weekAverage
                        detail: tab.weekAverage < 60 ? "" : Math.abs(change) < Math.max(600, tab.weekAverage * 0.15) ? qsTr("About usual")
                              : change > 0 ? qsTr("%1 above usual").arg(Words.span(change)) : qsTr("%1 below usual").arg(Words.span(-change))
                        detailIcon: tab.weekAverage < 60 || Math.abs(change) < Math.max(600, tab.weekAverage * 0.15) ? "" : change > 0 ? "trending-up" : "trending-down"
                        detailTone: tab.weekAverage >= 60 && change >= Math.max(600, tab.weekAverage * 0.15) ? Theme.positive : Theme.textDim
                    }
                    StatsTile {
                        width: parent.cellWidth
                        big: true
                        // A run that has ended says how long ago instead of a zero.
                        readonly property int streak: tab.play.streak || 0
                        readonly property int since: (tab.play.lastStart || 0) > 0 ? Math.max(2, Math.floor((Date.now() - tab.play.lastStart) / 86400000)) : 0
                        label: streak > 0 || since === 0 ? qsTr("Streak") : qsTr("Last played")
                        value: streak > 0 || since === 0 ? Words.whole(streak) : Words.agoParts(tab.play.lastStart)[0]
                        unit: streak > 0 || since === 0 ? (streak === 1 ? qsTr("day") : qsTr("days")) : Words.agoParts(tab.play.lastStart)[1]
                        detail: streak === 0 ? ((tab.play.bestStreak || 0) > 1 ? qsTr("Best streak %1").arg(Words.days(tab.play.bestStreak)) : "")
                              : (tab.play.bestStreak || 0) > streak ? qsTr("Best %1").arg(Words.days(tab.play.bestStreak))
                              : streak > 1 ? qsTr("Your best yet") : ""
                        detailTone: streak > 1 && tab.play.bestStreak <= streak ? Theme.positive : Theme.textDim
                    }
                    StatsTile {
                        width: parent.cellWidth
                        big: true
                        label: qsTr("Longest session")
                        value: Words.spanParts(tab.play.longest)[0]
                        unit: Words.spanParts(tab.play.longest)[1]
                        detail: (tab.play.longestAt || 0) > 0 ? Words.date(tab.play.longestAt) : ""
                    }
                }
            }

            // The charts and lists are made a turn after the tab, so it opens at once (see InstancePage).
            Loader {
                visible: tab.played
                width: parent.width
                active: tab.built
                asynchronous: true
                sourceComponent: StatsPlay {
                    width: parent ? parent.width : 0
                    gap: tab.gap
                    play: tab.play
                }
            }

            Loader {
                visible: !tab.fresh
                width: parent.width
                active: tab.built
                asynchronous: true
                sourceComponent: StatsGame {
                    width: parent ? parent.width : 0
                    gap: tab.gap
                    instanceId: tab.instanceId
                    places: tab.game.places || []
                    readState: tab.game.state || "unread"
                    keptSeconds: tab.play.total || 0
                    modNames: tab.facts.modNames || ({})
                    listDialog: listDialog
                    instance: tab.inst
                    agentOff: tab.host.detail.settings.values.noPortalAgent === true
                    onReachRequested: what => tab.reachTo(what)
                }
            }

            Loader {
                width: parent.width
                active: tab.built
                asynchronous: true
                sourceComponent: StatsLife {
                    width: parent ? parent.width : 0
                    instance: tab.inst
                    play: tab.play
                    facts: tab.facts
                }
            }
        }
    }
}
