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
    property real gap: 16
    // What reads the whole list of a kind.
    property var listDialog: null
    // The worlds and servers list opens an instance's statistics from the page of every instance.
    signal openInstance(string instanceId)

    property string scope: ""
    readonly property var counted: places.filter(p => p.state === "ok")
    readonly property var unreadable: places.filter(p => p.state === "unreadable" || p.state === "tooBig")
    readonly property var scoped: scope.length > 0 ? places.find(p => p.key === scope) : null
    // The breakdown of the scope; worked out once per change by the backend.
    readonly property var all: {
        Stats.revision
        return Stats.breakdown(instanceId, instanceId.length > 0 ? scope : "")
    }
    readonly property bool hasNumbers: all.state === "ok"
    readonly property bool waiting: readState !== "ready" && places.length === 0
    readonly property var custom: all.custom || ({})
    readonly property var totals: all.totals || ({})
    readonly property var tops: all.top || ({})
    readonly property int columns: width >= 900 ? 4 : width >= 520 ? 2 : 1
    readonly property real weekAgo: Date.now() - 7 * 86400000
    readonly property int recentAdvancements: (all.advancements || []).filter(a => a.at >= weekAgo).length

    // A scope that is gone (the world was deleted) goes back to all of them.
    onPlacesChanged: {
        if (scope.length > 0 && !places.some(p => p.key === scope))
            scope = ""
    }

    spacing: gap

    // Who sees these numbers, in one line.
    readonly property string privacy: {
        if (Together.available && Together.signedIn && Together.prefs.stats !== false)
            return qsTr("Counted by Minecraft on this PC, and kept with your Portal account")
        return qsTr("Counted by Minecraft on this PC. Nothing here leaves it.")
    }

    InstancePanel {
        id: head
        objectName: "statsGame"
        width: parent.width
        title: qsTr("In the game")
        iconName: "pickaxe"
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

        Row {
            spacing: 8
            width: parent.width

            Icon {
                name: "monitor"
                size: 13
                color: Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                width: parent.width - 21
                text: game.privacy
                role: "small"
                color: Theme.textDim
                elide: Text.ElideRight
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        // Not read yet: the figures' places, so nothing moves when they come.
        Grid {
            visible: game.waiting
            width: parent.width
            columns: game.columns
            columnSpacing: 24
            rowSpacing: 20

            Repeater {
                model: 8

                StatsTile {
                    width: (head.width - head.pad * 2 - (game.columns - 1) * 24) / game.columns
                    label: " "
                    waiting: true
                }
            }
        }

        // Nothing counted anywhere yet.
        EmptyList {
            visible: !game.waiting && !game.hasNumbers
            width: parent.width
            text: game.unreadable.length > 0 ? qsTr("The worlds here could not be read") : qsTr("Your numbers start with your next game")
            detail: game.unreadable.length > 0 ? qsTr("Minecraft may have been saving them. They are read again when the game closes.")
                                               : qsTr("Minecraft counts what you mine, build and fight in each world. It shows here once you play.")
        }

        Grid {
            visible: game.hasNumbers
            width: parent.width
            columns: game.columns
            columnSpacing: 24
            rowSpacing: 22

            readonly property real cellWidth: (width - (columns - 1) * columnSpacing) / columns

            StatsTile {
                width: parent.cellWidth
                iconName: "clock"
                label: qsTr("In the game")
                value: Words.hoursOf(game.all.seconds)
                unit: Math.round(game.all.seconds / 3600) === 1 ? qsTr("hour") : qsTr("hours")
                detail: Words.minecraftDays(game.all.seconds)
            }
            StatsTile {
                width: parent.cellWidth
                iconName: "pickaxe"
                label: qsTr("Blocks mined")
                value: Words.countParts(game.totals.mined)[0]
                unit: Words.countParts(game.totals.mined)[1]
                detail: (game.tops.mined || []).length > 0 ? qsTr("Mostly %1").arg(game.tops.mined[0].name.toLowerCase()) : ""
            }
            StatsTile {
                width: parent.cellWidth
                iconName: "boxes"
                label: qsTr("Blocks placed")
                value: Words.countParts(game.totals.placed)[0]
                unit: Words.countParts(game.totals.placed)[1]
                detail: (game.tops.placed || []).length > 0 ? qsTr("Mostly %1").arg(game.tops.placed[0].name.toLowerCase()) : ""
            }
            StatsTile {
                width: parent.cellWidth
                iconName: "route"
                label: qsTr("Distance")
                value: Words.distanceParts(game.all.distance)[0]
                unit: Words.distanceParts(game.all.distance)[1]
                detail: Words.distanceLike(game.all.distance)
            }
            StatsTile {
                width: parent.cellWidth
                iconName: "sword"
                label: qsTr("Mobs killed")
                value: Words.countParts(game.custom["minecraft:mob_kills"] || game.totals.killed)[0]
                unit: Words.countParts(game.custom["minecraft:mob_kills"] || game.totals.killed)[1]
                detail: (game.tops.killed || []).length > 0 ? qsTr("Mostly %1").arg(game.tops.killed[0].name.toLowerCase()) : ""
            }
            StatsTile {
                width: parent.cellWidth
                iconName: "skull"
                label: qsTr("Deaths")
                value: Words.count(game.custom["minecraft:deaths"] || 0)
                detail: (game.tops.killed_by || []).length > 0 ? qsTr("Mostly by %1").arg(game.tops.killed_by[0].name.toLowerCase())
                      : (game.custom["minecraft:deaths"] || 0) === 0 ? qsTr("Not once") : ""
            }
            StatsTile {
                width: parent.cellWidth
                iconName: "trophy"
                label: qsTr("Advancements")
                value: Words.count(game.all.advancementCount || 0)
                detail: game.recentAdvancements > 0 ? (game.recentAdvancements === 1 ? qsTr("1 new this week") : qsTr("%1 new this week").arg(game.recentAdvancements))
                      : game.all.firstAdvancement > 0 ? qsTr("Since %1").arg(Words.date(game.all.firstAdvancement)) : ""
                detailTone: game.recentAdvancements > 0 ? Theme.positive : Theme.textDim
                detailIcon: game.recentAdvancements > 0 ? "sparkles" : ""
            }
            StatsTile {
                width: parent.cellWidth
                iconName: "hammer"
                label: qsTr("Items crafted")
                value: Words.countParts(game.totals.crafted)[0]
                unit: Words.countParts(game.totals.crafted)[1]
                detail: (game.tops.crafted || []).length > 0 ? qsTr("Mostly %1").arg(game.tops.crafted[0].name.toLowerCase()) : ""
            }
        }

        // The world or server picked, said plainly.
        Label {
            visible: game.hasNumbers && game.scoped !== null && game.scoped !== undefined
            width: parent.width
            text: game.scoped ? [Words.placeName(game.scoped), Words.modeLabel(game.scoped.mode, game.scoped.hardcore),
                                 game.scoped.lastPlayed > 0 ? qsTr("last played %1").arg(Words.date(game.scoped.lastPlayed)) : ""].filter(t => t.length > 0).join(", ") : ""
            role: "small"
            color: Theme.textMuted
            elide: Text.ElideRight
        }
    }

    InstancePanel {
        visible: game.hasNumbers && (game.all.ways || []).length > 0
        objectName: "statsMoves"
        width: parent.width
        title: qsTr("Getting around")
        iconName: "footprints"
        note: Words.distance(game.all.distance)
        spacing: 12

        StatsMoves {
            width: parent.width
            ways: game.all.ways || []
            modNames: game.modNames
        }
    }

    InstancePanel {
        id: mostPanel
        visible: game.hasNumbers
        objectName: "statsMost"
        width: parent.width
        title: qsTr("Most of all")
        iconName: "medal"
        spacing: 0

        readonly property int lists: game.width >= 900 ? 3 : game.width >= 560 ? 2 : 1
        readonly property var kinds: ["mined", "placed", "crafted", "killed", "killed_by", "used"].filter(k => (game.tops[k] || []).length > 0)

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
                    tone: modelData === "killed_by" ? Theme.series[1] : modelData === "killed" ? Theme.series[2] : Theme.series[0]
                    onShowAll: {
                        if (game.listDialog)
                            game.listDialog.openFor(game.instanceId, game.instanceId.length > 0 ? game.scope : "", modelData, game.modNames)
                    }
                }
            }
        }

        // The rest of what the game counts, two to a row.
        Item { width: 1; height: 20 }
        Rectangle { width: parent.width; height: 1; color: Theme.line }
        Item { width: 1; height: 12 }
        Grid {
            id: facts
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

                    Accessible.role: Accessible.StaticText
                    Accessible.name: qsTr("%1, %2").arg(Words.customLabel(modelData)).arg(Words.customValue(modelData, game.custom[modelData.id]))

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
        visible: game.hasNumbers && (game.all.advancements || []).length > 0
        objectName: "statsAdvancements"
        width: parent.width
        title: qsTr("Advancements")
        iconName: "trophy"
        note: game.all.firstAdvancement > 0 ? qsTr("%1 since %2").arg(Words.whole(game.all.advancementCount)).arg(Words.date(game.all.firstAdvancement)) : ""
        spacing: 8

        // How many in each tab, as small bars.
        Flow {
            width: parent.width
            spacing: 18

            Repeater {
                model: Object.keys(game.all.advancementGroups || {}).sort((a, b) => game.all.advancementGroups[b] - game.all.advancementGroups[a])

                Row {
                    required property var modelData
                    spacing: 6
                    height: 22

                    Icon {
                        name: Words.groupIcon(modelData)
                        size: 13
                        color: Theme.textDim
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        text: Words.groupLabel(modelData, game.modNames)
                        role: "small"
                        color: Theme.textMuted
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        text: Words.whole(game.all.advancementGroups[modelData])
                        role: "small"
                        tabular: true
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }
        }
        Item { width: 1; height: 6 }
        StatsAdvancements {
            width: parent.width
            items: game.all.advancements || []
            modNames: game.modNames
        }
    }

    // Each world and server on its own, the one played last first.
    InstancePanel {
        id: placesPanel
        visible: game.places.length > 1 || game.unreadable.length > 0
        objectName: "statsPlaces"
        width: parent.width
        title: qsTr("Worlds and servers")
        iconName: "globe"
        note: game.counted.length > 0 ? Words.whole(game.counted.length) : ""
        spacing: 2

        property int shownCount: 8
        readonly property var rows: game.places.slice(0, shownCount)

        Repeater {
            model: placesPanel.rows

            StatsPlaceRow {
                required property var modelData
                width: placesPanel.width - placesPanel.pad * 2 + 16
                x: -8
                place: modelData
                current: game.scope === modelData.key
                showInstance: game.instanceId.length === 0
                onPicked: {
                    if (game.instanceId.length === 0)
                        game.openInstance(modelData.instanceId)
                    else
                        game.scope = game.scope === modelData.key ? "" : modelData.key
                }
            }
        }
        Button {
            visible: game.places.length > placesPanel.shownCount
            x: -8
            variant: "ghost"
            size: "sm"
            text: qsTr("Show all %1").arg(game.places.length)
            trailingIconName: "chevron-down"
            onClicked: placesPanel.shownCount = game.places.length
        }
    }
}
