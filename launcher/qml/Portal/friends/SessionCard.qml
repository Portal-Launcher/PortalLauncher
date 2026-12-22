import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social

// Everyone in game in the same thing, as one card: what it is, who is in it,
// and one way in. The picture is your copy of the pack, or the pack's own icon
// when you do not have it; one nobody can look up shows no picture rather than
// a made up one.
Item {
    id: card

    property string title
    property var members: []           // [{ userId, name, avatar, minecraftName, minecraftUuid }]
    property string instanceId
    property string inviteId
    property string server
    // "open" or "ask": the one friend on this card is in a world you can come into.
    property string world: ""
    property string detail: ""
    property string artId: ""
    // The pack they play when anybody can get it, as its site knows it.
    property string publicPack: ""
    property int since: 0
    property double flashAt: 0
    property bool current: false
    property bool primaryJoin: true
    // How many cards on the page have a Join, to say why this one is the violet one.
    property int joinable: 1
    property string menuUserId: ""

    signal picked()
    signal activated()
    signal memberMenuRequested(string userId, Item anchor, real x, real y)
    signal memberProfileRequested(string userId)
    signal findRequested()
    // The keyboard went onto a face or the button on this card.
    signal focusEntered()

    // The keyboard is on a face or the button rather than on the card.
    readonly property bool inside: Pad.within(card)
    onInsideChanged: if (inside) card.focusEntered()

    // The list that walks the faces and the button. A controller's arrows go to the focused one
    // alone and never on up to the list, so each hands them over itself.
    property Item keyList: null
    function walk(event) {
        if (card.keyList && (event.key === Qt.Key_Left || event.key === Qt.Key_Right || event.key === Qt.Key_Up || event.key === Qt.Key_Down))
            card.keyList.walkStops(event)
    }

    // The faces and the button from left to right, for Left and Right while the list has the keyboard.
    function padStops() {
        const out = []
        for (let i = 0; i < faces.count; i++) {
            const face = faces.itemAt(i)
            if (face)
                out.push(face)
        }
        out.push(card.canJoin ? join : find)
        return out
    }

    readonly property var instance: instanceId.length > 0 && Library.revision >= 0 ? Library.byId(instanceId) : null
    readonly property var invite: inviteId.length > 0 ? Friends.inviteById(inviteId) : null
    readonly property bool canJoin: (world.length > 0 && Together.canJoinWorlds) || instance !== null || invite !== null
    // For the picture only: your own instance that is the same game.
    readonly property var pictured: instance !== null ? instance : artId.length > 0 && Library.revision >= 0 ? Library.byId(artId) : null
    readonly property var known: pictured === null && publicPack.length > 0 && Discover.revision >= 0 ? Discover.packNamed(publicPack) : null
    readonly property bool hot: hover.hovered || current || menuUserId.length > 0
    readonly property string reason: world === "open" ? qsTr("Their world is open to friends")
                                   : world === "ask" ? qsTr("In their own world. Ask, and they can let you in.")
                                   : Social.joinReason(instance, invite, primaryJoin, joinable)

    implicitHeight: 100

    Accessible.role: Accessible.ListItem
    Accessible.name: title
    Accessible.description: Social.peopleLine(members.map(m => m.name)) + ". " + reason
    Accessible.onPressAction: card.activated()

    onFlashAtChanged: {
        if (flashAt > 0 && Date.now() - flashAt < 600)
            flash.restart()
    }

    HoverHandler {
        id: hover
    }
    TapHandler {
        gesturePolicy: TapHandler.ReleaseWithinBounds
        onTapped: card.picked()
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: eventPoint => {
            card.picked()
            if (card.members.length === 1)
                card.memberMenuRequested(card.members[0].userId, card, eventPoint.position.x, eventPoint.position.y)
        }
    }

    Rectangle {
        anchors.fill: parent
        anchors.topMargin: 3
        anchors.bottomMargin: 3
        radius: Theme.radiusLg
        color: card.hot ? Theme.raised : "transparent"

        Behavior on color {
            ColorAnimation { duration: Theme.instant }
        }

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
            visible: card.current && !card.inside
            ringRadius: Theme.radiusLg
        }
    }

    InstanceArt {
        id: art
        // A narrow list keeps its room for the names.
        visible: card.pictured !== null && card.width >= 480
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        width: visible ? 128 : 0
        height: 72
        radius: Theme.radius
        decodeSize: Qt.size(384, 216)
        instance: card.pictured
    }

    // A pack you do not have has no picture to show, so the people in it stand
    // where the picture would be, on a plain dark step.
    Rectangle {
        id: stage
        // Only figures earn the step. Faces that would be bare initials repeat the ones beside the names: then the
        // words take the room instead.
        readonly property bool figures: card.members.some(m => String(m.minecraftUuid || "").length > 0 || String(m.avatar || "").length > 0)
        visible: card.pictured === null && card.width >= 480 && (figures || packIcon.loaded)
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        width: visible ? 128 : 0
        height: 72
        radius: Theme.radius
        color: Theme.sunken
        clip: true

        DiscoverIcon {
            id: packIcon
            anchors.centerIn: parent
            visible: loaded
            size: 56
            source: card.known ? card.known.icon : ""
            name: card.known ? card.known.title : ""
        }

        Row {
            id: crowd
            visible: !packIcon.loaded
            // Smaller the more there are, so three still stand whole on the step.
            readonly property int shown: Math.min(3, card.members.length)
            readonly property int face: shown >= 3 ? 42 : shown === 2 ? 50 : 56

            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 4
            spacing: -6

            Repeater {
                model: card.members.slice(0, crowd.shown)

                FriendAvatar {
                    required property var modelData
                    size: crowd.face
                    name: modelData.name
                    image: String(modelData.avatar)
                    minecraftUuid: modelData.minecraftUuid || ""
                    bust: true
                }
            }
        }
    }

    Column {
        id: body
        anchors.left: art.visible ? art.right : stage.visible ? stage.right : parent.left
        anchors.leftMargin: art.visible || stage.visible ? 16 : 10
        anchors.right: action.left
        anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        spacing: 6

        Label {
            width: parent.width
            text: card.title
            role: "title"
        }

        Row {
            id: people
            width: parent.width
            height: 26
            spacing: 4

            readonly property int room: Math.max(1, Math.floor((width - 120) / 30))
            readonly property int shown: Math.min(card.members.length, card.members.length > room ? room - 1 : room)

            Repeater {
                id: faces
                model: card.members.slice(0, people.shown)

                Item {
                    id: head
                    required property var modelData
                    width: 26
                    height: 26
                    // Reached from the card with Right; Enter opens the profile, the menu key their menu.
                    activeFocusOnTab: true
                    property bool padArrows: card.keyList !== null

                    Accessible.role: Accessible.Button
                    Accessible.name: head.modelData.name
                    Accessible.description: qsTr("Opens their profile")
                    Accessible.onPressAction: card.memberProfileRequested(head.modelData.userId)

                    Keys.onPressed: event => {
                        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                            if (!event.isAutoRepeat)
                                card.memberProfileRequested(head.modelData.userId)
                        } else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
                            card.memberMenuRequested(head.modelData.userId, head, 0, head.height + 4)
                        } else {
                            card.walk(event)
                            return
                        }
                        event.accepted = true
                    }

                    HoverHandler {
                        id: headHover
                        cursorShape: Qt.PointingHandCursor
                    }
                    // A face opens that friend's profile; the right button gives their menu.
                    TapHandler {
                        onTapped: {
                            card.picked()
                            card.memberProfileRequested(head.modelData.userId)
                        }
                    }
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: {
                            card.picked()
                            card.memberMenuRequested(head.modelData.userId, head, 0, head.height + 4)
                        }
                    }
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: -2
                        radius: Theme.radius
                        color: "transparent"
                        border.width: 1
                        border.color: Theme.accentLine
                        visible: headHover.hovered || card.menuUserId === head.modelData.userId
                    }
                    FocusRing {
                        visible: head.activeFocus
                    }
                    FriendAvatar {
                        objectName: "sessionFace-" + head.modelData.userId
                        anchors.fill: parent
                        size: 26
                        name: head.modelData.name
                        image: String(head.modelData.avatar)
                        minecraftUuid: head.modelData.minecraftUuid || ""
                        bust: true
                    }
                    Tip {
                        text: qsTr("%1. Select to open their profile").arg(head.modelData.name)
                        shown: headHover.hovered || head.activeFocus
                    }
                }
            }
            Rectangle {
                visible: card.members.length > people.shown
                width: Math.max(26, more.implicitWidth + 10)
                height: 26
                radius: Theme.radius
                color: Theme.hover

                Label {
                    id: more
                    anchors.centerIn: parent
                    text: "+" + (card.members.length - people.shown)
                    role: "caption"
                    tabular: true
                    color: Theme.textMuted
                }
            }
            Item {
                width: 4
                height: 1
            }
            Label {
                width: Math.max(0, people.width - x)
                anchors.verticalCenter: parent.verticalCenter
                text: Social.peopleLine(card.members.map(m => m.name))
                role: "small"
                color: Theme.textMuted
            }
        }

        Row {
            width: parent.width
            spacing: 10

            Label {
                id: address
                visible: text.length > 0
                width: Math.min(implicitWidth, parent.width * 0.5)
                text: card.server.length > 0 ? card.server : card.detail
                role: "meta"
                color: Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                width: Math.min(implicitWidth, parent.width - (address.visible ? address.width + 10 : 0))
                text: card.reason
                role: "small"
                color: card.primaryJoin && card.joinable > 1 ? Theme.accentText : Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }

    Item {
        id: action
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        width: card.canJoin ? join.width : find.width
        height: 30

        JoinButton {
            id: join
            visible: card.canJoin
            objectName: card.members.length > 0 ? "join-" + card.members[0].userId : ""
            primary: card.primaryJoin
            instance: card.instance
            invite: card.invite
            friendName: card.members.length > 0 ? card.members[0].name : ""
            packName: card.title
            server: card.server
            world: card.world
            friendId: card.members.length > 0 ? card.members[0].userId : ""
            property bool padArrows: card.keyList !== null
            Keys.onPressed: event => card.walk(event)
            onClicked: Friends.join(card.members[0].userId)
        }
        Button {
            id: find
            visible: !card.canJoin
            objectName: card.members.length > 0 ? "sessionFind-" + card.members[0].userId : ""
            size: "sm"
            variant: "ghost"
            iconName: card.publicPack.length > 0 ? "download" : "search"
            text: card.publicPack.length > 0 ? qsTr("Get this pack") : qsTr("Find this pack")
            tip: card.publicPack.length > 0 ? qsTr("Opens %1 in Discover, at the version they play").arg(card.known ? card.known.title : card.title)
                                            : qsTr("Search Discover for %1").arg(card.title)
            property bool padArrows: card.keyList !== null
            Keys.onPressed: event => card.walk(event)
            onClicked: card.findRequested()
        }
    }
}
