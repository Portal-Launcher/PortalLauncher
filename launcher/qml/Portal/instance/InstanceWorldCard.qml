import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords

// One world: what it is, how big, when it was last played and backed up.
Item {
    id: card

    property var world: null
    property bool menuOpen: false
    // What Minecraft counted in this world (a place from Stats.game), and whether the cards beside it have a line for that.
    property var counted: null
    property bool showCounted: false

    signal playRequested()
    signal backupRequested()
    signal menuRequested(Item anchor)

    // Lit under the pointer, and while the keyboard is on one of its buttons.
    readonly property bool hot: hover.hovered || menuOpen || Pad.within(card)
    readonly property bool busy: world !== null && world.busy.length > 0
    readonly property var lastBackup: world && world.backups.length > 0 ? world.backups[0] : null

    implicitHeight: showCounted ? 152 : 132
    visible: world !== null

    Accessible.role: Accessible.Grouping
    Accessible.name: world ? world.name : ""

    // The menu key, or X on a controller, from any of its buttons opens the card's menu.
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
            card.menuRequested(more)
            event.accepted = true
        }
    }

    HoverHandler {
        id: hover
    }

    Panel {
        anchors.fill: parent
        interactive: true
        hovered: card.hot
    }

    Rectangle {
        id: tile
        x: 14
        y: 14
        width: 56
        height: 56
        radius: 10
        color: Theme.raised

        // A world that has no icon gets a pattern made from its folder name.
        Loader {
            anchors.fill: parent
            active: card.world !== null && String(card.world.icon).length === 0
            sourceComponent: PixelGlyph {
                name: card.world ? card.world.folder : ""
                cornerRadius: 10
            }
        }
        Cover {
            id: art
            anchors.fill: parent
            radius: 10
            visible: card.world !== null && String(card.world.icon).length > 0
            source: card.world ? card.world.icon : ""
            pixelated: true
            decodeSize: Qt.size(384, 216)
        }
    }

    Label {
        x: 84
        y: 14
        width: parent.width - x - 14
        text: card.world ? card.world.name : ""
        role: "title"
    }
    Row {
        x: 84
        y: 37
        spacing: 6

        Label {
            text: card.world ? InstanceWords.mode(card.world.gameMode) : ""
            role: "small"
            font.weight: Font.Medium
            color: card.world && card.world.gameMode === "hardcore" ? Theme.danger : Theme.textMuted
        }
        Label {
            text: card.world ? "/  " + InstanceWords.difficulty(card.world.difficulty) + (card.world.cheats ? "  /  " + qsTr("Cheats on") : "") : ""
            role: "small"
            color: Theme.textMuted
        }
    }
    Label {
        x: 84
        y: 55
        width: parent.width - x - 14
        text: card.world ? InstanceWords.bytes(card.world.size) + "  /  " + qsTr("Played %1").arg(Format.ago(card.world.lastPlayed).toLowerCase()) : ""
        role: "small"
        color: Theme.textDim
    }

    // In the game: time, blocks mined and advancements, each with its own mark, and what is new this week.
    Row {
        id: figures
        readonly property bool ok: card.counted !== null && card.counted.state === "ok"
        visible: card.showCounted
        x: 84
        y: 76
        spacing: 14
        Accessible.role: Accessible.StaticText
        Accessible.name: ok ? qsTr("%1 in the game, %2 blocks mined, %3 advancements")
                                        .arg(Format.playtime(card.counted.seconds)).arg(Number(card.counted.mined).toLocaleString(Qt.locale(), "f", 0)).arg(Number(card.counted.advancements).toLocaleString(Qt.locale(), "f", 0))
                                      : noneLabel.text

        Label {
            id: noneLabel
            visible: !figures.ok
            text: card.counted === null ? qsTr("Nothing counted yet") : qsTr("Its numbers could not be read")
            role: "small"
            color: Theme.textDim
        }
        Repeater {
            model: figures.ok ? [
                { icon: "clock", text: Format.playtime(card.counted.seconds), on: card.counted.seconds >= 60 },
                { icon: "pickaxe", text: Number(card.counted.mined).toLocaleString(Qt.locale(), "f", 0), on: card.counted.mined > 0 },
                { icon: "trophy", text: Number(card.counted.advancements).toLocaleString(Qt.locale(), "f", 0), on: card.counted.advancements > 0 }
            ].filter(f => f.on) : []

            Row {
                required property var modelData
                spacing: 5
                Icon {
                    name: modelData.icon
                    size: 12
                    color: Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: modelData.text
                    role: "small"
                    tabular: true
                    color: Theme.textMuted
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }
    }
    // Only when it fits whole.
    Label {
        x: figures.x + figures.width + 14
        y: figures.y
        visible: figures.visible && figures.ok && card.counted.recent > 0 && x + implicitWidth <= card.width - 14
        text: figures.ok ? Format.count(card.counted.recent, qsTr("1 new this week"), qsTr("%1 new this week")) : ""
        role: "small"
        color: Theme.positive
    }

    Row {
        id: buttons
        x: 14
        y: card.showCounted ? 106 : 86
        spacing: 6

        Button {
            objectName: "worldPlay"
            size: "sm"
            iconName: "play"
            text: qsTr("Play")
            tip: qsTr("Start the game straight into this world")
            enabled: !card.busy
            onClicked: card.playRequested()
        }
        Button {
            objectName: "worldBackup"
            size: "sm"
            variant: "ghost"
            iconName: "archive"
            text: card.width > 340 ? qsTr("Back up") : ""
            tip: qsTr("Back up now")
            enabled: !card.busy
            onClicked: card.backupRequested()
        }
    }

    Label {
        anchors.left: buttons.right
        anchors.leftMargin: 10
        anchors.right: more.left
        anchors.rightMargin: 6
        anchors.verticalCenter: buttons.verticalCenter
        horizontalAlignment: Text.AlignRight
        role: "small"
        color: card.busy ? Theme.textMuted : Theme.textDim
        text: {
            if (!card.world)
                return ""
            if (card.world.busy === "backup")
                return qsTr("Backing up")
            if (card.world.busy === "restore")
                return qsTr("Restoring")
            if (card.world.busy === "copy")
                return qsTr("Copying")
            return card.lastBackup ? qsTr("Backed up %1").arg(Format.ago(card.lastBackup.when).toLowerCase()) : qsTr("No backups")
        }
    }
    IconButton {
        id: more
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: buttons.verticalCenter
        extent: 28
        iconName: "ellipsis"
        tip: qsTr("More")
        onClicked: card.menuRequested(more)
    }

    ProgressBar {
        visible: card.busy
        x: 14
        width: parent.width - 28
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 6
        implicitHeight: 3
        indeterminate: card.world !== null && card.world.progress < 0
        value: card.world ? card.world.progress : 0
    }
}
