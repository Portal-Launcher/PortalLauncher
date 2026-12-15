import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social

// What Portal has seen of a friend's Minecraft player: the names they went by,
// the skins and the capes, each with when. Mojang keeps none of this for anyone
// to ask, so it is only what this PC has seen, and the page says so where the
// record is short instead of looking broken.
Column {
    id: history

    property var player: null
    property string who: ""
    property string pickedSkin: ""
    property string pickedCape: ""

    signal skinPicked(var skin)
    signal capePicked(var cape)

    readonly property var names: player ? player.names : []
    readonly property var skins: player ? player.skins : []
    readonly property var capes: player ? player.capes : []
    readonly property var current: names.length > 0 ? names[0] : null
    // The newest name and the one before it, when there is a stretch between them Portal did not see.
    readonly property var before: names.length > 1 && names[1].dated ? names[1] : null
    readonly property bool unseenChange: current !== null && before !== null && current.dated && current.first - before.last > 2 * 86400000
    readonly property string since: player && player.since > 0 ? Social.day(player.since) : ""

    spacing: 0

    // ---- Names --------------------------------------------------------------------------------

    SectionTitle {
        title: qsTr("Names")
        count: history.names.length
    }

    Column {
        width: parent.width
        spacing: 0

        Repeater {
            model: history.names

            Item {
                id: nameRow
                required property var modelData
                required property int index

                width: history.width
                height: 40

                Rectangle {
                    visible: nameRow.index > 0
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
                Label {
                    id: nameWord
                    x: 0
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, parent.width * 0.5)
                    text: nameRow.modelData.name
                    role: "strong"
                    font.family: Theme.fontMono
                    color: nameRow.modelData.current ? Theme.text : Theme.textMuted
                }
                StatusPill {
                    visible: nameRow.modelData.current
                    anchors.left: nameWord.right
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Now")
                    tone: Theme.accentText
                }
                Label {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, parent.width * 0.48)
                    horizontalAlignment: Text.AlignRight
                    role: "small"
                    tabular: true
                    color: Theme.textDim
                    text: {
                        const n = nameRow.modelData
                        if (!n.dated)
                            return qsTr("Linked by you, no date kept")
                        const when = Social.stretch(n.first, n.last)
                        // A usercache only says roughly when the game last saw the name.
                        if (n.how === "usercache")
                            return qsTr("In a game, about %1").arg(when)
                        return n.current && n.first !== n.last ? qsTr("Since %1").arg(Social.day(n.first)) : when
                    }
                }
            }
        }
    }

    Label {
        visible: history.unseenChange
        width: parent.width
        topPadding: 8
        text: history.before ? qsTr("Changed from %1 between %2 and %3, while Portal was not looking.").arg(history.before.name)
                                .arg(Social.day(history.before.last)).arg(Social.day(history.current.first)) : ""
        role: "small"
        color: Theme.accentText
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }
    Label {
        visible: history.names.length <= 1
        width: parent.width
        topPadding: 8
        text: history.names.length === 0
              ? qsTr("No name seen yet. Mojang no longer tells anyone a player's old names, so Portal keeps each one it sees from now on.")
              : qsTr("Only one name so far. Mojang no longer tells anyone a player's old names, so Portal keeps each new one it sees from %1.")
                .arg(history.since.length > 0 ? history.since : qsTr("today"))
        role: "small"
        color: Theme.textDim
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        lineHeight: 1.2
    }

    Item { width: 1; height: 26 }

    // ---- Skins --------------------------------------------------------------------------------

    SectionTitle {
        title: qsTr("Skins")
        count: history.skins.length
    }

    Flow {
        id: skinWall
        width: parent.width
        spacing: 8

        readonly property int across: Math.max(3, Math.floor((width + spacing) / (112 + spacing)))
        readonly property real tile: Math.min(150, Math.floor((width - (across - 1) * spacing) / across))

        Repeater {
            model: history.skins

            ProfileLookTile {
                required property var modelData
                required property int index
                objectName: "profileSkin-" + index
                width: skinWall.tile
                height: Math.round(skinWall.tile * 1.2) + 50
                skin: modelData
                selected: history.pickedSkin === modelData.key
                onClicked: history.skinPicked(modelData)
            }
        }
    }
    Label {
        width: parent.width
        topPadding: history.skins.length > 0 ? 10 : 0
        text: history.skins.length === 0
              ? qsTr("No skin seen yet. Each one Portal sees on %1 is kept here, from the day it first sees it.").arg(history.who)
              : history.skins.length === 1
                ? qsTr("One skin so far. When %1 changes it, the new one is added here and this one stays.").arg(history.who)
                : qsTr("Select one to see it on the figure.")
        role: "small"
        color: Theme.textDim
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        lineHeight: 1.2
    }

    Item { width: 1; height: 26 }

    // ---- Capes --------------------------------------------------------------------------------

    SectionTitle {
        title: qsTr("Capes")
        count: history.capes.length
    }

    Flow {
        id: capeWall
        width: parent.width
        spacing: 8

        Repeater {
            model: history.capes

            ProfileCapeTile {
                required property var modelData
                required property int index
                objectName: "profileCape-" + index
                cape: modelData
                selected: history.pickedCape === modelData.key
                onClicked: history.capePicked(modelData)
            }
        }
    }
    Label {
        width: parent.width
        topPadding: history.capes.length > 0 ? 10 : 0
        text: {
            if (!history.player || !history.player.capeKnown)
                return qsTr("Portal has not looked at their back yet.")
            if (history.capes.length === 0)
                return qsTr("No cape seen on %1 yet. Mojang only says what a player wears now, not which capes they own.").arg(history.who)
            if (history.player.cape.key === undefined)
                return qsTr("Nothing on their back right now. Mojang only says what a player wears now, not which capes they own.")
            return qsTr("Mojang only says what a player wears now, not which capes they own.")
        }
        role: "small"
        color: Theme.textDim
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        lineHeight: 1.2
    }

    component SectionTitle: Item {
        id: section

        property string title
        property int count: 0

        width: parent ? parent.width : 0
        height: 38

        Label {
            id: heading
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 10
            text: section.title
            role: "title"
        }
        Label {
            visible: section.count > 0
            anchors.left: heading.right
            anchors.leftMargin: 8
            anchors.baseline: heading.baseline
            text: section.count
            role: "small"
            tabular: true
            color: Theme.textDim
        }
    }
}