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
    property bool active: true

    readonly property int gutter: 28
    readonly property real usable: Math.max(240, width - gutter * 2)
    readonly property int gap: 16
    readonly property bool wide: usable >= 860

    readonly property var play: {
        Stats.revision
        return Stats.play("")
    }
    readonly property var places: {
        Stats.revision
        return Stats.places !== undefined ? Stats.places() : []
    }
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
            out.push({ instance: inst, seconds: Math.max(i.seconds, inst.playtime), sessions: i.sessions, last: Math.max(i.last, inst.lastPlayed) })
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
        return friendByPlayer[String(player.uuid || "").replace(/-/g, "").toLowerCase()] || null
    }
    readonly property bool yourYear: Together.available && Together.signedIn && Together.prefs.stats !== false

    // For scripted runs: from the page being made to every instance having been read.
    property real madeAt: 0
    property real readAllAt: 0
    function probe() {
        return { sessions: play.sessions, total: play.total, ranked: ranked.length, places: places.length, waiting: Stats.waiting,
                 everythingRead: Stats.everythingRead, openMs: readAllAt > 0 ? readAllAt - madeAt : -1 }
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
    onActiveChanged: if (active) Qt.callLater(() => Stats.wantEverything())
    Component.onCompleted: {
        madeAt = Date.now()
        Qt.callLater(() => Stats.wantEverything())
    }
    Connections {
        target: Stats
        function onReadingChanged() {
            if (page.readAllAt === 0 && Stats.everythingRead)
                page.readAllAt = Date.now()
            // A screen reader hears when the worlds begin to be read, and when the figures are whole.
            if (!page.active)
                return
            if (!Stats.everythingRead && Stats.waiting > 0 && !page.saidReading) {
                page.saidReading = true
                readingRow.Accessible.announce(qsTr("Reading the worlds of every instance"))
            } else if (Stats.everythingRead && page.saidReading) {
                page.saidReading = false
                readingRow.Accessible.announce(qsTr("Every world has been read"))
            }
        }
    }

    StatsListDialog {
        id: wholeList
    }

    Flickable {
        id: flick
        objectName: "statsPageScroll"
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
            Panel {
                objectName: "statsEmpty"
                visible: !page.played
                width: parent.width
                height: emptyColumn.implicitHeight + 72

                Accessible.role: Accessible.Grouping
                Accessible.name: qsTr("Your numbers start with your next game")

                Column {
                    id: emptyColumn
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 48, 460)
                    spacing: 10

                    Icon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        name: "chart-column"
                        size: 30
                        color: Theme.accent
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
                        text: qsTr("How much and when you play, and what you do in each world, show up here.")
                        role: "small"
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                    }
                    Item {
                        width: 1
                        height: 6
                    }
                    // Where a game starts from.
                    Button {
                        objectName: "statsEmptyLibrary"
                        anchors.horizontalCenter: parent.horizontalCenter
                        variant: "secondary"
                        text: Library.count > 0 ? qsTr("Go to your library") : qsTr("Make an instance")
                        trailingIconName: "arrow-right"
                        onClicked: page.navigate("library", {})
                    }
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

            Panel {
                id: summary
                visible: page.played
                objectName: "statsPageSummary"
                width: parent.width
                height: grid.height + 40

                // One stop for the keyboard, the controller and a screen reader, which hears every figure.
                activeFocusOnTab: visible
                Accessible.role: Accessible.StaticText
                Accessible.name: Words.figuresSaid(grid.children)
                FocusRing {
                    visible: parent.activeFocus
                    ringRadius: Theme.radiusLg
                }

                readonly property int columns: width >= 760 ? 4 : 2

                Grid {
                    id: grid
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
                        // Your life, the number your profile says, where there is one: the instances added up count a
                        // copied one twice and know nothing of a deleted one. Where more than one person plays, this page is
                        // about all of them, and so is this.
                        readonly property var life: (People.life.total || 0) >= 3600 && !People.life.shared ? People.life : null
                        value: Words.spanParts(life ? life.total : page.play.total)[0]
                        unit: Words.spanParts(life ? life.total : page.play.total)[1]
                        // The instances' own counters reach back before the history did; that part is said.
                        readonly property real before: life ? (life.total || 0) - (life.dated || 0) : page.play.before !== undefined ? page.play.before : Math.max(0, (page.play.total || 0) - (page.play.seconds || 0))
                        detail: life && before >= 3600 ? qsTr("%1 of it timed by Portal").arg(Words.span(life.dated))
                              : before >= 3600 && (page.play.first || 0) > 0 ? qsTr("%1 of it from before %2").arg(Words.span(before)).arg(new Date(page.play.first).toLocaleDateString(Qt.locale(), "MMMM yyyy"))
                              : (page.play.sessions || 0) > 0 ? qsTr("In %1").arg(Words.sessions(page.play.sessions)) : ""
                    }
                    StatsTile {
                        width: parent.cellWidth
                        big: true
                        label: qsTr("This week")
                        value: Words.spanParts(page.thisWeek ? page.thisWeek.seconds : 0)[0]
                        unit: Words.spanParts(page.thisWeek ? page.thisWeek.seconds : 0)[1]
                        readonly property var lead: page.thisWeek && page.thisWeek.played && page.thisWeek.played.length > 0 ? Library.byId(page.thisWeek.played[0].instanceId) : null
                        detail: lead ? qsTr("Most in %1").arg(lead.name) : ""
                    }
                    StatsTile {
                        width: parent.cellWidth
                        big: true
                        // A run that has ended says how long ago instead of a zero.
                        readonly property int streak: page.play.streak || 0
                        readonly property int since: (page.play.lastStart || 0) > 0 ? Math.max(2, Math.floor((Date.now() - page.play.lastStart) / 86400000)) : 0
                        label: streak > 0 || since === 0 ? qsTr("Streak") : qsTr("Last played")
                        value: streak > 0 || since === 0 ? Words.whole(streak) : Words.agoParts(page.play.lastStart)[0]
                        unit: streak > 0 || since === 0 ? (streak === 1 ? qsTr("day") : qsTr("days")) : Words.agoParts(page.play.lastStart)[1]
                        detail: streak === 0 ? ((page.play.bestStreak || 0) > 1 ? qsTr("Best streak %1").arg(Words.days(page.play.bestStreak)) : "")
                              : (page.play.bestStreak || 0) > streak ? qsTr("Best %1").arg(Words.days(page.play.bestStreak))
                              : streak > 1 ? qsTr("Your best yet") : ""
                        detailTone: streak > 1 && page.play.bestStreak <= streak ? Theme.positive : Theme.textDim
                    }
                    StatsTile {
                        width: parent.cellWidth
                        big: true
                        label: qsTr("Longest session")
                        value: Words.spanParts(page.play.longest)[0]
                        unit: Words.spanParts(page.play.longest)[1]
                        detail: (page.play.longestAt || 0) > 0 ? Words.date(page.play.longestAt) : ""
                    }
                }
            }

            // Everything ever played, on every PC and in instances long gone: more than the instances here can tell.
            Loader {
                width: parent.width
                active: page.built && People.life !== undefined && ((People.life.total || 0) >= 3600 || (People.life.unnamed || 0) >= 3600 || (People.life.perhaps || 0) > 0 || (People.life.doubts || []).length > 0)
                visible: active
                asynchronous: true
                sourceComponent: InstancePanel {
                    objectName: "statsLifetime"
                    title: qsTr("Your life in Minecraft")
                    iconName: "hourglass"
                    note: People.life.since > 0 ? qsTr("Since %1").arg(PeopleWords.month(People.life.since)) : ""
                    spacing: 14

                    LifeLine {
                        width: parent.width
                        years: People.life.years || ({})
                        months: People.life.months || ({})
                        since: People.life.since || 0
                        firsts: (People.life.card || {}).firsts || []
                        tone: Theme.series[0]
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
                    iconName: "trophy"
                    note: page.ranked.length > 1 ? Words.whole(page.ranked.length) : ""
                    spacing: 2

                    // Folded only when it hides at least three; the button stays, as "Show fewer".
                    property bool open: false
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
                            height: 52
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
                                width: 52
                                height: 32
                                radius: Theme.radiusSm
                                instance: rankRow.modelData.instance
                                decodeSize: Qt.size(104, 64)
                            }
                            Label {
                                id: rankName
                                anchors.left: rankArt.right
                                anchors.leftMargin: 12
                                anchors.right: rankTime.left
                                anchors.rightMargin: 12
                                y: 9
                                text: rankRow.modelData.instance.name
                                role: "strong"
                                elide: Text.ElideRight
                            }
                            Rectangle {
                                anchors.left: rankName.left
                                anchors.right: rankName.right
                                y: 32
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
                }

                InstancePanel {
                    id: versions
                    objectName: "statsVersions"
                    width: page.wide ? page.usable - page.gap - mostPlayed.width : page.usable
                    height: page.wide ? Math.max(implicitHeight, mostPlayed.implicitHeight) : implicitHeight
                    title: qsTr("Versions")
                    iconName: "layers"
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
                    // Beside Most played, as many versions as fill the same height (rows of 52 there, of 40
                    // here, less the loaders), so neither card has an empty band.
                    readonly property int fits: {
                        const said = (page.play.versionUnrecorded || 0) >= 600 ? 1 : 0
                        const rows = Math.min(mostPlayed.shownCount, page.ranked.length)
                        const beside = rows * 54 + (page.ranked.length > 8 ? 32 : 0)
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
                Accessible.name: visible ? qsTr("Reading worlds, %1 instances to go").arg(Words.whole(Stats.waiting)) : ""
                visible: page.played && !Stats.everythingRead && Stats.waiting > 0
                spacing: 8
                height: 18

                Spinner {
                    width: 14
                    height: 14
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Reading worlds, %1 instances to go").arg(Words.whole(Stats.waiting))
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
                    readState: Stats.everythingRead ? "ready" : "reading"
                    keptSeconds: page.play.total || 0
                    listDialog: wholeList
                    onOpenInstance: id => page.navigate("instance", { id: id, tab: "stats" })
                    onReachRequested: page.navigate("settings", { section: "portal" })
                }
            }

            // The players met in game, newest first; friends are named as friends.
            InstancePanel {
                id: people
                visible: Friends.recentPlayers.length > 0
                objectName: "statsPlayedWith"
                width: parent.width
                title: qsTr("Played with")
                iconName: "users"
                note: Words.whole(Friends.recentPlayers.length)
                spacing: 4

                readonly property int columns: width >= 820 ? 3 : width >= 520 ? 2 : 1

                Grid {
                    x: -8
                    width: parent.width + 16
                    columns: people.columns
                    columnSpacing: 0
                    rowSpacing: 0

                    Repeater {
                        model: Friends.recentPlayers.slice(0, people.columns * 3)

                        // A friend opens on the Friends page; anyone else met in a game is only named.
                        HomeRow {
                            id: met
                            required property var modelData
                            // The instance it was played in, by its id; an older entry kept only the name, which counts
                            // only while exactly one instance has it (a rename could otherwise give it to another).
                            readonly property var inst: {
                                if (modelData.instanceId)
                                    return Library.byId(modelData.instanceId) || null
                                if (!modelData.instance)
                                    return null
                                const named = Library.all.filter(i => i.name === modelData.instance)
                                return named.length === 1 ? named[0] : null
                            }
                            readonly property var friend: page.friendOf(modelData)
                            readonly property string friendName: friend ? (friend.name || "") : (modelData.friendName || "")
                            readonly property string friendId: friend ? (friend.userId || "") : (modelData.friendId || "")
                            objectName: "statsMet-" + (modelData.name || "")
                            width: (people.width - people.pad * 2 + 16) / people.columns
                            height: 52
                            clickable: friendId.length > 0
                            current: activeFocus
                            // Everyone is a stop, so each can be heard; only a friend opens anything.
                            activeFocusOnTab: true
                            onActivated: if (clickable) page.navigate("friends", { userId: friendId })
                            Keys.onReturnPressed: activated()
                            Keys.onEnterPressed: activated()
                            Keys.onSpacePressed: activated()

                            Accessible.role: clickable ? Accessible.Button : Accessible.StaticText
                            Accessible.name: [friendName.length > 0 ? qsTr("%1, your friend").arg(modelData.name) : modelData.name,
                                              inst ? inst.name : "", modelData.lastSeen > 0 ? Format.ago(modelData.lastSeen) : ""].filter(t => t.length > 0).join(", ")

                            FriendAvatar {
                                id: face
                                x: 8
                                anchors.verticalCenter: parent.verticalCenter
                                size: 32
                                name: met.modelData.name || ""
                                minecraftUuid: met.modelData.uuid || ""
                                bust: true
                            }
                            Label {
                                id: who
                                anchors.left: face.right
                                anchors.leftMargin: 10
                                width: Math.min(implicitWidth, met.width - x - 8 - (tag.visible ? tag.width + 8 : 0))
                                y: 8
                                text: met.modelData.name || ""
                                role: "strong"
                                elide: Text.ElideRight
                            }
                            // A friend is marked by a small tag beside the name, the line under it kept plain.
                            Rectangle {
                                id: tag
                                visible: met.friendName.length > 0
                                anchors.left: who.right
                                anchors.leftMargin: 8
                                anchors.verticalCenter: who.verticalCenter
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
                                anchors.left: who.left
                                anchors.right: parent.right
                                anchors.rightMargin: 8
                                anchors.top: who.bottom
                                anchors.topMargin: 1
                                text: [met.inst ? met.inst.name : "", met.modelData.lastSeen > 0 ? Format.ago(met.modelData.lastSeen) : ""].filter(t => t.length > 0).join(", ")
                                role: "small"
                                color: Theme.textDim
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
            }

            // The year on the website, for an account that keeps statistics.
            Panel {
                visible: page.yourYear && page.played
                objectName: "statsYourYear"
                width: parent.width
                height: 76

                Icon {
                    id: yearIcon
                    x: 20
                    anchors.verticalCenter: parent.verticalCenter
                    name: "sparkles"
                    size: 20
                    color: Theme.accent
                }
                Column {
                    anchors.left: yearIcon.right
                    anchors.leftMargin: 14
                    anchors.right: yearButton.left
                    anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Label {
                        width: parent.width
                        text: qsTr("Your year in Minecraft")
                        role: "title"
                        elide: Text.ElideRight
                    }
                    Label {
                        width: parent.width
                        // The website needs the connection; everything above is on this PC.
                        text: Together.online ? qsTr("Your Portal account puts the whole year together on the website.")
                                              : qsTr("On the website once you are back online. Everything above is on this PC.")
                        role: "small"
                        color: Theme.textMuted
                        elide: Text.ElideRight
                    }
                }
                Button {
                    id: yearButton
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("See my year")
                    trailingIconName: "arrow-up-right"
                    // Kept as a stop while offline, so it can be heard why it waits.
                    opacity: Together.online ? 1 : 0.5
                    Accessible.description: Together.online ? "" : qsTr("Needs a connection")
                    onClicked: {
                        if (Together.online)
                            Together.openWebsite()
                        else
                            Accessible.announce(qsTr("Needs a connection. Everything above is on this PC."))
                    }
                }
            }
        }
    }

    // Header, over the list as it scrolls.
    Item {
        id: header
        width: parent.width
        height: 84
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
            y: 26
            text: qsTr("Statistics")
            role: "display"
        }
        Label {
            anchors.left: title.right
            anchors.leftMargin: 14
            anchors.baseline: title.baseline
            visible: (page.play.first || 0) > 0
            // When the play history begins; the counters of older play are said under Played.
            text: qsTr("Sessions since %1").arg(new Date(page.play.first || 0).toLocaleDateString(Qt.locale(), "MMMM yyyy"))
            role: "meta"
            color: Theme.textDim
        }
    }
}
