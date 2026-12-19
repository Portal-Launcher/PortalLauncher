import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social

// One friend: who, what they are doing and for how long, and what you can do
// about it. Join is always visible when it is possible; the rest shows on
// hover or when the row is selected with the keyboard. The row itself opens
// their profile.
Item {
    id: row

    property string userId
    property string name
    property bool recentlyPlayed: false
    property string minecraftName: ""
    property string minecraftUuid: ""
    property string avatar
    property string presence
    property string playing
    property string instanceId
    property string inviteId
    property string server
    property string world: ""
    property string detail: ""
    property bool idle: false
    property int since: 0
    property double lastSeen: 0
    property double flashAt: 0
    property bool current: false
    property bool menuOpen: false
    // False for every Join but the best one on the page, which stays violet.
    property bool primaryJoin: true

    signal picked()
    // Enter on the row, or the press action of a screen reader: join, or open the menu.
    signal activated()
    signal menuRequested(Item anchor, real x, real y)
    signal inviteRequested(Item anchor)
    signal profileRequested()

    readonly property bool hot: hover.hovered || menuOpen || current
    readonly property var instance: instanceId.length > 0 ? Library.byId(instanceId) : null
    readonly property var invite: inviteId.length > 0 ? Friends.inviteById(inviteId) : null
    readonly property bool joinable: world.length > 0 || (presence === "playing" && (instance !== null || invite !== null))
    readonly property color backdrop: hot ? Theme.raised : Theme.window
    // Modrinth answered without them: the account was deleted. Read through ll so it follows.
    readonly property bool gone: Friends.all.length >= 0 && (Friends.byId(userId) || ({})).gone === true
    readonly property string shownName: gone ? qsTr("Deleted account") : name

    implicitHeight: 56

    Accessible.role: Accessible.ListItem
    Accessible.name: shownName
    Accessible.description: statusLabel.text
    Accessible.onPressAction: row.activated()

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
        onTapped: {
            row.picked()
            row.profileRequested()
        }
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: eventPoint => {
            row.picked()
            row.menuRequested(row, eventPoint.position.x, eventPoint.position.y)
        }
    }

    Rectangle {
        id: plate
        anchors.fill: parent
        anchors.topMargin: 2
        anchors.bottomMargin: 2
        radius: Theme.radius
        color: row.hot ? Theme.raised : "transparent"

        Behavior on color {
            ColorAnimation { duration: Theme.instant }
        }

        // A status change washes the row once so the eye finds it.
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
            visible: row.current
        }
    }

    FriendAvatar {
        id: face
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        size: 36
        name: row.shownName
        image: row.gone ? "" : row.avatar
        minecraftUuid: row.minecraftUuid
        bust: true
        presence: row.presence
        ringColor: row.backdrop
        opacity: row.presence === "offline" ? 0.55 : 1
    }

    Label {
        id: nameLabel
        x: 58
        y: 10
        width: Math.max(40, actions.x - x - 12)
        // Their Minecraft name beside the Modrinth one, unless it says the same thing twice.
        text: row.minecraftName.length > 0 && row.minecraftName.toLowerCase() !== row.name.toLowerCase()
              ? row.shownName + "  \u00b7  " + row.minecraftName : row.shownName
        role: "strong"
        font.weight: Font.DemiBold
        color: row.presence === "offline" ? Theme.textMuted : Theme.text
    }

    Row {
        id: statusRow
        x: 58
        y: 30
        width: nameLabel.width
        spacing: 6
        clip: true

        Rectangle {
            visible: row.presence === "playing" && row.instance !== null
            width: 16
            height: 16
            radius: 4
            color: Theme.sunken
            anchors.verticalCenter: parent.verticalCenter

            Image {
                anchors.fill: parent
                anchors.margins: 1
                source: row.instance ? row.instance.icon : ""
                sourceSize: Qt.size(32, 32)
                fillMode: Image.PreserveAspectFit
                asynchronous: true
            }
        }
        Icon {
            visible: row.presence === "playing" && row.instance === null
            name: "gamepad-2"
            size: 14
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            id: statusLabel
            width: Math.min(implicitWidth, statusRow.width - (timeLabel.visible ? timeLabel.implicitWidth + 6 : 0) - (row.presence === "playing" ? 22 : 0))
            text: row.gone ? (Friends.source === "portal" ? qsTr("Account deleted") : qsTr("Deleted Modrinth account"))
                : row.recentlyPlayed ? row.playing + " \u00b7 " + Social.ago(row.lastSeen)
                : row.presence === "playing" ? row.playing
                : row.presence === "online" ? (row.idle ? qsTr("Away") : qsTr("Online"))
                : row.lastSeen > 0 ? qsTr("Last online %1").arg(Social.ago(row.lastSeen)) : Friends.presenceKnown ? qsTr("Offline") : ""
            role: "small"
            color: row.presence === "playing" ? Theme.textMuted : Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            id: timeLabel
            visible: row.presence === "playing" && Friends.capabilities.presenceSince
            text: Social.duration(row.since)
            role: "small"
            tabular: true
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    // Whatever sits last in the row ends at the same edge as the buttons of
    // the requests above and the Add friend button. The tools take their place
    // beside it on hover; the slot is always there so nothing slides.
    Row {
        id: actions
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 6

        Item {
            width: row.recentlyPlayed ? 0 : 62
            height: 30
            anchors.verticalCenter: parent.verticalCenter

            Loader {
                active: row.hot && !row.recentlyPlayed
                visible: active
                anchors.fill: parent
                sourceComponent: Row {
                    spacing: 2

                    IconButton {
                        id: inviteButton
                        extent: 30
                        iconName: "send"
                        tip: qsTr("Invite to a pack")
                        onClicked: {
                            row.picked()
                            row.inviteRequested(inviteButton)
                        }
                    }
                    IconButton {
                        id: moreButton
                        extent: 30
                        iconName: "ellipsis"
                        tip: qsTr("More")
                        onClicked: {
                            row.picked()
                            row.menuRequested(moreButton, 0, moreButton.height + 4)
                        }
                    }
                }
            }
        }
        Loader {
            active: row.joinable
            visible: active
            anchors.verticalCenter: parent.verticalCenter
            sourceComponent: JoinButton {
                objectName: "join-" + row.userId
                primary: row.primaryJoin
                instance: row.instance
                invite: row.invite
                friendName: row.name
                packName: row.playing
                server: row.server
                world: row.world
                friendId: row.userId
                onClicked: Friends.join(row.userId)
            }
        }
    }
}
