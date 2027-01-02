import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social
import "../Format.js" as Format

// A friend invited you to their pack. Accept installs it right here, and
// once it is in, Play is the next button.
Item {
    id: card

    property var invite: null
    // Accept (and Play once it is in) is violet only when this is the best thing to do on the page.
    property bool primary: true

    signal openRequested(string instanceId)

    readonly property string phase: invite ? invite.state : "pending"
    readonly property var instance: Library.revision >= 0 && invite && invite.instanceId.length > 0 ? Library.byId(invite.instanceId) : null

    implicitHeight: body.height + 28

    Accessible.role: Accessible.Grouping
    Accessible.name: !invite ? "" : invite.from.length > 0 ? qsTr("%1 invited you to %2").arg(invite.from).arg(invite.pack) : qsTr("Invite to %1").arg(invite.pack)

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: Theme.surface
        border.width: 1
        border.color: card.phase === "installed" ? Theme.line : Theme.accentLine

        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: Theme.accentWash
            opacity: card.phase === "installed" ? 0 : 0.5
        }
    }

    Column {
        id: body
        x: 14
        y: 14
        width: parent.width - 28
        spacing: 0

        Item {
            width: parent.width
            height: 28

            // The inviter stands as their figure when they are a friend linked to a Minecraft profile.
            readonly property var sender: card.invite && card.invite.fromId.length > 0 ? Friends.byId(card.invite.fromId) : null

            FriendAvatar {
                id: face
                visible: card.invite !== null && card.invite.from.length > 0
                width: visible ? size : 0
                size: 28
                anchors.verticalCenter: parent.verticalCenter
                name: card.invite ? card.invite.from : ""
                image: card.invite ? String(card.invite.fromAvatar) : ""
                minecraftUuid: parent.sender ? (parent.sender.minecraftUuid || "") : ""
                bust: true
            }
            Label {
                anchors.left: face.right
                anchors.leftMargin: face.visible ? 8 : 0
                anchors.right: when.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                text: !card.invite ? "" : card.invite.from.length === 0 ? (card.phase === "installed" ? qsTr("Installed") : qsTr("You are invited to a pack")) : card.phase === "installed" ? qsTr("From %1, installed").arg(card.invite.from) : qsTr("%1 invited you to a pack").arg(card.invite.from)
                role: "small"
                color: Theme.textMuted
            }
            Label {
                id: when
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                text: card.invite && card.invite.sentAt > 0 ? Format.ago(card.invite.sentAt) : ""
                role: "caption"
                color: Theme.textDim
            }
        }

        Item { width: 1; height: 8 }

        Label {
            width: parent.width
            text: card.invite ? card.invite.pack : ""
            role: "title"
            wrapMode: Text.WordWrap
            maximumLineCount: 2
        }

        Item { width: 1; height: 5 }

        Row {
            visible: Friends.capabilities.inviteDetails
            spacing: 10

            Label {
                text: card.invite ? card.invite.mcVersion : ""
                role: "meta"
                color: Theme.textMuted
            }
            Label {
                text: card.invite ? card.invite.loader : ""
                role: "meta"
                color: card.invite ? Theme.loaderColor(card.invite.loader) : Theme.textDim
            }
            Label {
                text: card.invite ? qsTr("%Ln mods", "", card.invite.modCount) : ""
                role: "meta"
                color: Theme.textMuted
            }
            Label {
                text: card.invite ? Social.bytes(card.invite.sizeBytes) : ""
                role: "meta"
                color: Theme.textMuted
            }
        }

        Item { width: 1; height: 14 }

        // Waiting for an answer. A second line where the words are long and the window is narrow.
        Flow {
            visible: card.phase === "pending" || card.phase === "failed"
            width: parent.width
            spacing: 8

            Button {
                objectName: "inviteAccept"
                variant: card.primary ? "primary" : "secondary"
                iconName: "download"
                text: qsTr("Accept and install")
                onClicked: Friends.acceptInvite(card.invite)
            }
            Button {
                objectName: "inviteDecline"
                variant: "ghost"
                text: qsTr("Decline")
                onClicked: Friends.declineInvite(card.invite)
            }
        }

        // Installing
        Column {
            visible: card.phase === "installing"
            width: parent.width
            spacing: 8

            ProgressBar {
                width: parent.width
                height: 6
                value: card.invite ? card.invite.progress : 0
            }
            Item {
                width: parent.width
                height: 20

                Label {
                    anchors.left: parent.left
                    anchors.right: percent.left
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: card.invite ? card.invite.stage : ""
                    role: "small"
                    color: Theme.textMuted
                }
                Label {
                    id: percent
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    text: card.invite ? Math.round(card.invite.progress * 100) + "%" : ""
                    role: "small"
                    tabular: true
                    color: Theme.text
                }
            }
        }

        // In the library
        Item {
            visible: card.phase === "installed"
            width: parent.width
            height: Theme.controlHeight

            Row {
                spacing: 8

                Button {
                    objectName: "invitePlay"
                    variant: card.primary ? "primary" : "secondary"
                    iconName: "play"
                    readonly property bool aside: card.instance !== null && card.instance.asideState === "aside"
                    text: aside ? qsTr("Continue") : card.instance && card.instance.running ? qsTr("Playing") : qsTr("Play")
                    busy: card.instance !== null && card.instance.launching
                    enabled: card.instance !== null && (aside || !card.instance.running)
                    onClicked: Library.launch(card.instance)
                }
                Button {
                    text: qsTr("Open")
                    onClicked: card.openRequested(card.invite.instanceId)
                }
            }
            IconButton {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                extent: 30
                iconName: "x"
                tip: qsTr("Dismiss")
                onClicked: Friends.dismissInvite(card.invite)
            }
        }
    }
}
