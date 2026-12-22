import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social

// Someone who was in your game: their figure, their Minecraft name, and either
// the friend they are linked to or when you last saw them. Selecting one
// links them to a friend.
Item {
    id: tile

    property var player: null   // { uuid, name, avatar, instance, lastSeen, friendName, friendId }

    signal activated()
    signal menuRequested(real x, real y)

    readonly property bool linked: player !== null && player.friendName.length > 0

    implicitHeight: 112
    activeFocusOnTab: true

    Accessible.role: Accessible.Button
    Accessible.name: player ? player.name : ""
    Accessible.description: linked ? qsTr("Linked to %1").arg(player.friendName) : qsTr("Seen %1").arg(player ? Social.ago(player.lastSeen) : "")
    Accessible.onPressAction: tile.activated()

    Keys.onReturnPressed: tile.activated()
    Keys.onEnterPressed: tile.activated()
    Keys.onSpacePressed: tile.activated()

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        onTapped: tile.activated()
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: eventPoint => tile.menuRequested(eventPoint.position.x, eventPoint.position.y)
    }
    Keys.onMenuPressed: tile.menuRequested(tile.width / 2, tile.height / 2)

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: hover.hovered ? Theme.raised : "transparent"

        Behavior on color {
            ColorAnimation { duration: Theme.instant }
        }

        FocusRing {
            visible: tile.activeFocus
            ringRadius: Theme.radiusLg
        }
    }

    FriendAvatar {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 10
        size: 52
        name: tile.player ? tile.player.name : ""
        image: tile.player ? String(tile.player.avatar) : ""
        minecraftUuid: tile.player ? tile.player.uuid : ""
        bust: true
    }

    Column {
        x: 6
        y: 68
        width: parent.width - 12
        spacing: 1

        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: tile.player ? tile.player.name : ""
            role: "small"
            font.weight: Font.DemiBold
            color: Theme.text
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            // The friend they are, when that says something their own name does not; else when they were here.
            text: !tile.player ? ""
                : tile.linked && tile.player.friendName.toLowerCase() !== tile.player.name.toLowerCase() ? tile.player.friendName
                : tile.player.days > 1 ? qsTr("%Ln days", "", tile.player.days)
                : Social.ago(tile.player.lastSeen)
            role: "caption"
            color: tile.linked ? Theme.accentText : Theme.textDim
        }
    }

    Tip {
        text: !tile.player ? ""
            : tile.linked ? qsTr("Linked to %1. Seen in %2, %3.").arg(tile.player.friendName).arg(tile.player.instance).arg(Social.ago(tile.player.lastSeen))
            : qsTr("Seen in %1, %2. Select to link them to a friend.").arg(tile.player.instance).arg(Social.ago(tile.player.lastSeen))
        shown: hover.hovered || tile.activeFocus
    }
}
