import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social

// One friend as a person: head and shoulders with air above, their name, and what they are doing. What can be done
// comes up on the one that is pointed at. It answers to the same calls as FriendRow, which is the same friend in one
// line for whoever has very many.
Item {
    id: tile

    property string userId
    property string name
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
    property bool primaryJoin: true
    property bool grouped: false
    property bool gone: false
    property string nick: ""
    property bool favorite: false
    property bool bell: false
    // What they are up for, or "" for nothing; " " for any game.
    property string up: ""

    signal picked()
    signal activated()
    signal menuRequested(Item anchor, real x, real y)
    signal inviteRequested(Item anchor)
    signal profileRequested()
    signal focusEntered()

    readonly property bool hot: hover.hovered || menuOpen || current || inside
    readonly property bool inside: Pad.within(tile)
    onInsideChanged: if (inside) tile.focusEntered()

    function padStops() {
        const out = []
        if (tools.item)
            out.push(tools.item.invite, tools.item.more)
        if (joinSlot.item)
            out.push(joinSlot.item)
        return out
    }
    property Item keyList: null
    function walk(event) {
        if (tile.keyList && (event.key === Qt.Key_Left || event.key === Qt.Key_Right || event.key === Qt.Key_Up || event.key === Qt.Key_Down))
            tile.keyList.walkStops(event)
    }
    function pointerPick() {
        if (!tile.inside)
            tile.picked()
    }
    readonly property var instance: instanceId.length > 0 ? Library.byId(instanceId) : null
    readonly property var invite: inviteId.length > 0 ? Friends.inviteById(inviteId) : null
    readonly property bool joinable: world.length > 0 || (presence === "playing" && (instance !== null || invite !== null))
    readonly property string shownName: gone ? qsTr("Deleted account") : name
    readonly property bool called: nick.length > 0 && !gone
    readonly property bool other: !called && minecraftName.length > 0 && minecraftName.toLowerCase() !== name.toLowerCase()
    readonly property string status: gone ? (Friends.source === "portal" ? qsTr("Account deleted") : qsTr("Deleted Modrinth account"))
        : up.trim().length > 0 ? qsTr("Up for %1").arg(up) : up.length > 0 ? qsTr("Up for a game")
        : presence === "playing" ? playing
        : presence === "online" ? (idle ? qsTr("Away") : grouped ? "" : qsTr("Online"))
        : lastSeen > 0 ? qsTr("Last online %1").arg(Social.ago(lastSeen)) : ""

    implicitHeight: 178

    Accessible.role: Accessible.ListItem
    Accessible.name: called ? qsTr("%1, %2").arg(nick).arg(shownName) : shownName
    Accessible.description: {
        const said = status.length > 0 ? status : presence === "online" ? qsTr("Online") : presence === "offline" ? qsTr("Offline") : ""
        return favorite ? qsTr("Favorite. %1").arg(said) : said
    }
    Accessible.onPressAction: tile.activated()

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
            tile.picked()
            tile.profileRequested()
        }
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: eventPoint => {
            tile.picked()
            tile.menuRequested(tile, eventPoint.position.x, eventPoint.position.y)
        }
    }

    Rectangle {
        id: plate
        anchors.fill: parent
        anchors.margins: 4
        radius: Theme.radiusLg
        color: tile.hot ? Theme.raised : Theme.surface
        border.width: 1
        border.color: Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.instant }
        }

        // A status change washes the tile once so the eye finds it.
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
            ringRadius: Theme.radiusLg - 3
            visible: tile.current && !tile.inside
        }
    }

    FriendAvatar {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 20
        size: 88
        opacity: tile.presence === "offline" ? 0.75 : 1
        name: tile.shownName
        image: tile.gone ? "" : tile.avatar
        minecraftUuid: tile.minecraftUuid
        bust: true
    }

    Row {
        id: nameRow
        anchors.horizontalCenter: parent.horizontalCenter
        y: tile.status.length > 0 || tile.called || tile.other ? 118 : 127
        spacing: 5

        Label {
            width: Math.min(implicitWidth, tile.width - 28 - (marks.visible ? marks.width + 5 : 0))
            text: tile.called ? tile.nick : tile.shownName
            role: "title"
            font.pixelSize: 15
            color: tile.presence === "offline" ? Theme.textMuted : Theme.text
        }
        Row {
            id: marks
            visible: tile.favorite || tile.bell
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            Icon { visible: tile.favorite; name: "star"; size: 12; color: Theme.accentText }
            Icon { visible: tile.bell; name: "bell"; size: 12; color: Theme.textDim }
        }
    }
    Label {
        visible: !joinSlot.active
        x: 14
        y: 141
        width: parent.width - 28
        horizontalAlignment: Text.AlignHCenter
        // Whoever goes by a name of yours still says who they are, unless they do something worth more.
        text: tile.status.length > 0 ? tile.status : tile.called ? tile.shownName : tile.other ? tile.minecraftName : ""
        role: "small"
        color: tile.up.length > 0 ? Theme.accentText : tile.presence === "playing" ? Theme.textMuted : Theme.textDim
    }

    Loader {
        id: joinSlot
        active: tile.joinable
        visible: active
        anchors.horizontalCenter: parent.horizontalCenter
        y: 139
        sourceComponent: JoinButton {
            objectName: "join-" + tile.userId
            height: 28
            primary: tile.primaryJoin
            instance: tile.instance
            invite: tile.invite
            friendName: tile.name
            packName: tile.playing
            server: tile.server
            world: tile.world
            friendId: tile.userId
            property bool padArrows: tile.keyList !== null
            Keys.onPressed: event => tile.walk(event)
            onClicked: Friends.join(tile.userId)
        }
    }

    Loader {
        id: tools
        active: tile.hot
        visible: active
        anchors.right: parent.right
        anchors.rightMargin: 10
        y: 10
        sourceComponent: Column {
            readonly property Item invite: inviteButton
            readonly property Item more: moreButton

            spacing: 2

            IconButton {
                id: moreButton
                extent: 30
                iconName: "ellipsis"
                tip: qsTr("More")
                property bool padArrows: tile.keyList !== null
                Keys.onPressed: event => tile.walk(event)
                onClicked: {
                    tile.pointerPick()
                    tile.menuRequested(moreButton, 0, moreButton.height + 4)
                }
            }
            IconButton {
                id: inviteButton
                extent: 30
                iconName: "send"
                tip: qsTr("Invite to a pack")
                property bool padArrows: tile.keyList !== null
                Keys.onPressed: event => tile.walk(event)
                onClicked: {
                    tile.pointerPick()
                    tile.inviteRequested(inviteButton)
                }
            }
        }
    }
}
