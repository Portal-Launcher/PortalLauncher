import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords
import "../stats/StatsWords.js" as Words

// One world: what it is, when it was last played and what the game counted in it, how big, and
// when it was backed up.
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
    // Friends can carry it on when nobody of you has time at the same moment.
    property bool canShare: false
    signal shareRequested()

    // Lit under the pointer, and while the keyboard is on one of its buttons.
    readonly property bool hot: hover.hovered || menuOpen || Pad.within(card)
    readonly property bool busy: world !== null && world.busy.length > 0
    readonly property var lastBackup: world && world.backups.length > 0 ? world.backups[0] : null

    implicitHeight: 132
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
    // When it was played, then what Minecraft counted in it: time, blocks mined and advancements, each
    // with its own mark, and what is new this week when that fits whole.
    Row {
        id: figures
        readonly property bool ok: card.counted !== null && card.counted !== undefined && card.counted.state === "ok"
        readonly property bool unreadable: card.counted !== null && card.counted !== undefined && (card.counted.state === "unreadable" || card.counted.state === "tooBig")
        x: 84
        y: 56
        width: parent.width - x - 14
        spacing: 12
        Accessible.role: Accessible.StaticText
        Accessible.name: [played.text,
                          ok ? qsTr("%1 in the game, %2 blocks mined, %3 advancements").arg(Words.span(card.counted.seconds)).arg(Words.whole(card.counted.mined)).arg(Words.whole(card.counted.advancements))
                             : card.showCounted ? countedNone.text : ""].filter(t => t.length > 0).join(", ")

        Label {
            id: played
            text: card.world ? qsTr("Played %1").arg(Format.ago(card.world.lastPlayed).toLowerCase()) : ""
            role: "small"
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            id: countedNone
            visible: card.showCounted && !figures.ok
            text: figures.unreadable ? qsTr("Statistics could not be read") : qsTr("Nothing counted yet")
            role: "small"
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter

            HoverHandler {
                id: noneHover
                enabled: figures.unreadable
            }
            Tip {
                text: card.counted && card.counted.state === "tooBig" ? qsTr("Its statistics file is too big to read") : qsTr("Minecraft may have been saving it. It is read again when the game closes.")
                shown: noneHover.hovered
            }
        }
        Repeater {
            model: figures.ok ? [
                { icon: "clock", text: Words.span(card.counted.seconds), on: card.counted.seconds >= 60 },
                { icon: "pickaxe", text: Words.whole(card.counted.mined), on: card.counted.mined > 0 },
                { icon: "trophy", text: Words.whole(card.counted.advancements), on: card.counted.advancements > 0 }
            ].filter(f => f.on) : []

            Row {
                required property var modelData
                spacing: 5
                anchors.verticalCenter: parent.verticalCenter
                // A figure that does not fit whole is left out, not cut.
                opacity: x + width <= figures.width ? 1 : 0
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
        readonly property real end: figures.childrenRect.width
        x: figures.x + end + 12
        y: figures.y
        visible: figures.ok && card.counted.recent > 0 && x + implicitWidth <= card.width - 14
        text: figures.ok ? Format.count(card.counted.recent, qsTr("1 new in the last 7 days"), qsTr("%1 new in the last 7 days")) : ""
        role: "small"
        color: Theme.positive
    }

    Row {
        id: buttons
        x: 14
        y: 86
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
        IconButton {
            objectName: "worldTogether"
            visible: card.canShare
            anchors.verticalCenter: parent.verticalCenter
            extent: 28
            iconName: "users"
            tip: qsTr("Keep it going together")
            enabled: !card.busy
            onClicked: card.shareRequested()
        }
    }

    Label {
        id: kept

        readonly property string size: card.world && card.world.size >= 0 ? InstanceWords.bytes(card.world.size) + "  /  " : ""
        readonly property string ago: card.lastBackup ? Format.ago(card.lastBackup.when) : ""
        readonly property string backup: card.lastBackup ? qsTr("Backed up %1").arg(ago.toLowerCase()) : qsTr("No backups")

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
            // The size only where there is room for both: when it was backed up matters more. On the smallest cards that
            // is said by the button it stands beside.
            if (whole.advanceWidth < kept.width)
                return whole.text
            return card.lastBackup && alone.advanceWidth >= kept.width ? kept.ago : kept.backup
        }
        Accessible.name: card.busy ? text : whole.text

        TextMetrics {
            id: whole
            font: kept.font
            text: kept.size + kept.backup
        }
        TextMetrics {
            id: alone
            font: kept.font
            text: kept.backup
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
