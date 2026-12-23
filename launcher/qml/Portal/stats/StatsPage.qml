import QtQuick
import Portal
import Portal.Backend
import "StatsWords.js" as Words
import "../people"
import "../people/PeopleWords.js" as PeopleWords
import "../Format.js" as Format

// Every instance together: how much and when you play, what you play most and on which versions,
// what you did in all the worlds and servers, and who you played with. Calm and read at a glance;
// each instance opens its own statistics.
Item {
    id: page

    signal navigate(string page, var args)
    signal replaceRequested(string page, var args)
    signal backRequested()
    property bool active: true
    // { year }: the year in full instead of the statistics.
    property var args: ({})
    readonly property int yearShown: args && args.year > 0 ? args.year : 0
    onYearShownChanged: if (yearShown === 0 && active) Qt.callLater(() => yearButton.forceActiveFocus())

    readonly property int gutter: 28
    readonly property real usable: Math.max(240, width - gutter * 2)
    readonly property int gap: 44
    readonly property bool wide: usable >= 860

    // Once more than one of the launcher's Minecraft accounts has played, the page is about one of them, to begin with
    // the one that plays now, or about everybody. With one account there is nothing to choose.
    readonly property var players: Evenings.revision >= 0 ? Evenings.players() : []
    property string picked: ""
    readonly property string who: players.length < 2 || picked === "all" ? "" : players.some(p => p.id === picked) ? picked : players[0].id
    readonly property var stats: who.length > 0 ? Stats.forPlayer(who) : Stats
    readonly property int unnamed: who.length > 0 && Evenings.revision >= 0 ? Evenings.unnamed() : 0
    onStatsChanged: Qt.callLater(() => stats.wantEverything())

    readonly property var play: {
        stats.revision
        return stats.play("")
    }
    readonly property var places: {
        stats.revision
        return stats.places()
    }
    // Everybody met in a game: those of late first, then the rest by how many evenings it was.
    readonly property var met: {
        const all = Evenings.revision >= 0 ? Evenings.company(who) : []
        const byId = {}
        for (const one of all)
            byId[one.id] = one
        const out = []
        for (const one of Friends.recentPlayers) {
            const id = String(one.uuid || "").replace(/-/g, "").toLowerCase()
            if (byId[id])
                out.push(byId[id])
            else if (who.length === 0 && id.length > 0)
                out.push({ id: id, name: one.name || "", friend: false, evenings: 0, atLeast: false, instanceId: one.instanceId || "", pack: one.instance || "" })
            delete byId[id]
        }
        return out.concat(all.filter(one => byId[one.id] !== undefined))
    }
    // Packs that were played and are not here any more.
    readonly property var gone: Evenings.revision >= 0 ? Evenings.gone(who) : []
    readonly property bool played: (play.total || 0) >= 60 || (play.sessions || 0) > 0
    readonly property var thisWeek: play.weeks && play.weeks.length > 0 ? play.weeks[play.weeks.length - 1] : null
    // One color for each of the five instances played most of all time, the same in every chart and list of the page.
    // An instance outside them that leads a chart takes a color none of that chart's others use; elsewhere the rest
    // share a quiet one.
    function tintOf(instanceId, others) {
        const n = Theme.series.length
        const top = ranked.slice(0, n).map(r => r.instance.instanceId)
        const at = top.indexOf(instanceId)
        if (at >= 0)
            return Theme.series[at]
        if (others) {
            const taken = others.map(id => top.indexOf(id)).filter(i => i >= 0)
            const outside = others.filter(id => top.indexOf(id) < 0)
            const free = [...Array(n).keys()].filter(i => taken.indexOf(i) < 0)
            const mine = outside.indexOf(instanceId)
            if (mine >= 0 && mine < free.length)
                return Theme.series[free[mine]]
        }
        return Theme.alpha(Theme.textDim, 0.55)
    }

    readonly property var ranked: {
        // The instances that are still in the library, by the time the history has of them, else their own counter.
        Library.revision
        const out = []
        const seen = {}
        for (const i of (play.instances || [])) {
            const inst = Library.byId(i.instanceId)
            if (!inst)
                continue
            seen[i.instanceId] = true
            out.push({ instance: inst, seconds: who.length > 0 ? i.seconds : Math.max(i.seconds, inst.playtime), sessions: i.sessions, last: who.length > 0 ? i.last : Math.max(i.last, inst.lastPlayed) })
        }
        return out.sort((a, b) => b.seconds - a.seconds)
    }
    // The Minecraft players who are friends, by their id without dashes, so the people met in a game
    // are named as friends whether the friends come from a Portal account or from Modrinth.
    readonly property var friendByPlayer: {
        const out = {}
        for (const f of (Friends.all || [])) {
            const id = String(f.minecraftUuid || "").replace(/-/g, "").toLowerCase()
            if (id.length > 0)
                out[id] = f
        }
        return out
    }
    function friendOf(player) {
        return friendByPlayer[String(player.id || "").replace(/-/g, "").toLowerCase()] || null
    }
    readonly property bool yourYear: Together.available && Together.signedIn && Together.prefs.stats !== false

    // For scripted runs: from the page being made to every instance having been read.
    property real madeAt: 0
    property real readAllAt: 0
    function probe() {
        return { sessions: play.sessions, total: play.total, ranked: ranked.length, places: places.length, waiting: stats.waiting,
                 everythingRead: stats.everythingRead, openMs: readAllAt > 0 ? readAllAt - madeAt : -1 }
    }
    // For scripted runs: how far down to be, 0..1.
    function labScroll(to) {
        flick.contentY = flick.originY - flick.topMargin + Math.max(0, flick.contentHeight + flick.topMargin + flick.bottomMargin - flick.height) * to
    }
    function showTop() {
        flick.contentY = flick.originY - flick.topMargin
    }

    property bool built: false
    Timer {
        interval: 1
        running: true
        onTriggered: page.built = true
    }

    property bool saidReading: false
    onActiveChanged: if (active) Qt.callLater(() => page.stats.wantEverything())
    Component.onCompleted: {
        madeAt = Date.now()
        Qt.callLater(() => page.stats.wantEverything())
    }
    Connections {
        target: page.stats
        function onReadingChanged() {
            if (page.readAllAt === 0 && page.stats.everythingRead)
                page.readAllAt = Date.now()
            // A screen reader hears when the worlds begin to be read, and when the figures are whole.
            if (!page.active)
                return
            if (!page.stats.everythingRead && page.stats.waiting > 0 && !page.saidReading) {
                page.saidReading = true
                readingRow.Accessible.announce(qsTr("Reading the worlds of every instance"))
            } else if (page.stats.everythingRead && page.saidReading) {
                page.saidReading = false
                readingRow.Accessible.announce(qsTr("Every world has been read"))
            }
        }
    }

    StatsListDialog {
        id: wholeList
        stats: page.stats
    }

    Flickable {
        id: flick
        objectName: "statsPageScroll"
        visible: page.yearShown === 0
        anchors.fill: parent
        // What scrolls up under the header stops at the page's edge.
        clip: true
        topMargin: header.height + 8
        bottomMargin: 32
        contentWidth: width
        contentHeight: column.height
        boundsBehavior: Flickable.StopAtBounds
        Component.onCompleted: contentY = originY - topMargin

        SmoothWheel {
            flickable: flick
        }
        ScrollBar.vertical: ScrollBar {
            topPadding: header.height + 3
        }

        Column {
            id: column
            x: page.gutter
            width: page.usable
            spacing: page.gap

            // Nothing played yet in any instance.
            EmptyState {
                objectName: "statsEmpty"
                visible: !page.played
                width: parent.width
                height: Math.max(implicitHeight + 40, flick.height - header.height - 60)
                iconName: "chart-column"
                title: qsTr("Your numbers start with your next game")
                detail: qsTr("How much and when you play, and what you do in each world, show up here.")

                // Where a game starts from.
                Button {
                    objectName: "statsEmptyLibrary"
                    variant: "secondary"
                    text: Library.count > 0 ? qsTr("Go to your library") : qsTr("Make an instance")
                    trailingIconName: "arrow-right"
                    onClicked: page.navigate("library", {})
                }
            }

            // Play time is not being kept (Settings), or the play history file could not be read and was set aside.
            Row {
                visible: Stats.historySetAside || page.play.recording === false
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
                    text: page.play.recording === false ? qsTr("Play time is not being kept, so new games are not counted here. Settings can turn it back on.")
                                                        : qsTr("The play history could not be read, so days before now are missing.")
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            // Said only where one player is shown and something is missing from it.
            Label {
                visible: page.played && page.unnamed > 0
                width: parent.width
                text: qsTr("%Ln sessions from before Portal noted who was playing count only for everybody.", "", page.unnamed)
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
            }

            StatsLead {
                id: lead
                objectName: "statsLead"
                visible: page.played
                width: parent.width
                height: width >= 720 ? 260 : 220
                play: page.play
                readonly property var weekly: page.thisWeek && page.thisWeek.played && page.thisWeek.played.length > 0 ? Library.byId(page.thisWeek.played[0].instanceId) : null
                thisWeek: weekly !== null
                instance: weekly !== null ? weekly : page.ranked.length > 0 ? page.ranked[0].instance : null
                onClicked: if (instance) page.navigate("instance", { id: instance.instanceId, tab: "stats" })
            }

            // The figures of now. One stop for the keyboard, the controller and a screen reader, which hears each.
            Item {
                id: summary
                visible: page.played
                objectName: "statsPageSummary"
                width: parent.width
                height: grid.height
                activeFocusOnTab: visible
                Accessible.role: Accessible.StaticText
                Accessible.name: Words.figuresSaid(grid.children)

                FocusRing {
                    visible: parent.activeFocus
                    anchors.margins: -12
                    ringRadius: Theme.radiusLg
                }

                Grid {
                    id: grid
                    width: parent.width
                    columns: width >= 560 ? 3 : 1
                    columnSpacing: 32
                    rowSpacing: 20

                    readonly property real cellWidth: (width - (columns - 1) * columnSpacing) / columns

                    StatsTile {
                        width: parent.cellWidth
                        big: true
                        label: qsTr("This week")
                        value: Words.spanParts(page.thisWeek ? page.thisWeek.seconds : 0)[0]
                        unit: Words.spanParts(page.thisWeek ? page.thisWeek.seconds : 0)[1]
                        // Which pack it went to is said at the picture above.
                        readonly property var before: page.play.weeks && page.play.weeks.length > 1 ? page.play.weeks[page.play.weeks.length - 2] : null
                        detail: before && before.seconds >= 60 ? qsTr("%1 last week").arg(Words.span(before.seconds)) : ""
                    }
                    StatsTile {
                        width: parent.cellWidth
                        big: true
                        // A run that has ended says how long ago instead of a zero.
                        readonly property int streak: page.play.streak || 0
                        readonly property int since: (page.play.lastStart || 0) > 0 ? Math.max(2, Math.floor((Date.now() - page.play.lastStart) / 86400000)) : 0
                        label: streak > 0 || since === 0 ? qsTr("Streak") : qsTr("Last played")
                        value: streak > 0 || since === 0 ? Words.whole(streak) : Words.agoParts(page.play.lastStart)[0]
                        unit: streak > 0 || since === 0 ? qsTr("days", "", streak) : Words.agoParts(page.play.lastStart)[1]
                        detail: streak === 0 ? ((page.play.bestStreak || 0) > 1 ? qsTr("Best streak %1").arg(Words.days(page.play.bestStreak)) : "")
                              : (page.play.bestStreak || 0) > streak ? qsTr("Best %1").arg(Words.days(page.play.bestStreak))
                              : streak > 1 ? qsTr("Your best yet") : ""
                        detailTone: streak > 1 && page.play.bestStreak <= streak ? Theme.positive : Theme.textDim
                    }
                    StatsTile {
                        id: longest
                        objectName: "statsLongest"
                        width: parent.cellWidth
                        big: true
                        pressable: (page.play.longestAt || 0) > 0
                        onPressed: longestDay.show(Words.longDate(page.play.longestAt), page.play.longestAt, page.play.longestAt + page.play.longest * 1000, 0, longest)
                        label: qsTr("Longest session")
                        value: Words.spanParts(page.play.longest)[0]
                        unit: Words.spanParts(page.play.longest)[1]
                        detail: (page.play.longestAt || 0) > 0 ? Words.date(page.play.longestAt) : ""
                    }
                }
            }

            StatsDay {
                id: longestDay
                objectName: "statsLongestDay"
                width: parent.width
                player: page.who
            }

            // Everything ever played, on every PC and in instances long gone: more than the instances here can tell.
            Loader {
                width: parent.width
                // One record for everything the player ever played: it belongs to one account.
                active: page.built && People.life !== undefined && (page.who.length === 0 || page.who === String(People.life.player || "").replace(/-/g, "").toLowerCase()) && ((People.life.total || 0) >= 3600 || (People.life.unnamed || 0) >= 3600 || (People.life.perhaps || 0) > 0 || (People.life.doubts || []).length > 0)
                visible: active
                asynchronous: true
                sourceComponent: InstancePanel {
                    objectName: "statsLifetime"
                    title: qsTr("Your life in Minecraft")
                    note: People.life.since > 0 ? qsTr("Since %1").arg(PeopleWords.month(People.life.since)) : ""
                    spacing: 22

                    LifeLine {
                        width: parent.width
                        years: People.life.years || ({})
                        months: People.life.months || ({})
                        since: People.life.since || 0
                        firsts: (People.life.card || {}).firsts || []
                        tone: Theme.series[0]
                        own: true
                        player: People.life.player || ""
                        onOpened: (title, from, to, seconds) => lifeDay.show(title, from, to, seconds, chart)
                    }
                    StatsDay {
                        id: lifeDay
                        objectName: "statsLifetimeDay"
                        width: parent.width
                        player: page.who
                    }
                    LifeSources {
                        width: parent.width
                        life: People.life
                        tone: Theme.series[0]
                    }
                }
            }

            // The charts are made a turn after the page, so it opens at once.
            Loader {
                visible: page.played
                width: parent.width
                active: page.built
                asynchronous: true
                sourceComponent: StatsPlay {
                    width: parent ? parent.width : 0
                    gap: page.gap
                    play: page.play
                    stacked: true
                    tinter: page
                    player: page.who
                }
            }

            Flow {
                visible: page.played
                width: parent.width
                spacing: page.gap

                InstancePanel {
                    id: mostPlayed
                    objectName: "statsMostPlayed"
                    width: page.wide ? Math.round((page.usable - page.gap) * 0.6) : page.usable
                    height: page.wide ? Math.max(implicitHeight, versions.implicitHeight) : implicitHeight
                    title: qsTr("Most played")
                    note: page.ranked.length > 1 ? Words.whole(page.ranked.length) : ""
                    spacing: 2

                    // Folded only when it hides at least three; the button stays, as "Show fewer".
                    property bool open: false
                    property bool goneOpen: false
                    readonly property int shownCount: page.ranked.length > 8 && !open ? 6 : page.ranked.length
                    readonly property real most: page.ranked.length > 0 ? page.ranked[0].seconds : 0

                    Repeater {
                        model: page.ranked.slice(0, mostPlayed.shownCount)

                        HomeRow {
                            id: rankRow
                            required property var modelData
                            required property int index
                            objectName: "statsRank-" + modelData.instance.instanceId
                            x: -8
                            width: mostPlayed.width - mostPlayed.pad * 2 + 16
                            height: 64
                            current: activeFocus
                            activeFocusOnTab: true
                            onActivated: page.navigate("instance", { id: modelData.instance.instanceId, tab: "stats" })
                            Keys.onReturnPressed: activated()
                            Keys.onEnterPressed: activated()
                            Keys.onSpacePressed: activated()

                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("%1, %2").arg(modelData.instance.name).arg(Words.span(modelData.seconds))

                            Label {
                                x: 8
                                width: 22
                                anchors.verticalCenter: parent.verticalCenter
                                text: Words.whole(rankRow.index + 1)
                                role: "caption"
                                tabular: true
                                color: Theme.textDim
                            }
                            InstanceArt {
                                id: rankArt
                                x: 32
                                anchors.verticalCenter: parent.verticalCenter
                                width: 80
                                height: 45
                                radius: Theme.radiusSm
                                instance: rankRow.modelData.instance
                                decodeSize: Qt.size(192, 108)
                            }
                            Label {
                                id: rankName
                                anchors.left: rankArt.right
                                anchors.leftMargin: 12
                                anchors.right: rankTime.left
                                anchors.rightMargin: 12
                                y: 14
                                text: rankRow.modelData.instance.name
                                role: "strong"
                                elide: Text.ElideRight
                            }
                            Rectangle {
                                anchors.left: rankName.left
                                anchors.right: rankName.right
                                y: 40
                                height: 4
                                radius: 2
                                color: Theme.alpha(Theme.text, Theme.dark ? 0.05 : 0.06)

                                Rectangle {
                                    width: mostPlayed.most > 0 ? Math.max(4, parent.width * rankRow.modelData.seconds / mostPlayed.most) : 0
                                    height: parent.height
                                    radius: 2
                                    color: page.tintOf(rankRow.modelData.instance.instanceId)
                                }
                            }
                            Column {
                                id: rankTime
                                // One width for all, so every bar is measured against the same length.
                                width: 116
                                anchors.right: parent.right
                                anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 1

                                Label {
                                    anchors.right: parent.right
                                    text: Words.span(rankRow.modelData.seconds)
                                    role: "small"
                                    tabular: true
                                }
                                Label {
                                    anchors.right: parent.right
                                    text: rankRow.modelData.last > 0 ? Format.ago(rankRow.modelData.last) : ""
                                    role: "caption"
                                    color: Theme.textDim
                                }
                            }
                        }
                    }
                    Button {
                        visible: page.ranked.length > 8
                        x: -8
                        variant: "ghost"
                        size: "sm"
                        text: mostPlayed.open ? qsTr("Show fewer") : qsTr("Show all %1").arg(page.ranked.length)
                        trailingIconName: mostPlayed.open ? "chevron-up" : "chevron-down"
                        onClicked: mostPlayed.open = !mostPlayed.open
                    }
                    // What is gone is one line until it is asked for.
                    Button {
                        objectName: "statsGone"
                        visible: page.gone.length > 0
                        x: -8
                        variant: "ghost"
                        size: "sm"
                        text: qsTr("And %Ln you no longer have, %1", "", page.gone.length).arg(Words.span(page.gone.reduce((s, g) => s + g.seconds, 0)))
                        trailingIconName: mostPlayed.goneOpen ? "chevron-up" : "chevron-down"
                        onClicked: mostPlayed.goneOpen = !mostPlayed.goneOpen
                    }
                    Repeater {
                        model: mostPlayed.goneOpen ? page.gone.slice(0, 40) : []

                        HomeRow {
                            id: goneRow
                            required property var modelData
                            // A pack from a site can be fetched from there again; anything else is only named.
                            readonly property string pack: modelData.pack || ""
                            x: -8
                            width: mostPlayed.width - mostPlayed.pad * 2 + 16
                            height: 36
                            clickable: pack.length > 0
                            current: activeFocus
                            activeFocusOnTab: true
                            onActivated: if (clickable) page.navigate("discover", { projectId: pack.startsWith("curseforge:") ? "cf:" + pack.slice(11) : pack.slice(9), type: "modpack" })
                            Keys.onReturnPressed: activated()
                            Keys.onEnterPressed: activated()
                            Keys.onSpacePressed: activated()
                            Accessible.role: clickable ? Accessible.Button : Accessible.StaticText
                            Accessible.name: qsTr("%1, %2").arg(modelData.name).arg(Words.span(modelData.seconds))

                            Label {
                                x: 8
                                width: goneTime.x - x - 12
                                anchors.verticalCenter: parent.verticalCenter
                                text: goneRow.modelData.name
                                color: Theme.textMuted
                                elide: Text.ElideRight
                            }
                            Label {
                                id: goneTime
                                anchors.right: parent.right
                                anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                text: Words.span(goneRow.modelData.seconds)
                                role: "small"
                                tabular: true
                                color: Theme.textMuted
                            }
                        }
                    }
                }

                InstancePanel {
                    id: versions
                    objectName: "statsVersions"
                    width: page.wide ? page.usable - page.gap - mostPlayed.width : page.usable
                    height: page.wide ? Math.max(implicitHeight, mostPlayed.implicitHeight) : implicitHeight
                    title: qsTr("Versions")
                    // One stop that reads every version and loader with its share.
                    activeFocusOnTab: true
                    Accessible.role: Accessible.StaticText
                    Accessible.name: [qsTr("Versions, share of play time")]
                        .concat(byVersion.map(v => qsTr("Minecraft %1, %2%").arg(v.key).arg(Math.round(100 * v.seconds / Math.max(1, versionTotal)))))
                        .concat(byLoader.map(v => qsTr("%1 %2%").arg(Words.loaderLabel(v.key)).arg(Math.round(100 * v.seconds / Math.max(1, loaderTotal)))))
                        .join(". ")
                    // What the percentages are of.
                    note: qsTr("Share of play time")
                    spacing: 10

                    readonly property var byLoader: page.play.loaders || []
                    // Beside Most played, as many versions as fill the same height (rows of 64 there, of 40
                    // here, less the loaders), so neither card has an empty band.
                    readonly property int fits: {
                        const said = (page.play.versionUnrecorded || 0) >= 600 ? 1 : 0
                        const rows = Math.min(mostPlayed.shownCount, page.ranked.length)
                        const beside = rows * 66 + (page.ranked.length > 8 ? 32 : 0)
                        return Math.max(4, Math.floor((beside - (byLoader.length > 0 ? 88 : 0) - said * 46 + 10) / 40))
                    }
                    readonly property var byVersion: (page.play.versions || []).slice(0, page.wide ? fits : 6)
                    readonly property real versionTotal: (page.play.versions || []).reduce((s, v) => s + v.seconds, 0)
                    readonly property real loaderTotal: byLoader.reduce((s, v) => s + v.seconds, 0)

                    Repeater {
                        model: versions.byVersion

                        Item {
                            required property var modelData
                            required property int index
                            width: parent.width
                            height: 30

                            Accessible.role: Accessible.StaticText
                            Accessible.name: qsTr("Minecraft %1, %2").arg(modelData.key).arg(Words.span(modelData.seconds))

                            Label {
                                id: versionName
                                width: 64
                                y: 2
                                text: modelData.key
                                role: "small"
                                tabular: true
                            }
                            Label {
                                anchors.right: parent.right
                                y: 2
                                text: qsTr("%1%").arg(Math.round(100 * modelData.seconds / Math.max(1, versions.versionTotal)))
                                role: "small"
                                tabular: true
                                color: Theme.textMuted
                            }
                            Rectangle {
                                x: versionName.width
                                y: 8
                                width: parent.width - x - 48
                                height: 6
                                radius: 3
                                color: Theme.alpha(Theme.text, Theme.dark ? 0.05 : 0.06)

                                Rectangle {
                                    width: Math.max(4, parent.width * modelData.seconds / Math.max(1, versions.byVersion[0].seconds))
                                    height: parent.height
                                    radius: 3
                                    color: index === 0 ? Theme.accent : Theme.alpha(Theme.accent, 0.5)
                                }
                            }
                        }
                    }

                    // Games from before Portal noted their version are not filed under what the instance is now.
                    Label {
                        visible: (page.play.versionUnrecorded || 0) >= 600
                        width: parent.width
                        text: qsTr("%1 played before Portal noted versions is left out.").arg(Words.span(page.play.versionUnrecorded || 0))
                        role: "small"
                        color: Theme.textDim
                        wrapMode: Text.WordWrap
                    }

                    // The loaders as one bar, shared out, a section gap under the versions.
                    Label {
                        visible: versions.byLoader.length > 0
                        topPadding: 6
                        text: qsTr("Loaders")
                        role: "strong"
                    }
                    Row {
                        id: loaderBar
                        visible: versions.byLoader.length > 0
                        width: parent.width
                        height: 10
                        spacing: 2

                        Repeater {
                            model: versions.byLoader

                            Rectangle {
                                required property var modelData
                                required property int index
                                width: Math.max(2, (loaderBar.width - (versions.byLoader.length - 1) * 2) * modelData.seconds / Math.max(1, versions.loaderTotal))
                                height: loaderBar.height
                                color: Theme.loaderColor(Words.loaderLabel(modelData.key))
                                topLeftRadius: index === 0 ? 5 : 0
                                bottomLeftRadius: index === 0 ? 5 : 0
                                topRightRadius: index === versions.byLoader.length - 1 ? 5 : 0
                                bottomRightRadius: index === versions.byLoader.length - 1 ? 5 : 0
                            }
                        }
                    }
                    Flow {
                        visible: versions.byLoader.length > 0
                        width: parent.width
                        spacing: 14

                        Repeater {
                            model: versions.byLoader

                            Row {
                                required property var modelData
                                spacing: 6
                                height: 22

                                Rectangle {
                                    width: 8
                                    height: 8
                                    radius: 2
                                    anchors.verticalCenter: parent.verticalCenter
                                    color: Theme.loaderColor(Words.loaderLabel(modelData.key))
                                }
                                Label {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: qsTr("%1 %2%").arg(Words.loaderLabel(modelData.key)).arg(Math.round(100 * modelData.seconds / Math.max(1, versions.loaderTotal)))
                                    role: "small"
                                    color: Theme.textMuted
                                }
                            }
                        }
                    }
                }
            }

            // Reading the worlds of every instance, one at a time, quietly.
            Row {
                id: readingRow
                Accessible.role: Accessible.StatusBar
                Accessible.name: visible ? qsTr("Reading worlds, %1 instances to go").arg(Words.whole(page.stats.waiting)) : ""
                visible: page.played && !page.stats.everythingRead && page.stats.waiting > 0
                spacing: 8
                height: 18

                Spinner {
                    width: 14
                    height: 14
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Reading worlds, %1 instances to go").arg(Words.whole(page.stats.waiting))
                    role: "small"
                    color: Theme.textDim
                }
            }

            Loader {
                visible: page.played || page.places.length > 0
                width: parent.width
                active: page.built
                asynchronous: true
                sourceComponent: StatsGame {
                    width: parent ? parent.width : 0
                    gap: page.gap
                    instanceId: ""
                    places: page.places
                    readState: page.stats.everythingRead ? "ready" : "reading"
                    stats: page.stats
                    keptSeconds: page.play.total || 0
                    listDialog: wholeList
                    onOpenInstance: (id, place) => page.navigate("instance", { id: id, tab: "stats", place: place })
                    onReachRequested: page.navigate("settings", { section: "portal" })
                }
            }

            // The players met in a game; everybody opens their page, friends are named as friends.
            InstancePanel {
                id: people
                visible: page.met.length > 0
                objectName: "statsPlayedWith"
                width: parent.width
                title: qsTr("Played with")
                note: Words.whole(page.met.length)
                spacing: 4

                readonly property int columns: width >= 820 ? 3 : width >= 520 ? 2 : 1
                property int rows: 3
                readonly property int shownCount: Math.min(page.met.length, columns * rows)

                Grid {
                    x: -8
                    width: parent.width + 16
                    columns: people.columns
                    columnSpacing: 0
                    rowSpacing: 0

                    Repeater {
                        // By number, so what is heard of later does not make the rows anew under the keyboard.
                        model: people.shownCount

                        HomeRow {
                            id: met
                            required property int index
                            readonly property var who: page.met[index] || ({ id: "", name: "", evenings: 0, instanceId: "", pack: "" })
                            readonly property var friend: page.friendOf(who)
                            readonly property bool isFriend: friend !== null || who.friend === true
                            // How often, and where most: never when they were last there.
                            readonly property string often: who.evenings > 0 ? Words.evenings(who.evenings, who.atLeast) : ""
                            objectName: "statsMet-" + who.name
                            width: (people.width - people.pad * 2 + 16) / people.columns
                            height: 52
                            current: activeFocus
                            activeFocusOnTab: true
                            onActivated: People.open(who.id, who.name)
                            Keys.onReturnPressed: activated()
                            Keys.onEnterPressed: activated()
                            Keys.onSpacePressed: activated()

                            Accessible.role: Accessible.Button
                            Accessible.name: [isFriend ? qsTr("%1, your friend").arg(who.name) : who.name, often, who.pack].filter(t => t.length > 0).join(", ")

                            FriendAvatar {
                                id: face
                                x: 8
                                anchors.verticalCenter: parent.verticalCenter
                                size: 32
                                name: met.who.name
                                minecraftUuid: met.who.id
                                bust: true
                            }
                            Label {
                                id: whoName
                                anchors.left: face.right
                                anchors.leftMargin: 10
                                width: Math.min(implicitWidth, met.width - x - 8 - (tag.visible ? tag.width + 8 : 0))
                                y: under.visible ? 8 : 17
                                text: met.who.name
                                role: "strong"
                                elide: Text.ElideRight
                            }
                            // A friend is marked by a small tag beside the name, the line under it kept plain.
                            Rectangle {
                                id: tag
                                visible: met.isFriend
                                anchors.left: whoName.right
                                anchors.leftMargin: 8
                                anchors.verticalCenter: whoName.verticalCenter
                                width: tagText.implicitWidth + 12
                                height: 18
                                radius: 5
                                color: Theme.accentWash
                                border.width: 1
                                border.color: Theme.accentLine

                                Label {
                                    id: tagText
                                    anchors.centerIn: parent
                                    text: qsTr("Friend")
                                    role: "meta"
                                    color: Theme.accentText
                                }
                            }
                            Label {
                                id: under
                                visible: text.length > 0
                                anchors.left: whoName.left
                                anchors.right: parent.right
                                anchors.rightMargin: 8
                                anchors.top: whoName.bottom
                                anchors.topMargin: 1
                                text: [met.often, met.who.pack].filter(t => t.length > 0).join(", ")
                                role: "small"
                                color: Theme.textDim
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
                // A few rows at a time: every face is asked for as it comes.
                Button {
                    objectName: "statsMetMore"
                    visible: page.met.length > people.columns * 3
                    x: -8
                    variant: "ghost"
                    size: "sm"
                    text: people.shownCount < page.met.length ? (people.rows > 3 ? qsTr("Show more") : qsTr("Show all %1").arg(Words.whole(page.met.length))) : qsTr("Show fewer")
                    trailingIconName: people.shownCount < page.met.length ? "chevron-down" : "chevron-up"
                    onClicked: people.rows = people.shownCount < page.met.length ? people.rows + 10 : 3
                }
            }

            // The year, month by month, on a page of its own.
            SectionHeading {
                visible: page.played || page.yourYear
                objectName: "statsYourYear"
                width: parent.width
                title: qsTr("Your year in Minecraft")
                reason: qsTr("Every month, who you played with, your packs, mods and servers.")

                Button {
                    id: yearButton
                    objectName: "statsSeeYear"
                    text: qsTr("See my year")
                    trailingIconName: "arrow-right"
                    onClicked: page.navigate("stats", { year: new Date().getFullYear() })
                }
            }
        }
    }

    // A year in full lies over the rest of the page; the way back leads here again.
    Loader {
        anchors.fill: parent
        z: 3
        active: page.yearShown > 0
        focus: active
        sourceComponent: StatsYear {
            objectName: "statsYear"
            focus: true
            year: page.yearShown
            account: page.yourYear
            onYearPicked: year => page.replaceRequested("stats", { year: year })
            onBackRequested: page.backRequested()
            onNavigate: (to, args) => page.navigate(to, args)
        }
    }

    // Header, over the list as it scrolls.
    Item {
        id: header
        visible: page.yearShown === 0
        width: parent.width
        height: 78
        z: 2

        Rectangle {
            anchors.fill: parent
            color: Theme.window
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
            opacity: flick.contentY > flick.originY - flick.topMargin + 2 ? 1 : 0

            Behavior on opacity {
                NumberAnimation { duration: Theme.fast }
            }
        }
        Label {
            id: title
            x: page.gutter
            y: 20
            text: qsTr("Statistics")
            role: "display"
        }
        Label {
            anchors.left: title.right
            anchors.leftMargin: 14
            anchors.baseline: title.baseline
            visible: (page.play.first || 0) > 0 && x + implicitWidth < (choice.visible ? choice.x : parent.width) - 16
            // When the play history begins; the counters of older play are said under Played.
            text: qsTr("Sessions since %1").arg(new Date(page.play.first || 0).toLocaleDateString(Qt.locale(), "MMMM yyyy"))
            role: "meta"
            color: Theme.textDim
        }
        Loader {
            id: choice
            active: page.players.length > 1
            visible: active
            anchors.right: parent.right
            anchors.rightMargin: page.gutter
            y: 24
            sourceComponent: page.players.length > 3 || page.width < 640 ? accountList : accountRow
        }
        Component {
            id: accountRow
            Segmented {
                objectName: "statsWho"
                value: page.who.length > 0 ? page.who : "all"
                options: page.players.map(p => ({ value: p.id, label: p.name })).concat([{ value: "all", label: qsTr("Everybody") }])
                onPicked: value => page.picked = value
            }
        }
        Component {
            id: accountList
            Select {
                objectName: "statsWho"
                textRole: "name"
                model: page.players.concat([{ id: "all", name: qsTr("Everybody") }])
                currentIndex: Math.max(0, model.findIndex(p => p.id === (page.who.length > 0 ? page.who : "all")))
                onActivated: index => page.picked = model[index].id
            }
        }
    }
}
