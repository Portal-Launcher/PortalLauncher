import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social

// What waits for an answer from you, over the list of friends: friend requests and packs you were invited to, each in
// one line with its two answers. An invite opens up to say what is in the pack, and stays open while it installs.
Column {
    id: waiting

    property bool portal: false
    // How many show before the rest is one line.
    property int limit: 2
    property bool all: false

    signal navigate(string page, var args)

    // The pack of a link that was just pasted.
    property string foundPack: ""
    // Invites that are opened up, by their id: they stay so when the list changes.
    property var opened: ({})
    // First what is going on already or was just asked for, so it is never behind "Show more".
    readonly property var items: {
        const packs = Friends.invites.map(v => ({ key: "i:" + v.inviteId, person: null, invite: v }))
        const now = p => p.invite.state !== "pending" || (foundPack.length > 0 && p.invite.packId === foundPack)
        return packs.filter(now).concat(Friends.requests.map(r => ({ key: "r:" + r.userId, person: r, invite: null })), packs.filter(p => !now(p)))
    }
    readonly property int shown: all || items.length <= limit ? items.length : limit

    visible: items.length > 0
    spacing: 6

    component Ask: Item {
        id: ask

        property string name
        property string image: ""
        property string uuid: ""
        property string line
        property string yes
        property string yesName
        property string noName
        property string openName
        property string key
        signal agreed()
        signal refused()
        signal opened()

        height: Math.max(56, said.height + 18)

        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusLg
            color: over.hovered ? Theme.raised : Theme.surface
            border.width: 1
            border.color: Theme.line
            Behavior on color { ColorAnimation { duration: Theme.instant } }
            FocusRing {
                visible: ask.activeFocus
                ringRadius: Theme.radiusLg
            }
        }
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: ask.openName
        Accessible.onPressAction: ask.opened()
        Keys.onReturnPressed: ask.opened()
        Keys.onEnterPressed: ask.opened()
        Keys.onSpacePressed: ask.opened()
        HoverHandler {
            id: over
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler {
            onTapped: ask.opened()
        }
        FriendAvatar {
            id: face
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            size: 34
            name: ask.name
            image: ask.image
            minecraftUuid: ask.uuid
            bust: ask.uuid.length > 0
        }
        Column {
            id: said
            x: 54
            anchors.verticalCenter: parent.verticalCenter
            width: no.x - x - 6
            spacing: 1

            Label {
                width: parent.width
                text: ask.name
                role: "strong"
                font.pixelSize: 14
                font.weight: Font.DemiBold
            }
            Label {
                width: parent.width
                text: ask.line
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                lineHeight: 1.15
            }
        }
        IconButton {
            id: no
            objectName: "refuse-" + ask.key
            anchors.right: sure.left
            anchors.rightMargin: 4
            anchors.verticalCenter: parent.verticalCenter
            extent: 32
            iconName: "x"
            tip: qsTr("Decline")
            Accessible.name: ask.noName
            onClicked: ask.refused()
        }
        Button {
            id: sure
            objectName: "agree-" + ask.key
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            text: ask.yes
            Accessible.name: ask.yesName
            onClicked: ask.agreed()
        }
    }

    Repeater {
        model: waiting.items.slice(0, waiting.shown)

        Loader {
            id: one
            required property var modelData
            readonly property var invite: modelData.invite
            readonly property bool open: invite !== null && waiting.opened[invite.inviteId] === true
            // Known by their Minecraft profile once they are a friend.
            readonly property var sender: invite && invite.fromId.length > 0 ? Friends.byId(invite.fromId) : null

            width: waiting.width
            sourceComponent: !invite ? request : open || invite.state !== "pending" ? whole : line

            Component {
                id: request
                Ask {
                    key: one.modelData.person.userId
                    name: one.modelData.person.name
                    image: String(one.modelData.person.avatar)
                    uuid: waiting.portal ? one.modelData.person.userId : ""
                    line: qsTr("Friend request")
                    yes: qsTr("Accept")
                    yesName: qsTr("Accept %1").arg(name)
                    noName: qsTr("Decline %1").arg(name)
                    openName: qsTr("%1 wants to be friends").arg(name)
                    // Who is asking can be looked at before saying yes.
                    onOpened: if (waiting.portal) waiting.navigate("person", { id: key, name: name })
                    onAgreed: Friends.accept(key)
                    onRefused: Friends.decline(key)
                }
            }
            Component {
                id: line
                Ask {
                    key: one.invite.inviteId
                    name: one.invite.from.length > 0 ? one.invite.from : one.invite.pack
                    image: String(one.invite.fromAvatar)
                    uuid: one.sender ? one.sender.minecraftUuid || "" : ""
                    line: one.invite.from.length > 0 ? qsTr("Invites you to %1").arg(one.invite.pack) : qsTr("You are invited to this pack")
                    yes: qsTr("Install")
                    yesName: qsTr("Install %1").arg(one.invite.pack)
                    noName: qsTr("Decline the invite to %1").arg(one.invite.pack)
                    openName: one.invite.from.length > 0 ? qsTr("%1 invited you to %2").arg(one.invite.from).arg(one.invite.pack) : line
                    onOpened: waiting.opened = Object.assign({}, waiting.opened, { [one.invite.inviteId]: true })
                    onAgreed: Friends.acceptInvite(one.invite)
                    onRefused: Friends.declineInvite(one.invite)
                }
            }
            Component {
                id: whole
                PackInviteCard {
                    width: waiting.width
                    invite: one.invite
                    primary: false
                    onOpenRequested: id => waiting.navigate("instance", { id: id })
                }
            }
        }
    }
    Button {
        objectName: "waitingMore"
        visible: waiting.items.length > waiting.limit
        size: "sm"
        variant: "ghost"
        trailingIconName: waiting.all ? "chevron-up" : "chevron-down"
        text: waiting.all ? qsTr("Show fewer") : qsTr("Show %Ln more", "", waiting.items.length - waiting.shown)
        onClicked: waiting.all = !waiting.all
    }
}
