import QtQuick
import Portal
import Portal.Backend
import "StatsWords.js" as Words
import "../people"
import "../people/PeopleWords.js" as PeopleWords
import "../Format.js" as Format
import "../Dates.js" as Dates

// Every instance together: how much and when you play, what you play most and on which versions,
// what you did in all the worlds and servers, and who you played with. Calm and read at a glance;
// each instance opens its own statistics.
Item {
    id: page

    signal navigate(string page, var args)
    property bool active: true

    // How much and when you play; what you did; and where.
    property string place: "overview"
    readonly property var tabs: {
        const out = [{ key: "overview", label: qsTr("Overview") }]
        if (played || places.length > 0)
            out.push({ key: "game", label: qsTr("In the game") })
        if (places.length > 1)
            out.push({ key: "places", label: qsTr("Worlds and servers"), count: places.length })
        return out
    }
    readonly property bool overview: place === "overview"

    // The instance whose statistics are shown; empty for all of them together.
    property string picked: ""
    readonly property bool one: picked.length > 0
    // The header without its tabs. One instance starts right under it, whatever the header was before.
    readonly property int slimHeader: 78
    readonly property var choices: {
        Library.revision
        Stats.revision
        const rows = Library.all.map(i => ({ id: i.instanceId, name: i.name, seconds: Stats.play(i.instanceId).seconds || 0, out: Stats.hidden(i.instanceId) }))
        rows.sort((a, b) => a.out - b.out || b.seconds - a.seconds || a.name.localeCompare(b.name))
        return [{ id: "", name: qsTr("All instances"), note: "" }].concat(rows.map(r => ({ id: r.id, name: r.name, note: r.out ? qsTr("Left out") : r.seconds >= 60 ? Words.span(r.seconds) : "" })))
    }
    // Deleted while it was shown.
    onChoicesChanged: if (one && !choices.some(c => c.id === picked)) picked = ""
    function pick(id) {
        picked = id
        if (id.length === 0)
            showTop()
    }
    function leaveOut(instance) {
        Stats.hide(instance.instanceId, true)
        App.toastAction("success", qsTr("Left out of your statistics"), instance.name, qsTr("Undo"), "stats.count:" + instance.instanceId)
    }
    Connections {
        target: App
        function onToastActionTriggered(key) {
            if (key.startsWith("stats.count:"))
                Stats.hide(key.slice(12), false)
        }
    }
    onTabsChanged: if (!tabs.some(t => t.key === place)) place = "overview"
    function openPlace(key) {
        place = key
        showTop()
    }

    readonly property int gutter: 28
    readonly property real usable: Math.max(240, width - gutter * 2)
    readonly property int gap: 18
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
        // The instances that are still in the library, by the time the history has of them.
        Library.revision
        const out = []
        for (const i of (play.instances || [])) {
            const inst = Library.byId(i.instanceId)
            if (!inst)
                continue
            out.push({ instance: inst, seconds: i.seconds, sessions: i.sessions, last: Math.max(i.last, inst.lastPlayed) })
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
    LazyDialog {
        id: chooser
        dialog: StatsChooseDialog {}
    }
    LazyMenu {
        id: rowMenu
        property var instance: null
        menu: Menu {
            MenuItem {
                text: qsTr("Show its statistics")
                iconName: "chart-column"
                onTriggered: page.pick(rowMenu.instance.instanceId)
            }
            MenuItem {
                text: qsTr("Open the instance")
                iconName: "arrow-right"
                onTriggered: page.navigate("instance", { id: rowMenu.instance.instanceId })
            }
            MenuSeparator {}
            MenuItem {
                objectName: "statsRankHide"
                text: qsTr("Leave out of statistics")
                iconName: "eye-off"
                onTriggered: page.leaveOut(rowMenu.instance)
            }
        }
    }

    Loader {
        id: single
        anchors.fill: parent
        active: page.one
        visible: active
        z: 1
        sourceComponent: StatsOne {
            instanceId: page.picked
            gutter: page.gutter
            usable: page.usable
            under: page.slimHeader
            active: page.active
            onNavigate: (where, args) => page.navigate(where, args)
        }
    }

    WinterSnow {
        id: snow
    }

    Flickable {
        id: flick
        objectName: "statsPageScroll"
        anchors.fill: parent
        visible: !page.one
        // What scrolls up under the header stops at the page's edge.
        clip: true
        topMargin: header.height + (bar.visible ? 22 : 8)
        bottomMargin: 32 + snow.room
        contentWidth: width
        contentHeight: column.height
        boundsBehavior: Flickable.StopAtBounds
        Component.onCompleted: contentY = originY - topMargin
        // The tabs come with the first figures: a page still at its top stays there.
        onTopMarginChanged: if (contentY <= originY + 1) contentY = originY - topMargin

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
                visible: !page.played && page.overview
                width: parent.width
                height: Math.max(implicitHeight + 40, flick.height - header.height - 60)
                iconName: "chart-column"
                title: qsTr("No statistics yet")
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
                visible: page.overview && (Stats.historySetAside || page.play.recording === false)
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
                    text: page.play.recording === false ? qsTr("Play time tracking is off, so new games aren't counted. You can turn it on in Settings.")
                                                        : qsTr("The play history could not be read, so days before now are missing.")
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            StatsLead {
                id: lead
                objectName: "statsLead"
                visible: page.played && page.overview
                width: parent.width
                height: width >= 720 ? 280 : 220
                play: page.play
                readonly property var weekly: page.thisWeek && page.thisWeek.played && page.thisWeek.played.length > 0 ? Library.byId(page.thisWeek.played[0].instanceId) : null
                thisWeek: weekly !== null
                instance: weekly !== null ? weekly : page.ranked.length > 0 ? page.ranked[0].instance : null
                onClicked: if (instance) page.pick(instance.instanceId)
            }

            // The figures of now. One stop for the keyboard, the controller and a screen reader, which hears each.
            Item {
                id: summary
                visible: page.played && page.overview
                objectName: "statsPageSummary"
                width: parent.width
                height: grid.height + grid.inside * 2
                activeFocusOnTab: visible
                Accessible.role: Accessible.StaticText
                Accessible.name: Words.figuresSaid(grid.children)

                FocusRing {
                    visible: parent.activeFocus
                    anchors.margins: -5
                    ringRadius: Theme.radiusLg + 5
                }
                Repeater {
                    model: 3

                    Rectangle {
                        required property int index
                        readonly property Item figure: grid.children[index] || null
                        x: figure ? grid.x + figure.x - grid.inside : 0
                        y: figure ? grid.y + figure.y - grid.inside : 0
                        width: grid.cellWidth + grid.inside * 2
                        height: grid.cellHeight + grid.inside * 2
                        radius: Theme.radiusLg
                        color: Theme.surface
                        border.width: 1
                        border.color: Theme.line
                    }
                }

                Grid {
                    id: grid
                    readonly property int inside: 22
                    x: inside
                    y: inside
                    width: parent.width - inside * 2
                    columns: width >= 560 ? 3 : 1
                    columnSpacing: page.gap + inside * 2
                    rowSpacing: page.gap + inside * 2

                    readonly property real cellWidth: (width - (columns - 1) * columnSpacing) / columns
                    readonly property real cellHeight: Math.max(children[0].implicitHeight, children[1].implicitHeight, children[2].implicitHeight)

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
                              : streak > 1 ? qsTr("Your best streak") : ""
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
                active: page.built && People.life !== undefined && ((People.life.total || 0) >= 3600 || !!(People.life.folder && People.life.folder.on))
                visible: active && page.overview
                asynchronous: true
                sourceComponent: InstancePanel {
                    id: lifetime
                    framed: true
                    objectName: "statsLifetime"
                    title: qsTr("Your Minecraft history")
                    note: People.life.since > 0 ? qsTr("Since %1").arg(PeopleWords.month(People.life.since)) : ""
                    spacing: 22

                    LifeLine {
                        width: parent.width
                        years: People.life.years || ({})
                        months: People.life.months || ({})
                        since: People.life.since || 0
                        visible: any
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
                visible: page.played && page.overview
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
                visible: page.played && page.overview
                width: parent.width
                spacing: page.gap

                InstancePanel {
                    id: mostPlayed
                    framed: true
                    objectName: "statsMostPlayed"
                    width: page.wide ? Math.round((page.usable - page.gap) * 0.6) : page.usable
                    height: page.wide ? Math.max(implicitHeight, versions.implicitHeight) : implicitHeight
                    title: qsTr("Most played")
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
                            height: 64
                            current: activeFocus
                            activeFocusOnTab: true
                            onActivated: page.pick(modelData.instance.instanceId)
                            TapHandler {
                                acceptedButtons: Qt.RightButton
                                onTapped: point => rankRow.menuAt(point.position.x, point.position.y)
                            }
                            function menuAt(x, y) {
                                rowMenu.instance = modelData.instance
                                rowMenu.popup(rankRow, x, y)
                            }
                            Keys.onMenuPressed: menuAt(32, height)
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
                }

                InstancePanel {
                    id: versions
                    framed: true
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
                        text: qsTr("Doesn't include %1 played before Portal tracked versions.").arg(Words.span(page.play.versionUnrecorded || 0))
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
                visible: !page.overview && !Stats.everythingRead && Stats.waiting > 0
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
                visible: !page.overview
                width: parent.width
                active: page.built
                asynchronous: true
                sourceComponent: StatsGame {
                    width: parent ? parent.width : 0
                    gap: page.gap
                    instanceId: ""
                    part: page.place === "places" ? "places" : "figures"
                    places: page.places
                    readState: Stats.everythingRead ? "ready" : "reading"
                    listDialog: wholeList
                    onOpenInstance: id => page.pick(id)
                    onReachRequested: page.navigate("settings", { section: "portal" })
                }
            }

            // The players met in game, newest first; friends are named as friends.
            InstancePanel {
                id: people
                framed: true
                visible: page.overview && Friends.recentPlayers.length > 0
                objectName: "statsPlayedWith"
                width: parent.width
                title: qsTr("Played with")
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
                                              inst ? inst.name : "", modelData.lastSeen > 0 ? Format.agoInside(modelData.lastSeen) : ""].filter(t => t.length > 0).join(", ")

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
                                text: [met.inst ? met.inst.name : "", met.modelData.lastSeen > 0 ? (met.inst ? Format.agoInside(met.modelData.lastSeen) : Format.ago(met.modelData.lastSeen)) : ""].filter(t => t.length > 0).join(", ")
                                role: "small"
                                color: Theme.textDim
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
            }
        }
    }

    // Header, over the list as it scrolls.
    Item {
        id: header
        width: parent.width
        // The tabs stand where the Library has them.
        height: page.tabs.length > 1 && !page.one ? 114 : page.slimHeader
        // Something of the page has gone under it. Not read while the page finds its first place.
        property bool under: false
        Connections {
            target: flick
            function onContentYChanged() { header.under = flick.contentY > flick.originY - flick.topMargin + 2 }
        }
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
            // The tabs have a line of their own.
            visible: page.tabs.length < 2 && !page.one
            opacity: header.under ? 1 : 0

            Behavior on opacity {
                NumberAnimation { duration: Theme.fast }
            }
        }
        IconButton {
            id: back
            objectName: "statsBack"
            visible: page.one
            x: page.gutter - 8
            anchors.verticalCenter: title.verticalCenter
            iconName: "arrow-left"
            tip: qsTr("All instances")
            onClicked: page.pick("")
        }
        Label {
            id: title
            x: page.one ? back.x + back.width + 8 : page.gutter
            y: 20
            text: qsTr("Statistics")
            role: "display"
        }
        Label {
            anchors.left: title.right
            anchors.leftMargin: 14
            anchors.baseline: title.baseline
            visible: (page.play.first || 0) > 0 && !page.one && x + width < tools.x - 16
            // When the play history begins; the counters of older play are said under Played.
            text: qsTr("Sessions since %1").arg(Dates.say(page.play.first || 0, "monthYear"))
            role: "meta"
            color: Theme.textDim
        }
        // Whose statistics, and which instances count in those of all of them.
        Row {
            id: tools
            anchors.right: parent.right
            anchors.rightMargin: page.gutter
            y: 21
            spacing: 8

            Select {
                id: picker
                objectName: "statsPicker"
                visible: Library.count > 1
                width: Math.max(170, Math.min(280, page.usable * 0.34))
                popupWidth: 360
                searchable: true
                searchPlaceholder: qsTr("Find an instance")
                textRole: "name"
                noteRole: "note"
                model: page.choices
                currentIndex: Math.max(0, page.choices.findIndex(c => c.id === page.picked))
                Accessible.name: qsTr("Statistics of %1").arg(displayText)
                onActivated: index => page.pick(page.choices[index].id)
            }
            IconButton {
                objectName: "statsChooseOpen"
                visible: Library.count > 1
                iconName: "sliders-horizontal"
                active: Stats.hiddenCount > 0
                tip: Stats.hiddenCount > 0 ? qsTr("Instances in your statistics, %Ln left out", "", Stats.hiddenCount) : qsTr("Instances in your statistics")
                onClicked: chooser.build().choose()
            }
        }
        Tabs {
            id: bar
            objectName: "statsTabs"
            visible: page.tabs.length > 1 && !page.one
            x: page.gutter
            anchors.bottom: parent.bottom
            width: parent.width - 2 * page.gutter
            fits: true
            tabs: page.tabs
            current: page.place
            onPicked: key => page.openPlace(key)
        }
    }
}
