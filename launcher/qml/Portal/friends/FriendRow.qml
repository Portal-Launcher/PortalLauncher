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
    property string up: ""             // up for a game: which, or a blank for any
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
    // Under the heading that already says "Online" or "Offline" a row only says what that does not.
    property bool grouped: false
    readonly property string plainState: presence === "online" ? qsTr("Online") : presence === "offline" ? qsTr("Offline") : ""

    signal picked()
    // Enter on the row, or the press action of a screen reader: join, or open the menu.
    signal activated()
    signal menuRequested(Item anchor, real x, real y)
    signal inviteRequested(Item anchor)
    signal profileRequested()
    // The keyboard went onto one of the row's own buttons.
    signal focusEntered()

    readonly property bool hot: hover.hovered || menuOpen || current
    // The keyboard is on one of the row's buttons rather than on the row.
    readonly property bool inside: Pad.within(row)
    onInsideChanged: if (inside) row.focusEntered()

    // The row's buttons from left to right, for Left and Right while the list has the keyboard.
    function padStops() {
        const out = []
        if (tools.item)
            out.push(tools.item.invite, tools.item.more)
        if (joinSlot.item)
            out.push(joinSlot.item)
        return out
    }
    // The list that walks the buttons. A controller's arrows go to the focused button alone and
    // never on up to the list, so each button hands them over itself.
    property Item keyList: null
    function walk(event) {
        if (row.keyList && (event.key === Qt.Key_Left || event.key === Qt.Key_Right || event.key === Qt.Key_Up || event.key === Qt.Key_Down))
            row.keyList.walkStops(event)
    }
    // A button pressed from the keyboard is already on its row; only the pointer has a row to pick.
    function pointerPick() {
        if (!row.inside)
            row.picked()
    }
    readonly property var instance: instanceId.length > 0 ? Library.byId(instanceId) : null
    readonly property var invite: inviteId.length > 0 ? Friends.inviteById(inviteId) : null
    readonly property bool joinable: world.length > 0 || (presence === "playing" && (instance !== null || invite !== null))
    // The account behind them was deleted.
    property bool gone: false
    // The player's own notes: what they call them, a favourite, and whether they hear about an open world.
    property string nick: ""
    property bool favorite: false
    property bool bell: false
    readonly property string shownName: gone ? qsTr("Deleted account") : name

    implicitHeight: 62

    Accessible.role: Accessible.ListItem
    Accessible.name: nick.length > 0 && !gone ? qsTr("%1, %2").arg(nick).arg(shownName) : shownName
    readonly property string said: statusLabel.text.length > 0 ? statusLabel.text : plainState
    Accessible.description: favorite ? qsTr("Favorite. %1").arg(said) : said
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

        // The row fills the list to its edge, so the ring stays inside it.
        FocusRing {
            anchors.margins: 0
            ringRadius: Theme.radius - 3
            visible: row.current && !row.inside
        }
    }

    FriendAvatar {
        id: face
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        size: 42
        name: row.shownName
        image: row.gone ? "" : row.avatar
        minecraftUuid: row.minecraftUuid
        bust: true
        presence: row.presence
        away: row.presence === "online" && row.idle
    }

    // What the player calls them first and who they are beside it. Else their Minecraft name beside the Modrinth one,
    // unless it says the same thing twice. Where there is no room for both, the second is the one that stays whole.
    Label {
        id: calledLabel
        readonly property bool calls: row.nick.length > 0 && !row.gone
        readonly property bool two: calls || (row.minecraftName.length > 0 && row.minecraftName.toLowerCase() !== row.name.toLowerCase())
        x: 66
        y: nameLabel.y
        width: two ? Math.min(implicitWidth, Math.max(24, nameLabel.room - nameLabel.implicitWidth)) : 0
        visible: two
        text: calls ? row.nick : row.shownName
        role: "title"
        color: row.presence === "offline" ? Theme.textMuted : Theme.text
    }
    Label {
        id: nameLabel
        readonly property real room: Math.max(40, actions.x - 66 - 12 - marks.width)
        x: 66 + calledLabel.width
        // In the middle while there is nothing to say below it.
        y: statusLabel.text.length > 0 ? 11 : (row.height - height) / 2
        width: Math.min(implicitWidth, room - calledLabel.width)
        text: calledLabel.two ? " (" + (calledLabel.calls ? row.shownName : row.minecraftName) + ")" : row.shownName
        role: calledLabel.two ? "body" : "title"
        font.pixelSize: 15
        color: calledLabel.two ? Theme.textDim : row.presence === "offline" ? Theme.textMuted : Theme.text
    }

    Row {
        id: marks
        anchors.left: nameLabel.right
        anchors.verticalCenter: nameLabel.verticalCenter
        leftPadding: visibleChildren.length > 0 ? 7 : 0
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

    Row {
        id: statusRow
        x: 66
        y: 34
        width: Math.max(40, actions.x - x - 12)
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
                : row.recentlyPlayed ? row.playing + ", " + Social.ago(row.lastSeen)
                : row.presence === "playing" ? row.playing
                : row.up.trim().length > 0 ? qsTr("Up for %1").arg(row.up) : row.up.length > 0 ? qsTr("Up for a game")
                : row.presence === "online" ? (row.idle ? qsTr("Away") : row.grouped ? "" : qsTr("Online"))
                : row.lastSeen > 0 ? qsTr("Last online %1").arg(Social.ago(row.lastSeen)) : Friends.presenceKnown && !row.grouped ? qsTr("Offline") : ""
            role: "small"
            color: row.up.length > 0 ? Theme.accentText : row.presence === "playing" ? Theme.textMuted : Theme.textDim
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
                id: tools
                active: row.hot && !row.recentlyPlayed
                visible: active
                anchors.fill: parent
                sourceComponent: Row {
                    readonly property Item invite: inviteButton
                    readonly property Item more: moreButton

                    spacing: 2

                    IconButton {
                        id: inviteButton
                        extent: 30
                        iconName: "send"
                        tip: qsTr("Invite to a pack")
                        property bool padArrows: row.keyList !== null
                        Keys.onPressed: event => row.walk(event)
                        onClicked: {
                            row.pointerPick()
                            row.inviteRequested(inviteButton)
                        }
                    }
                    IconButton {
                        id: moreButton
                        extent: 30
                        iconName: "ellipsis"
                        tip: qsTr("More")
                        property bool padArrows: row.keyList !== null
                        Keys.onPressed: event => row.walk(event)
                        onClicked: {
                            row.pointerPick()
                            row.menuRequested(moreButton, 0, moreButton.height + 4)
                        }
                    }
                }
            }
        }
        Loader {
            id: joinSlot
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
                property bool padArrows: row.keyList !== null
                Keys.onPressed: event => row.walk(event)
                onClicked: Friends.join(row.userId)
            }
        }
    }
}
