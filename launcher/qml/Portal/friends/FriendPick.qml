import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social
import "../Format.js" as Format

// One friend in the list beside the picture: who they are, what they are doing, and whether you can come along.
// A click picks them, and the picture shows them.
Item {
    id: row

    property string userId
    property string name
    property string nick: ""
    property string minecraftName: ""
    property string minecraftUuid: ""
    property string avatar
    property string presence
    property string playing
    property string world: ""
    property bool idle: false
    property bool gone: false
    property bool favorite: false
    property bool bell: false
    property double lastSeen: 0
    property double flashAt: 0
    property bool joinable: false      // there is a way to play along
    property bool chosen: false        // the one in the picture
    property bool current: false       // the keyboard is on them
    property bool menuOpen: false

    signal picked()
    signal profileRequested()
    signal menuRequested(real x, real y)

    readonly property string shownName: gone ? qsTr("Deleted account") : nick.length > 0 ? nick : name
    readonly property string along: !joinable ? "" : world === "ask" ? qsTr("Can ask") : qsTr("Can join")
    readonly property string doing: gone ? "" : presence === "playing" ? playing : presence === "online" ? (idle ? qsTr("Away") : qsTr("In Portal"))
                                  : lastSeen > 0 ? Format.ago(lastSeen) : ""

    implicitHeight: 50

    Accessible.role: Accessible.ListItem
    Accessible.name: nick.length > 0 && !gone ? qsTr("%1, %2").arg(nick).arg(name) : shownName
    Accessible.description: [favorite ? qsTr("Favorite") : "", doing, along].filter(s => s.length > 0).join(". ")
    Accessible.selected: chosen
    Accessible.onPressAction: row.picked()

    onFlashAtChanged: {
        if (flashAt > 0 && Date.now() - flashAt < 600)
            flash.restart()
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        gesturePolicy: TapHandler.ReleaseWithinBounds
        onTapped: row.picked()
        onDoubleTapped: row.profileRequested()
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: eventPoint => {
            row.picked()
            row.menuRequested(eventPoint.position.x, eventPoint.position.y)
        }
    }

    Rectangle {
        anchors.fill: parent
        anchors.topMargin: 1
        anchors.bottomMargin: 1
        radius: Theme.radius
        color: row.chosen ? Theme.hover : hover.hovered || row.menuOpen ? Theme.raised : "transparent"

        Behavior on color {
            ColorAnimation { duration: Theme.instant }
        }

        // Whoever just came on or started a game washes their row once, so the eye finds it.
        Rectangle {
            id: wash
            anchors.fill: parent
            radius: parent.radius
            color: Theme.accentWash
            opacity: 0

            SequentialAnimation {
                id: flash
                NumberAnimation { target: wash; property: "opacity"; to: 1; duration: Theme.fast }
                PauseAnimation { duration: Theme.markHold }
                NumberAnimation { target: wash; property: "opacity"; to: 0; duration: Theme.markFade; easing.type: Easing.OutCubic }
            }
        }
        FocusRing {
            anchors.margins: 0
            ringRadius: Theme.radius - 3
            visible: row.current
        }
    }

    FriendAvatar {
        id: face
        x: 8
        anchors.verticalCenter: parent.verticalCenter
        size: 38
        name: row.shownName
        image: row.gone ? "" : row.avatar
        minecraftUuid: row.minecraftUuid
        bust: true
        presence: row.presence
        away: row.presence === "online" && row.idle
    }
    Label {
        id: nameLabel
        x: 57
        y: doingLabel.visible ? 7 : Math.round((parent.height - height) / 2)
        width: Math.min(implicitWidth, (alongLabel.visible ? alongLabel.x - 8 : parent.width - 8) - x - (marks.visibleChildren.length > 0 ? marks.width + 6 : 0))
        text: row.shownName
        role: "strong"
        font.pixelSize: 14
        font.weight: Font.DemiBold
        color: row.presence === "offline" ? Theme.textMuted : Theme.text
    }
    Row {
        id: marks
        anchors.left: nameLabel.right
        anchors.leftMargin: 6
        anchors.verticalCenter: nameLabel.verticalCenter
        spacing: 5

        Icon {
            visible: row.favorite
            name: "star"
            size: 12
            color: Theme.accentText
        }
        Icon {
            visible: row.bell
            name: "bell"
            size: 12
            color: Theme.textDim
        }
    }
    Label {
        id: doingLabel
        visible: text.length > 0
        x: 57
        y: 27
        width: (alongLabel.visible ? alongLabel.x - 8 : parent.width - 8) - x
        text: row.doing
        color: row.presence === "offline" ? Theme.textDim : Theme.textMuted
    }
    Label {
        id: alongLabel
        visible: text.length > 0
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        text: row.along
        color: row.chosen ? Theme.mix(Theme.accentText, Theme.text, 0.3) : Theme.accentText
    }
}
