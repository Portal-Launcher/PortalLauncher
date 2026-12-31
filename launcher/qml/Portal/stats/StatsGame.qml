import QtQuick
import Portal
import Portal.Backend
import "StatsWords.js" as Words

// What Minecraft counted in the worlds and on the servers: the big figures, getting around, the
// things done most, advancements through time, and each world and server on its own. One world or
// server can be picked, or all of them together. Read from the game's own files on this PC.
Column {
    id: game

    // Empty for every instance together.
    property string instanceId: ""
    // The places of the scope, as Stats.game().places gives them (with instanceId for every instance).
    property var places: []
    // unread, reading or ready
    property string readState: "ready"
    property var modNames: ({})
    // Everybody's numbers, or Stats.forPlayer() for one of them.
    property var stats: Stats
    property real gap: 16
    // What reads the whole list of a kind.
    property var listDialog: null
    // The instance, for what counts its servers (null for every instance together), and whether it
    // is set to start without the Portal agent.
    property var instance: null
    property bool agentOff: false
    // The worlds and servers list opens an instance's statistics from the page of every instance.
    signal openInstance(string instanceId, string place)
    // The way to have servers counted: "agent" (the instance's setting) or "account" (Settings).
    signal reachRequested(string what)
    // The pictures taken in the place that is picked (a key of the screenshots' places), and its card among the worlds.
    signal picturesRequested(string key)
    signal worldRequested(string folder)
    // A world picked in the list changes every figure above it: the view that holds this goes up to them.
    signal revealRequested(Item item)

    // Which part of it is shown where a page has a tab for each: "figures", "places", or both.
    property string part: ""
    readonly property bool severalPlaces: places.length > 1 || unreadable.length > 0

    property string scope: ""
    readonly property var counted: places.filter(p => p.state === "ok")
    readonly property var unreadable: places.filter(p => p.state === "unreadable" || p.state === "tooBig")
    readonly property var scoped: scope.length > 0 ? places.find(p => p.key === scope) : null
    // The instance's InstanceScreenshots, for the pictures taken in the place that is picked.
    property var shots: null
    readonly property var scopedShots: {
        if (!shots || !scoped || (scoped.kind !== "world" && !(scoped.kind === "server" && scoped.name.length > 0)))
            return null
        const key = scoped.kind === "world" ? shots.worldKey(scoped.folder) : shots.serverKey(scoped.name)
        return shots.places.find(p => p.key === key) || null
    }
    // The breakdown of the scope; worked out once per change by the backend.
    readonly property var all: {
        stats.revision
        return stats.breakdown(instanceId, instanceId.length > 0 ? scope : "")
    }
    readonly property bool hasNumbers: all.state === "ok"
    readonly property bool waiting: readState !== "ready" && places.length === 0
    readonly property var custom: all.custom || ({})
    readonly property var totals: all.totals || ({})
    readonly property var tops: all.top || ({})
    readonly property int columns: width >= 900 ? 4 : width >= 520 ? 2 : 1
    readonly property real weekAgo: Date.now() - 7 * 86400000
    readonly property int recentAdvancements: (all.advancements || []).filter(a => a.at >= weekAgo).length

    // One of the places, from the list or from elsewhere: every figure above the list is then about it.
    function pick(key) {
        scope = key
        revealRequested(head)
        // The picker shows only with more than one readable place.
        const sayer = scopeSelect.visible ? scopeSelect : head
        if (scopeSelect.visible)
            scopeSelect.forceActiveFocus()
        Qt.callLater(() => sayer.Accessible.announce(
            qsTr("Figures for %1").arg(game.scoped ? Words.placeName(game.scoped) : qsTr("every world and server"))))
    }

    // A scope that is gone (the world was deleted) goes back to all of them.
    onPlacesChanged: {
        if (scope.length > 0 && !places.some(p => p.key === scope))
            scope = ""
    }

    spacing: gap

    // Who sees these numbers, in one line.
    readonly property bool keeps: Together.available && Together.signedIn && Together.prefs.stats !== false
    readonly property string privacy: keeps ? qsTr("From Minecraft's own statistics on this PC. They're also saved to your Portal account.")
                                            : qsTr("From Minecraft's own statistics on this PC. They aren't sent anywhere.")
    // The places the figures add up, said when there is more than one: advancements are each world's own.
    readonly property int placesCounted: (all.worlds || 0) + (all.servers || 0)
    readonly property int distinctAdvancements: all.advancementDistinct !== undefined ? all.advancementDistinct : (all.advancementCount || 0)
    // "Mostly" only when it is most of them; otherwise the one met most often.
    function mostly(list, total, often, mostlyText) {
        if (!list || list.length === 0 || total <= 0)
            return ""
        return list[0].n * 2 > total ? mostlyText.arg(list[0].name.toLowerCase()) : often.arg(list[0].name.toLowerCase()).arg(Words.count(list[0].n))
    }
    // And what counts the servers, which the game does not keep here.
    readonly property var reach: Words.serverReach(instance, agentOff,
                                                   { available: Together.available, signedIn: Together.available && Together.signedIn, keeps: keeps,
                                                     player: Together.name || "" },
                                                   instance ? Stats.countsServers(String(instance.loader || ""), String(instance.mcVersion || "")) : true)

    InstancePanel {

        id: head
        framed: true
        objectName: "statsGame"
        width: parent.width
        visible: game.part !== "places"
        title: qsTr("In the game")
        named: game.part.length === 0
        spacing: 16

        trailing: Select {
            id: scopeSelect
            objectName: "statsScope"
            visible: game.instanceId.length > 0 && game.counted.length > 1
            width: Math.min(260, head.width * 0.45)
            implicitHeight: Theme.controlHeightSm
            textRole: "label"
            model: [{ key: "", label: qsTr("Every world and server") }].concat(game.counted.map(p => ({ key: p.key, label: Words.placeName(p) })))
            currentIndex: Math.max(0, model.findIndex(o => o.key === game.scope))
            searchable: game.counted.length > 10
            Accessible.name: qsTr("Which world or server")
            onActivated: index => game.scope = model[index].key
        }

        // Not read yet: the figures' places, so nothing moves when they come.
        Grid {
            visible: game.waiting
            width: parent.width
            columns: game.columns
            columnSpacing: 24
            rowSpacing: 20

            Repeater {
                model: 4

                StatsTile {
                    width: (head.width - head.pad * 2 - (game.columns - 1) * 24) / game.columns
                    label: " "
                    big: true
                    waiting: true
                }
            }
        }

        // Nothing counted anywhere yet.
        EmptyList {
            visible: !game.waiting && !game.hasNumbers
            width: parent.width
            text: game.unreadable.length > 0 ? qsTr("The worlds here could not be read") : qsTr("No statistics yet")
            detail: game.unreadable.length > 0 ? qsTr("Minecraft may have been saving them. They are read again when the game closes.")
                                               : qsTr("Minecraft counts what you mine, build and fight in each world. It shows here once you play.")
        }

        // The four figures, one stop for the keyboard, the controller and a screen reader.
        Item {
            objectName: "statsFigures"
            visible: game.hasNumbers
            width: parent.width
            height: figures.height
            activeFocusOnTab: visible
            Accessible.role: Accessible.StaticText
            Accessible.name: Words.figuresSaid(figures.children)

            Grid {
                id: figures
                width: parent.width
                columns: game.columns
                columnSpacing: 24
                rowSpacing: 22

                readonly property real cellWidth: (width - (columns - 1) * columnSpacing) / columns

                StatsTile {
                    width: parent.cellWidth
                    big: true
                    label: qsTr("Blocks mined")
                    value: Words.countParts(game.totals.mined || 0)[0]
                    unit: Words.countParts(game.totals.mined || 0)[1]
                    detail: game.mostly(game.tops.mined, game.totals.mined || 0, qsTr("Mostly %1, %2"), qsTr("Mostly %1"))
                }
                StatsTile {
                    width: parent.cellWidth
                    big: true
                    label: qsTr("Distance")
                    value: Words.distanceParts(game.all.distance)[0]
                    unit: Words.distanceParts(game.all.distance)[1]
                    detail: Words.distanceLike(game.all.distance)
                }
                StatsTile {
                    width: parent.cellWidth
                    big: true
                    label: qsTr("Deaths")
                    value: Words.count(game.custom["minecraft:deaths"] || 0)
                    // Killed by names only the mobs; falls, lava and the rest are deaths too.
                    detail: (game.custom["minecraft:deaths"] || 0) === 0 ? qsTr("Never")
                          : game.mostly(game.tops.killed_by, game.custom["minecraft:deaths"] || 0, qsTr("Most often by %1, %2 times"), qsTr("Mostly by %1"))
                }
                // Before 1.12 the game has no advancements: what was fought instead.
                StatsTile {
                    width: parent.cellWidth
                    big: true
                    readonly property bool advancements: (game.all.advancementCount || 0) > 0
                    readonly property real kills: game.custom["minecraft:mob_kills"] || game.totals.killed || 0
                    // Each one counted once, however many worlds earned it.
                    label: advancements ? qsTr("Advancements") : qsTr("Mobs killed")
                    value: advancements ? Words.whole(game.distinctAdvancements) : Words.countParts(kills)[0]
                    unit: advancements ? "" : Words.countParts(kills)[1]
                    detail: !advancements ? game.mostly(game.tops.killed, kills, qsTr("Most often %1, %2"), qsTr("Mostly %1"))
                          : game.recentAdvancements > 0 ? (qsTr("%Ln earned in the last 7 days", "", game.recentAdvancements))
                          : game.placesCounted > 1 ? qsTr("Each counted once, from %1 places").arg(Words.whole(game.placesCounted))
                          : game.all.firstAdvancement > 0 ? qsTr("Since %1").arg(Words.date(game.all.firstAdvancement)) : ""
                    detailTone: advancements && game.recentAdvancements > 0 ? Theme.positive : Theme.textDim
                }
            }
            FocusRing {
                visible: parent.activeFocus
                anchors.margins: -8
            }
        }

        StatsSource {
            objectName: "statsSource"
            width: parent.width
            text: game.privacy
            reach: game.reach.text
            actionText: game.reach.action === "agent" ? qsTr("Instance settings")
                      : game.reach.action === "account" ? qsTr("Portal account") : ""
            onActivated: game.reachRequested(game.reach.action)
        }

        // The world or server picked, said plainly.
        Label {
            id: scopedSaid
            visible: game.hasNumbers && game.scoped !== null && game.scoped !== undefined
            width: parent.width
            text: game.scoped ? [Words.placeName(game.scoped), Words.modeLabel(game.scoped.mode, game.scoped.hardcore),
                                 game.scoped.lastPlayed > 0 ? qsTr("last played %1").arg(Words.date(game.scoped.lastPlayed)) : ""].filter(t => t.length > 0).join(", ") : ""
            role: "small"
            color: Theme.textMuted
            elide: Text.ElideRight
        }
        // The numbers and the world are one thing: into it, to its card, and to what was photographed there.
        Flow {
            objectName: "statsPlaceWays"
            visible: scopedSaid.visible && game.instance !== null && (placePlay.visible || placeCard.visible || placeShots.visible)
            x: -8
            width: parent.width + 8
            spacing: 4

            Button {
                id: placePlay
                objectName: "statsPlacePlay"
                readonly property bool world: game.scoped ? game.scoped.kind === "world" : false
                visible: game.scoped ? world || (game.scoped.kind === "server" && game.scoped.name.length > 0) : false
                size: "sm"
                variant: "ghost"
                iconName: "play"
                text: qsTr("Play")
                Accessible.name: game.scoped ? qsTr("Play %1").arg(Words.placeName(game.scoped)) : text
                enabled: game.instance !== null && !game.instance.running
                onClicked: Library.launch(game.instance, world ? { world: game.scoped.folder } : { server: game.scoped.name })
            }
            Button {
                id: placeCard
                objectName: "statsPlaceWorld"
                visible: placePlay.world
                size: "sm"
                variant: "ghost"
                iconName: "globe"
                text: qsTr("Show in Worlds")
                onClicked: game.worldRequested(game.scoped.folder)
            }
            Button {
                id: placeShots
                objectName: "statsPlaceShots"
                visible: game.scopedShots !== null
                size: "sm"
                variant: "ghost"
                iconName: "images"
                text: game.scopedShots ? qsTr("%Ln screenshots", "", game.scopedShots.count) : ""
                onClicked: game.picturesRequested(game.scopedShots.key)
            }
        }
    }

    InstancePanel {

        framed: true
        visible: game.part !== "places" && game.hasNumbers && (game.all.ways || []).length > 0
        objectName: "statsMoves"
        // One stop that reads every way of moving.
        activeFocusOnTab: visible
        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr("Getting around: %1").arg(movesList.Accessible.description)
        width: parent.width
        title: qsTr("Travel")
        spacing: 12

        StatsMoves {
            id: movesList
            width: parent.width
            ways: game.all.ways || []
            modNames: game.modNames
        }
    }

    InstancePanel {

        id: mostPanel
        framed: true
        visible: game.part !== "places" && game.hasNumbers
        objectName: "statsMost"
        width: parent.width
        title: qsTr("Most of all")
        spacing: 0

        // Four lists, so a row is never left with a hole: what the game counts as mined, used (blocks placed
        // among them, and food, tools and the rest), crafted and killed. What killed you is the Deaths figure's.
        readonly property var kinds: ["mined", "used", "crafted", "killed"].filter(k => (game.tops[k] || []).length > 0)
        readonly property int lists: game.width >= 1100 ? Math.min(4, Math.max(1, kinds.length)) : game.width >= 560 ? 2 : 1

        Grid {
            width: parent.width
            columns: mostPanel.lists
            columnSpacing: 32
            rowSpacing: 20

            Repeater {
                model: mostPanel.kinds

                StatsRankList {
                    required property var modelData
                    width: (mostPanel.width - mostPanel.pad * 2 - (mostPanel.lists - 1) * 32) / mostPanel.lists
                    title: Words.kindLabel(modelData)
                    iconName: Words.kindIcon(modelData)
                    items: game.tops[modelData] || []
                    modNames: game.modNames
                    rows: mostPanel.lists === 1 ? 5 : 4
                    // Killed by counts every death, as the Deaths figure does; its list names the mobs among them.
                    total: modelData === "killed" ? (game.custom["minecraft:mob_kills"] || game.totals.killed || 0)
                         : modelData === "killed_by" ? (game.custom["minecraft:deaths"] || game.totals.killed_by || 0) : (game.totals[modelData] || 0)
                    onShowAll: {
                        if (game.listDialog)
                            game.listDialog.openFor(game.instanceId, game.instanceId.length > 0 ? game.scope : "", modelData, game.modNames)
                    }
                }
            }
        }

        // The rest of what the game counts, two to a row, folded away until asked for.
        Item { width: 1; height: 16; visible: facts.rows.length > 0 }
        Rectangle { width: parent.width; height: 1; color: Theme.line; visible: facts.rows.length > 0 }
        Item { width: 1; height: 8; visible: facts.rows.length > 0 }
        Button {
            objectName: "statsMoreNumbers"
            visible: facts.rows.length > 0
            x: -8
            variant: "ghost"
            size: "sm"
            text: facts.open ? qsTr("Fewer numbers") : qsTr("More numbers")
            trailingIconName: facts.open ? "chevron-up" : "chevron-down"
            // Opened, the figures are read from here, where the keyboard stays.
            Accessible.description: facts.open ? Words.figuresSaid(facts.children) : ""
            onClicked: {
                facts.open = !facts.open
                if (facts.open)
                    Qt.callLater(() => Accessible.announce(Words.figuresSaid(facts.children)))
            }
        }
        Grid {
            id: facts
            property bool open: false
            visible: open
            width: parent.width
            columns: mostPanel.lists === 1 ? 1 : 2
            columnSpacing: 32

            readonly property var rows: Words.customs.filter(c => (game.custom[c.id] || 0) > 0)

            Repeater {
                model: facts.rows

                Item {
                    required property var modelData
                    width: (facts.width - (facts.columns - 1) * 32) / facts.columns
                    height: 30

                    readonly property string spoken: qsTr("%1, %2").arg(Words.customLabel(modelData)).arg(Words.customValue(modelData, game.custom[modelData.id]))
                    Accessible.role: Accessible.StaticText
                    Accessible.name: spoken

                    Icon {
                        id: factIcon
                        name: modelData.icon
                        size: 14
                        color: Theme.textDim
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        anchors.left: factIcon.right
                        anchors.leftMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: Words.customLabel(modelData)
                        role: "small"
                        color: Theme.textMuted
                    }
                    Label {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        text: Words.customValue(modelData, game.custom[modelData.id])
                        role: "small"
                        tabular: true
                    }
                }
            }
        }
    }

    InstancePanel {

        framed: true
        visible: game.part !== "places" && game.hasNumbers && (game.all.advancements || []).length > 0
        objectName: "statsAdvancements"
        // One stop that reads the count and the newest ones; the fold button opens the rest.
        activeFocusOnTab: visible
        Accessible.role: Accessible.StaticText
        Accessible.name: [qsTr("Advancements"), note].concat((game.all.advancements || []).slice(0, 6).map(a => qsTr("%1, %2").arg(a.name).arg(Words.date(a.at))))
                         .filter(t => t.length > 0).join(". ")
        width: parent.width
        title: qsTr("Advancements")
        // Each world keeps its own, so with several they are counted in each.
        note: game.placesCounted > 1 && game.all.advancementCount > game.distinctAdvancements
            ? qsTr("%1 different, earned %2 times in %3 places").arg(Words.whole(game.distinctAdvancements)).arg(Words.whole(game.all.advancementCount)).arg(Words.whole(game.placesCounted))
            : game.all.firstAdvancement > 0 ? qsTr("%1 since %2").arg(Words.whole(game.all.advancementCount)).arg(Words.date(game.all.firstAdvancement)) : ""
        spacing: 8

        // Wide, the line on the left and how many in each tab beside it; narrow, the tabs under it.
        Grid {
            id: advGrid
            width: parent.width
            columns: wide ? 2 : 1
            columnSpacing: 40
            rowSpacing: 10

            readonly property bool wide: width >= 820
            // The line as wide as its words need, and the tabs in the rest, so no band is left between them.
            readonly property real listWidth: wide ? Math.min(520, width * 0.5) : width
            readonly property real tabsWidth: wide ? width - listWidth - columnSpacing : width
            readonly property var groups: Object.keys(game.all.advancementGroups || {}).sort((x, y) => game.all.advancementGroups[y] - game.all.advancementGroups[x])
            readonly property int most: groups.length > 0 ? game.all.advancementGroups[groups[0]] : 1

            StatsAdvancements {
                width: advGrid.listWidth
                items: game.all.advancements || []
                modNames: game.modNames
            }
            Column {
                width: advGrid.tabsWidth
                spacing: 4

                Repeater {
                    model: advGrid.groups

                    Item {
                        required property var modelData
                        width: parent.width
                        height: 34

                        Accessible.role: Accessible.StaticText
                        Accessible.name: qsTr("%1, %2").arg(Words.groupLabel(modelData, game.modNames)).arg(Words.whole(game.all.advancementGroups[modelData]))

                        Icon {
                            id: groupIcon
                            y: 4
                            name: Words.groupIcon(parent.modelData)
                            size: 13
                            color: Theme.textDim
                        }
                        Label {
                            anchors.left: groupIcon.right
                            anchors.leftMargin: 8
                            anchors.verticalCenter: groupIcon.verticalCenter
                            width: parent.width - 60
                            text: Words.groupLabel(parent.modelData, game.modNames)
                            role: "small"
                            color: Theme.textMuted
                            elide: Text.ElideRight
                        }
                        Label {
                            anchors.right: parent.right
                            anchors.verticalCenter: groupIcon.verticalCenter
                            text: Words.whole(game.all.advancementGroups[parent.modelData])
                            role: "small"
                            tabular: true
                        }
                        Rectangle {
                            y: 24
                            width: parent.width
                            height: 4
                            radius: 2
                            color: Theme.alpha(Theme.text, Theme.dark ? 0.05 : 0.06)

                            Rectangle {
                                width: Math.max(4, parent.width * game.all.advancementGroups[parent.parent.modelData] / Math.max(1, advGrid.most))
                                height: parent.height
                                radius: 2
                                color: Theme.alpha(Qt.color(Theme.series[0]), 0.45)
                            }
                        }
                    }
                }
            }
        }
    }

    // Each world and server on its own, the one played last first.
    InstancePanel {
        id: placesPanel
        framed: true
        visible: game.part !== "figures" && game.severalPlaces
        named: game.part.length === 0
        objectName: "statsPlaces"
        width: parent.width
        title: qsTr("Worlds and servers")
        note: Words.whole(game.places.length)
        spacing: 2

        // Folded only when it hides at least three; the button stays, as "Show fewer", so the keyboard keeps its place.
        // On a tab of its own there is room for many more.
        readonly property int first: game.part.length === 0 ? 8 : 40
        property bool open: false
        readonly property bool folds: game.places.length > first + 2
        readonly property var rows: folds && !open ? game.places.slice(0, first) : game.places

        StatsPlaceHeader {
            visible: game.counted.length > 0
            width: placesPanel.width - placesPanel.pad * 2 + 16
            x: -8
            roomy: width >= 680
        }
        Repeater {
            model: placesPanel.rows

            StatsPlaceRow {
                required property var modelData
                width: placesPanel.width - placesPanel.pad * 2 + 16
                x: -8
                place: modelData
                selected: game.instanceId.length > 0 && game.scope === modelData.key
                showInstance: game.instanceId.length === 0
                onPicked: {
                    if (game.instanceId.length === 0)
                        game.openInstance(modelData.instanceId, modelData.key)
                    else
                        game.pick(game.scope === modelData.key ? "" : modelData.key)
                }
            }
        }
        Button {
            objectName: "statsPlacesMore"
            visible: placesPanel.folds
            x: -8
            variant: "ghost"
            size: "sm"
            text: placesPanel.open ? qsTr("Show fewer") : qsTr("Show all %1").arg(game.places.length)
            trailingIconName: placesPanel.open ? "chevron-up" : "chevron-down"
            onClicked: placesPanel.open = !placesPanel.open
        }
    }
}
