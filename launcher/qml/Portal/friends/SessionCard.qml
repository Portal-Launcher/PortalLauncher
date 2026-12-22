import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social

// Everyone in game in the same thing, as one card: what it is, who is in it,
// and one way in. The picture is your copy of the pack, or the one on the pack's
// page when you do not have it; without either, one of Portal's painted places.
// The first card leads the page: its picture fills it and the words stand on top.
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
    property bool lead: false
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
        if (card.asks)
            out.push(onlyInstall, decline)
        out.push(card.canJoin ? join : find)
        return out
    }

    readonly property var instance: instanceId.length > 0 && Library.revision >= 0 ? Library.byId(instanceId) : null
    readonly property var invite: inviteId.length > 0 ? Friends.inviteById(inviteId) : null
    // The big card is the invite's one place on the page: it carries the other two answers as well.
    readonly property bool asks: lead && invite !== null && instance === null && invite.state === "pending"
    readonly property bool canJoin: (world.length > 0 && Together.canJoinWorlds) || instance !== null || invite !== null
    // For the picture only: your own instance that is the same game.
    readonly property var pictured: instance !== null ? instance : artId.length > 0 && Library.revision >= 0 ? Library.byId(artId) : null
    readonly property var known: pictured === null && publicPack.length > 0 && Discover.revision >= 0 ? Discover.packNamed(publicPack) : null
    // What the picture is of, for a pack that is not in the library.
    readonly property var stand: ({ instanceId: publicPack.length > 0 ? publicPack : title, name: title, posterMark: "",
                                    cover: known !== null && known.cover ? String(known.cover) : "", coverColor: Theme.obsidian })
    readonly property color ink: lead ? Theme.onArt : Theme.text
    readonly property color inkMuted: lead ? Theme.onArtMuted : Theme.textMuted
    readonly property bool hot: hover.hovered || current || menuUserId.length > 0
    readonly property string reason: world === "open" ? qsTr("Their world is open to friends")
                                   : world === "ask" ? qsTr("In their own world. Ask, and they can let you in.")
                                   : Social.joinReason(instance, invite, primaryJoin, joinable)

    implicitHeight: lead ? 227 : 112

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
        color: card.hot && !card.lead ? Theme.raised : "transparent"

        Behavior on color {
            ColorAnimation { duration: Theme.instant }
        }
    }

    InstanceArt {
        id: art
        // A narrow list keeps its room for the names.
        visible: card.lead || card.width >= 480
        // The room a row's hover takes at each side is kept clear, so the big picture ends where the rows do.
        x: 10
        y: card.lead ? 4 : Math.round((card.height - height) / 2)
        width: card.lead ? card.width - 20 : 160
        // Under the big picture there is as much air as between the rows.
        height: card.lead ? card.height - 15 : 90
        radius: card.lead ? Theme.radiusLg : Theme.radius
        decodeSize: card.lead ? Qt.size(1600, 900) : Qt.size(384, 216)
        layout: card.lead ? "banner" : "card"
        instance: card.pictured !== null ? card.pictured : card.stand
    }
    // The words stand down the left side, so that is where any picture gets dark, as far as the longest line goes.
    Rectangle {
        id: shade
        readonly property real reach: Math.max(0.35, Math.min(0.8, (body.x - art.x + Math.max(packName.contentWidth, people.childrenRect.width, foot.childrenRect.width)) / Math.max(1, art.width)))
        visible: card.lead
        anchors.fill: art
        radius: art.radius
        border.width: 1
        border.color: Theme.onArtRim
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, 0.9) }
            GradientStop { position: shade.reach * 0.85; color: Theme.alpha(Theme.obsidian, 0.76) }
            GradientStop { position: Math.min(1, shade.reach + 0.2); color: Theme.alpha(Theme.obsidian, 0.12) }
        }
    }
    // Who is in there, standing in the picture and looking at what the card says. Only people whose skin is known:
    // a letter has its place beside the names. The words come first: as many stand there as leave the name whole.
    TextMetrics {
        id: nameSize
        font: packName.font
        text: card.lead ? card.title : ""
    }
    Row {
        id: crowd
        // A name may be set a little smaller for them, never cut.
        readonly property real words: Math.max(nameSize.advanceWidth * 0.8, 240,
                                               card.asks ? why.implicitWidth + onlyInstall.implicitWidth + decline.implicitWidth + 2 * foot.spacing
                                                         : Math.min(340, why.implicitWidth + (address.visible ? address.implicitWidth + foot.spacing : 0)))
        readonly property real room: action.x - 26 - 14 - body.x - words
        readonly property var known: card.lead ? card.members.filter(m => String(m.minecraftUuid || "").length > 0).slice(0, 3) : []
        // Shoulder to shoulder each takes less than its own width.
        function wide(count) { return 1 + 0.78 * (count - 1) }
        readonly property int many: {
            let n = known.length
            while (n > 0 && room / wide(n) < 112)
                n--
            return n
        }
        readonly property int stand: Math.round(Math.min(190, art.height * (many > 1 ? 0.62 : 0.76), room / wide(Math.max(1, many))))
        visible: many > 0
        x: action.x - width - 26
        y: art.y + art.height - height
        spacing: -Math.round(stand * 0.22)

        Repeater {
            id: figures
            model: crowd.known.slice(0, crowd.many)

            Item {
                id: figure
                required property var modelData
                // Nobody holds a place open for a skin that is not there.
                width: stands.ready ? crowd.stand : 0
                height: crowd.stand

                // Asked for while the card shows, as FriendAvatar does.
                property var skin: ({})
                Binding {
                    target: figure
                    property: "skin"
                    when: figure.visible
                    value: Busts.revision >= 0 ? Busts.player(figure.modelData.minecraftUuid) : ({})
                    restoreMode: Binding.RestoreNone
                }
                Bust {
                    id: stands
                    size: crowd.stand
                    yaw: -26
                    file: figure.skin.file ?? ""
                    slim: figure.skin.slim === true
                }
            }
        }
    }
    // Someone who just came in washes the card once, so the eye finds it.
    Rectangle {
        id: wash
        anchors.fill: parent
        anchors.leftMargin: card.lead ? 10 : 0
        anchors.rightMargin: anchors.leftMargin
        anchors.topMargin: 4
        anchors.bottomMargin: card.lead ? 11 : 4
        radius: Theme.radiusLg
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
        anchors.leftMargin: card.lead ? 10 : 0
        anchors.rightMargin: anchors.leftMargin
        anchors.topMargin: 4
        anchors.bottomMargin: card.lead ? 11 : 4
        visible: card.current && !card.inside
        ringRadius: Theme.radiusLg
    }

    Column {
        id: body
        x: card.lead ? 34 : art.visible ? art.x + art.width + 18 : 10
        y: card.lead ? card.height - 33 - height : Math.round((card.height - height) / 2)
        width: (card.lead && figures.count > 0 && crowd.visible ? crowd.x : action.x) - x - 14
        spacing: card.lead ? 10 : 6

        Label {
            id: packName
            width: parent.width
            text: card.title
            role: card.lead ? "display" : "title"
            font.pixelSize: card.lead ? 46 : 16
            // A long name is set smaller before any of it is cut.
            fontSizeMode: card.lead ? Text.HorizontalFit : Text.FixedSize
            minimumPixelSize: card.lead ? 26 : 16
            color: card.ink
        }

        Row {
            id: people
            width: parent.width
            readonly property int face: card.lead ? 36 : 26
            height: face
            spacing: card.lead ? 6 : 4

            readonly property int room: Math.max(1, Math.floor((width - 120) / (face + spacing)))
            readonly property int shown: Math.min(card.members.length, card.members.length > room ? Math.max(1, room - 1) : room)

            Repeater {
                id: faces
                model: card.members.slice(0, people.shown)

                Item {
                    id: head
                    required property var modelData
                    width: people.face
                    height: people.face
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
                        size: people.face
                        onArt: card.lead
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
                width: Math.max(people.face, more.implicitWidth + 10)
                height: people.face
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
                width: Math.max(0, Math.min(implicitWidth, people.width - x - (sinceLine.visible ? sinceLine.implicitWidth + people.spacing + 6 : 0)))
                anchors.verticalCenter: parent.verticalCenter
                text: Social.peopleLine(card.members.map(m => m.name))
                role: card.lead ? "strong" : "body"
                font.pixelSize: card.lead ? 14 : 13
                color: card.lead ? Theme.onArt : Theme.textMuted
            }
            Label {
                id: sinceLine
                visible: card.since > 0 && Friends.capabilities.presenceSince
                leftPadding: 4
                anchors.verticalCenter: parent.verticalCenter
                text: Social.duration(card.since)
                role: "small"
                font.pixelSize: card.lead ? 13 : 12
                tabular: true
                color: card.lead ? Theme.onArtMuted : Theme.textDim
            }
        }

        Row {
            id: foot
            width: parent.width
            spacing: 10

            Label {
                id: address
                visible: text.length > 0
                width: Math.min(implicitWidth, parent.width * 0.5)
                text: card.server.length > 0 ? card.server : card.detail
                role: "meta"
                font.pixelSize: card.lead ? 13 : 12
                color: card.inkMuted
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                id: why
                width: Math.min(implicitWidth, parent.width - (address.visible ? address.width + 10 : 0))
                text: card.reason
                role: "small"
                font.pixelSize: card.lead ? 13 : 12
                color: card.lead ? Theme.onArtMuted : card.primaryJoin && card.joinable > 1 ? Theme.accentText : Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
            Button {
                id: onlyInstall
                objectName: "leadInviteInstall"
                visible: card.asks
                onArt: true
                size: "sm"
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Only install")
                tip: qsTr("Puts the pack in your library without joining")
                property bool padArrows: card.keyList !== null
                Keys.onPressed: event => card.walk(event)
                onClicked: Friends.acceptInvite(card.invite)
            }
            Button {
                id: decline
                objectName: "leadInviteDecline"
                visible: card.asks
                onArt: true
                size: "sm"
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Decline")
                Accessible.name: qsTr("Decline the invite to %1").arg(card.title)
                property bool padArrows: card.keyList !== null
                Keys.onPressed: event => card.walk(event)
                onClicked: Friends.declineInvite(card.invite)
            }
        }
    }

    Item {
        id: action
        anchors.right: parent.right
        // A word without a plate ends where the page does, its padding hanging over.
        anchors.rightMargin: card.lead ? 34 : card.canJoin ? 10 : 10 - find.rightPadding
        y: card.lead ? card.height - 33 - height : Math.round((card.height - height) / 2)
        width: card.canJoin ? join.width : find.width
        height: card.canJoin ? join.height : find.height

        JoinButton {
            id: join
            visible: card.canJoin
            objectName: card.members.length > 0 ? "join-" + card.members[0].userId : ""
            primary: card.primaryJoin
            large: card.lead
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
            size: card.lead ? "lg" : "sm"
            variant: card.lead ? "secondary" : "ghost"
            onArt: card.lead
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
