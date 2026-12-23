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
    readonly property int gap: 44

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
    // The color this instance has on the page of every instance, where the five played most each have one,
    // so its bars are the same color in both; the accent for the rest. Ranked the same way as there.
    readonly property color tone: {
        Stats.revision
        Library.revision
        const ranked = (Stats.play("").instances || []).map(i => {
            const it = Library.byId(i.instanceId)
            return it ? { id: i.instanceId, seconds: Math.max(i.seconds, it.playtime) } : null
        }).filter(r => r !== null).sort((a, b) => b.seconds - a.seconds)
        const at = ranked.slice(0, Theme.series.length).findIndex(r => r.id === instanceId)
        return at >= 0 ? Theme.series[at] : Theme.accent
    }
    readonly property bool played: (play.total || 0) >= 60 || (play.sessions || 0) > 0
    // Its time is known, but not when it was played: an instance that came with its hours from another launcher.
    readonly property bool dated: (play.sessions || 0) > 0
    readonly property bool fresh: !played && game.state === "ready" && (game.counted || 0) === 0 && (game.unreadable || 0) === 0
    readonly property var thisWeek: play.weeks && play.weeks.length > 0 ? play.weeks[play.weeks.length - 1] : null
    // Not played this week nor for a fortnight: the figures say what its play was, not a zero and a date the
    // banner already gives.
    readonly property bool resting: (thisWeek ? thisWeek.seconds : 0) < 60 && (play.lastStart || 0) > 0 && Date.now() - play.lastStart > 14 * 86400000
    readonly property var bestMonth: (play.months || []).reduce((b, m) => !b || m.seconds > b.seconds ? m : b, null)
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
            wholeList.openFor(instanceId, c.place || "", c.kind || "mined", facts.modNames || ({}))
    }

    // The one way to have this instance's servers counted: its own setting, or the account's.
    // Brings an item's top into view, gliding unless motion is reduced.
    function reveal(item) {
        const y = item.mapToItem(flick.contentItem, 0, 0).y
        const onScreen = y - flick.contentY
        if (onScreen >= flick.topMargin && onScreen < flick.height * 0.5)
            return
        const end = flick.originY - flick.topMargin + Math.max(0, flick.contentHeight + flick.topMargin + flick.bottomMargin - flick.height)
        glide.to = Math.min(end, Math.max(flick.originY - flick.topMargin, y - flick.topMargin - 12))
        glide.restart()
    }
    NumberAnimation {
        id: glide
        target: flick
        property: "contentY"
        duration: Theme.reduceMotion ? 0 : 320
        easing.type: Easing.OutCubic
    }

    // One world or server of the figures (a key of the places), asked for from elsewhere. It waits for the worlds to be
    // read and for the figures to be made; one that is gone leaves every place chosen.
    property string placeAsked: ""
    function showPlace(key) {
        placeAsked = key
        applyPlace()
    }
    function applyPlace() {
        if (placeAsked.length === 0 || !gameSlot.item)
            return
        if ((game.places || []).some(p => p.key === placeAsked)) {
            const key = placeAsked
            placeAsked = ""
            Qt.callLater(() => {
                if (gameSlot.item)
                    gameSlot.item.pick(key)
            })
        } else if (game.state === "ready") {
            placeAsked = ""
        }
    }
    onGameChanged: Qt.callLater(applyPlace)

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
        placeAsked = ""
        longestDay.clear()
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
        id: wholeList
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
            EmptyState {
                visible: tab.fresh
                width: parent.width
                height: implicitHeight + 72
                iconName: "chart-column"
                title: qsTr("Your numbers start with your next game")
                detail: qsTr("Play time, the days you play and what you do in each world show up here.")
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

            // Hours without a history: a row of zeros and an empty chart would say it was never played.
            EmptyList {
                objectName: "statsUndated"
                visible: tab.played && !tab.dated
                width: parent.width
                stacked: false
                text: qsTr("%1 played before Portal kept a history").arg(Words.span(tab.play.total || 0))
                detail: qsTr("Sessions, streaks and charts start with your next game.")
            }

            // The figures the view leads with.
            Item {
                id: summary
                visible: tab.played && tab.dated
                objectName: "statsSummary"
                width: parent.width
                height: summaryGrid.height

                // One stop for the keyboard, the controller and a screen reader, which hears every figure.
                activeFocusOnTab: visible
                Accessible.role: Accessible.StaticText
                Accessible.name: Words.figuresSaid(summaryGrid.children)
                FocusRing {
                    visible: parent.activeFocus
                    anchors.margins: -12
                    ringRadius: Theme.radiusLg
                }

                readonly property int columns: width >= 760 ? 4 : 2

                Grid {
                    id: summaryGrid
                    width: parent.width
                    columns: summary.columns
                    columnSpacing: 24
                    rowSpacing: 20

                    readonly property real cellWidth: (width - (columns - 1) * columnSpacing) / columns

                    StatsTile {
                        width: parent.cellWidth
                        big: true
                        // The banner says how long in all; this says in how many sittings.
                        label: qsTr("Sessions")
                        value: Words.whole(tab.play.sessions || 0)
                        // How much of it the hands were on the game, once an hour and most of what was played was measured: a controller
                        // Portal can't read leaves out the rest, and that may not pass for all of it.
                        readonly property var hands: tab.instanceId.length > 0 && People.life !== undefined && People.life.hands ? (People.life.hands[tab.instanceId] || null) : null
                        detail: (tab.play.sessions || 0) === 0 ? ""
                              : hands && hands.on + hands.off >= Math.max(3600, (tab.play.seconds || 0) / 2) ? qsTr("About %1 each, hands on %2% of it").arg(Words.span((tab.play.seconds || 0) / tab.play.sessions)).arg(Math.round(100 * hands.on / (hands.on + hands.off)))
                              : qsTr("About %1 each").arg(Words.span((tab.play.seconds || 0) / tab.play.sessions))
                    }
                    StatsTile {
                        width: parent.cellWidth
                        big: true
                        label: tab.resting ? qsTr("Days played") : qsTr("This week")
                        value: tab.resting ? Words.whole(tab.play.daysPlayed || 0) : Words.spanParts(tab.thisWeek ? tab.thisWeek.seconds : 0)[0]
                        unit: tab.resting ? "" : Words.spanParts(tab.thisWeek ? tab.thisWeek.seconds : 0)[1]
                        // The week is not over, so it is set beside a usual week, not called above or below it.
                        detail: tab.resting ? (tab.bestMonth && tab.bestMonth.seconds >= 60
                                               ? qsTr("Most in %1, %2").arg(new Date(tab.bestMonth.start).toLocaleDateString(Qt.locale(), "MMMM")).arg(Words.span(tab.bestMonth.seconds)) : "")
                              : tab.weekAverage >= 60 ? qsTr("A usual week is %1").arg(Words.span(tab.weekAverage)) : ""
                    }
                    StatsTile {
                        width: parent.cellWidth
                        big: true
                        // A run that has ended says how long ago instead of a zero.
                        readonly property int streak: tab.play.streak || 0
                        readonly property int since: (tab.play.lastStart || 0) > 0 ? Math.max(2, Math.floor((Date.now() - tab.play.lastStart) / 86400000)) : 0
                        // Resting, its best run; the banner says when it was last played.
                        readonly property int best: tab.play.bestStreak || 0
                        label: tab.resting ? qsTr("Best streak") : streak > 0 || since === 0 ? qsTr("Streak") : qsTr("Last played")
                        value: tab.resting ? Words.whole(best) : streak > 0 || since === 0 ? Words.whole(streak) : Words.agoParts(tab.play.lastStart)[0]
                        unit: tab.resting ? qsTr("days", "", best)
                            : streak > 0 || since === 0 ? qsTr("days", "", streak) : Words.agoParts(tab.play.lastStart)[1]
                        detail: tab.resting ? ((tab.play.bestStreakEnd || 0) > 0 ? qsTr("Ended %1").arg(Words.date(tab.play.bestStreakEnd)) : "")
                              : streak === 0 ? ((tab.play.bestStreak || 0) > 1 ? qsTr("Best streak %1").arg(Words.days(tab.play.bestStreak)) : "")
                              : (tab.play.bestStreak || 0) > streak ? qsTr("Best %1").arg(Words.days(tab.play.bestStreak))
                              : streak > 1 ? qsTr("Your best yet") : ""
                        detailTone: streak > 1 && tab.play.bestStreak <= streak ? Theme.positive : Theme.textDim
                    }
                    StatsTile {
                        id: longest
                        objectName: "statsLongest"
                        width: parent.cellWidth
                        big: true
                        pressable: (tab.play.longestAt || 0) > 0
                        onPressed: longestDay.show(Words.longDate(tab.play.longestAt), tab.play.longestAt, tab.play.longestAt + tab.play.longest * 1000, 0, longest)
                        label: qsTr("Longest session")
                        value: Words.spanParts(tab.play.longest)[0]
                        unit: Words.spanParts(tab.play.longest)[1]
                        detail: (tab.play.longestAt || 0) > 0 ? Words.date(tab.play.longestAt) : ""
                    }
                }
            }

            StatsDay {
                id: longestDay
                objectName: "statsLongestDay"
                width: parent.width
                instanceId: tab.instanceId
            }

            // The charts and lists are made a turn after the tab, so it opens at once (see InstancePage).
            Loader {
                visible: tab.played && tab.dated
                width: parent.width
                active: tab.built
                asynchronous: true
                sourceComponent: StatsPlay {
                    width: parent ? parent.width : 0
                    gap: tab.gap
                    play: tab.play
                    tone: tab.tone
                    instanceId: tab.instanceId
                }
            }

            InstanceRunsLine {
                objectName: "statsRuns"
                visible: runs.length > 1
                width: parent.width
                runs: tab.host.detail.has("performance") ? tab.host.detail.performance.runs : []
            }

            Loader {
                id: gameSlot
                visible: !tab.fresh
                onLoaded: tab.applyPlace()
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
                    listDialog: wholeList
                    instance: tab.inst
                    shots: tab.host.detail.screenshots
                    agentOff: tab.host.detail.settings.values.noPortalAgent === true
                    onPicturesRequested: key => tab.host.openPlace(key)
                    onWorldRequested: folder => tab.host.openWorld(folder)
                    onReachRequested: what => tab.reachTo(what)
                    onRevealRequested: item => tab.reveal(item)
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
