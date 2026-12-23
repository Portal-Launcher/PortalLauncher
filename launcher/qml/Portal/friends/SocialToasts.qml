import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social
import "../Format.js" as Format

// Notices you can act on without leaving what you are doing: a friend
// started a pack you can join, or someone invited you to theirs. They sit
// under the top bar, away from the ordinary toasts.
Item {
    id: host

    // Pages that already show this (the Friends page) turn the notices off.
    property bool quiet: false

    signal openRequested(string instanceId)
    signal friendsRequested()

    width: 372
    height: stack.height

    // The page that shows all of this anyway takes over what is still up here.
    onQuietChanged: if (quiet) cards.clear()

    function push(kind, userId, inviteId) {
        if (quiet)
            return
        for (let i = 0; i < cards.count; i++) {
            const c = cards.get(i)
            if (c.kind === kind && c.userId === userId && c.inviteId === inviteId)
                return
        }
        cards.append({ kind: kind, userId: userId, inviteId: inviteId })
        if (cards.count > 3)
            cards.remove(0)
    }

    function drop(userId, inviteId) {
        for (let i = cards.count - 1; i >= 0; i--) {
            const c = cards.get(i)
            if (c.userId === userId && c.inviteId === inviteId)
                cards.remove(i)
        }
    }

    ListModel {
        id: cards
    }

    Connections {
        target: Friends
        function onStartedPlaying(friend) {
            host.push("playing", friend.userId, "")
        }
        function onWorldOpened(friend) {
            // Not in the middle of a game of one's own.
            if (Library.running.length > 0)
                return
            host.drop(friend.userId, "")
            host.push("world", friend.userId, "")
        }
        function onInviteReceived(invite) {
            host.push("invite", "", invite.inviteId)
        }
        // Somebody said "I'm in". On the Friends page the card says it already.
        function onWantsIn(userId, name) {
            host.drop(userId, "")
            host.push("in", userId, "")
        }
    }

    Column {
        id: stack
        width: parent.width
        spacing: 8

        move: Transition {
            NumberAnimation { properties: "y"; duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }

        Repeater {
            model: cards

            Item {
                id: card

                required property int index
                required property string kind
                required property string userId
                required property string inviteId

                readonly property var friend: userId.length > 0 ? Friends.byId(userId) : null
                readonly property string called: !friend ? "" : friend.nick ? friend.nick : friend.name
                readonly property var invite: inviteId.length > 0 ? Friends.inviteById(inviteId) : null
                readonly property var instance: {
                    if (kind !== "invite")
                        return friend && friend.instanceId.length > 0 ? Library.byId(friend.instanceId) : null
                    return invite && invite.instanceId.length > 0 ? Library.byId(invite.instanceId) : null
                }
                readonly property var friendInvite: friend && friend.inviteId.length > 0 ? Friends.inviteById(friend.inviteId) : null
                readonly property bool installing: invite !== null && invite.state === "installing"
                readonly property bool installed: invite !== null && invite.state === "installed"
                // Stays up while something it started is still going.
                readonly property bool holding: installing || (instance !== null && instance.launching) || (friendInvite !== null && friendInvite.state === "installing")
                // A world that closed before anybody looked is no news any more.
                readonly property bool gone: kind === "in" ? friend === null : kind === "invite" ? invite === null : friend === null || friend.presence !== "playing" || (kind === "world" && friend.world.length === 0)

                width: stack.width
                height: body.height + 28
                opacity: 0

                Component.onCompleted: {
                    opacity = 1
                    slide.x = 0
                }
                onGoneChanged: if (gone) host.drop(userId, inviteId)

                Accessible.role: Accessible.AlertMessage
                Accessible.name: titleLabel.text + ". " + detailLabel.text

                Behavior on opacity {
                    NumberAnimation { duration: Theme.normal }
                }

                transform: Translate {
                    id: slide
                    x: 28
                    Behavior on x {
                        NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                    }
                }

                Timer {
                    interval: card.kind === "invite" ? 14000 : 9000
                    running: !cardHover.hovered && !Pad.within(card) && !card.holding
                    onTriggered: host.drop(card.userId, card.inviteId)
                }
                HoverHandler {
                    id: cardHover
                }

                SoftShadow {
                    anchors.fill: panel
                    offset.y: 10
                    radius: panel.radius
                    blur: 28
                    color: Theme.alpha(Theme.obsidian, Theme.dark ? 0.5 : 0.2)
                }
                Rectangle {
                    id: panel
                    anchors.fill: parent
                    radius: Theme.radiusLg
                    color: Theme.raised
                    border.width: 1
                    border.color: Theme.lineStrong
                }

                // An invite that does not say who sent it shows what it is, not a question mark.
                Rectangle {
                    visible: card.kind === "invite" && (!card.invite || card.invite.from.length === 0)
                    x: 14
                    y: 14
                    width: 36
                    height: 36
                    radius: Math.round(36 * 0.24)
                    color: Theme.accentWash

                    Icon {
                        anchors.centerIn: parent
                        name: "package"
                        size: 18
                        color: Theme.accentText
                    }
                }
                FriendAvatar {
                    visible: card.kind !== "invite" || (card.invite !== null && card.invite.from.length > 0)
                    x: 14
                    y: 14
                    size: 36
                    name: card.kind !== "invite" ? (card.friend ? card.friend.name : "") : (card.invite ? card.invite.from : "")
                    image: card.kind !== "invite" ? (card.friend ? String(card.friend.avatar) : "") : (card.invite ? String(card.invite.fromAvatar) : "")
                    presence: card.kind !== "invite" ? "online" : ""
                    minecraftUuid: card.kind !== "invite" && card.friend ? (card.friend.minecraftUuid || "") : ""
                    bust: true
                }

                Column {
                    id: body
                    x: 62
                    y: 14
                    width: parent.width - 62 - 40
                    spacing: 0

                    Label {
                        id: titleLabel
                        width: parent.width
                        text: card.kind === "in" ? qsTr("%1 is in").arg(card.called) : card.kind === "world" ? (!card.friend ? "" : card.friend.world === "ask" ? qsTr("You can ask to join %1").arg(card.called) : qsTr("%1's world is open to you").arg(card.called))
                            : card.kind === "playing" ? (card.friend ? qsTr("%1 started playing").arg(card.called) : "")
                            : !card.invite ? "" : card.installed ? qsTr("%1 is installed").arg(card.invite.pack) : card.invite.from.length > 0 ? qsTr("%1 invited you to a pack").arg(card.invite.from) : qsTr("You are invited to a pack")
                        role: "strong"
                        font.weight: Font.DemiBold
                    }
                    Item { width: 1; height: 2 }
                    Label {
                        id: detailLabel
                        width: parent.width
                        text: card.kind === "in" ? (Together.hosting ? qsTr("You can invite them into your world on the Friends page.") : qsTr("Once you play, you can ask them into your world on the Friends page."))
                            : card.kind !== "invite" ? (card.friend ? card.friend.playing + (card.friend.server.length > 0 ? qsTr(", on %1").arg(card.friend.server) : "") : "")
                            : card.invite ? (card.installing ? card.invite.stage : card.installed ? (card.invite.from.length > 0 ? qsTr("From %1. It is in your library.").arg(card.invite.from) : qsTr("It is in your library."))
                                : card.invite.pack) : ""
                        role: "small"
                        color: Theme.textMuted
                    }
                    Item { width: 1; height: 12 }

                    ProgressBar {
                        visible: card.installing
                        width: parent.width + 26
                        height: visible ? 6 : 0
                        value: card.invite ? card.invite.progress : 0
                    }

                    Row {
                        visible: !card.installing
                        spacing: 6

                        Loader {
                            active: card.kind !== "invite" && card.kind !== "in" && card.friend !== null
                            visible: active
                            sourceComponent: JoinButton {
                                objectName: "toastJoin"
                                height: Theme.controlHeightSm
                                instance: card.instance
                                invite: card.friendInvite
                                friendName: card.friend ? card.friend.name : ""
                                packName: card.friend ? card.friend.playing : ""
                                server: card.friend ? card.friend.server : ""
                                world: card.friend ? (card.friend.world || "") : ""
                                friendId: card.userId
                                onClicked: Friends.join(card.userId)
                            }
                        }
                        Button {
                            objectName: "toastAccept"
                            visible: card.kind === "invite" && !card.installed
                            size: "sm"
                            variant: "primary"
                            iconName: "download"
                            text: qsTr("Accept and install")
                            onClicked: Friends.acceptInvite(card.invite)
                        }
                        Button {
                            objectName: "toastPlay"
                            visible: card.kind === "invite" && card.installed
                            size: "sm"
                            variant: "primary"
                            iconName: "play"
                            text: qsTr("Play")
                            onClicked: {
                                Library.launch(card.instance)
                                host.drop(card.userId, card.inviteId)
                            }
                        }
                        Button {
                            visible: card.kind === "invite" && card.installed
                            size: "sm"
                            text: qsTr("Open")
                            onClicked: {
                                host.openRequested(card.invite.instanceId)
                                host.drop(card.userId, card.inviteId)
                            }
                        }
                        Button {
                            objectName: "toastPack"
                            visible: card.kind === "in"
                            size: "sm"
                            iconName: "users"
                            text: qsTr("See who is in")
                            onClicked: {
                                host.friendsRequested()
                                host.drop(card.userId, card.inviteId)
                            }
                        }
                        Button {
                            visible: !card.installed
                            size: "sm"
                            variant: "ghost"
                            text: card.kind === "in" ? qsTr("Close") : qsTr("Not now")
                            onClicked: host.drop(card.userId, card.inviteId)
                        }
                    }
                }

                IconButton {
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    y: 6
                    extent: 28
                    iconName: "x"
                    iconSize: 14
                    tip: qsTr("Dismiss")
                    onClicked: host.drop(card.userId, card.inviteId)
                }
            }
        }
    }
}
