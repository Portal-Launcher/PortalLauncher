import QtQuick
import Portal
import Portal.Backend

// Everything about playing in each other's worlds that is going on right now,
// newest need first: a friend asking to come in, the way into a friend's
// world, invites, and your own world with who is in it. Empty, it takes no room.
Column {
    id: panel

    // The card about your own world belongs on the Friends page; the notices over other pages leave it out.
    property bool showWorld: true

    readonly property var visit: Together.visit
    readonly property string step: visit.step || ""
    readonly property string host: visit.name || ""
    readonly property bool any: step.length > 0 || Together.knocks.length > 0 || Together.invites.length > 0 || (showWorld && Together.hosting)

    function gameLine(game) {
        if (!game)
            return ""
        const parts = []
        if (game.minecraft)
            parts.push(qsTr("Minecraft %1").arg(game.minecraft))
        if (game.loaderName)
            parts.push(game.loaderName)
        return parts.join(" · ")
    }

    visible: Together.signedIn && any
    spacing: 10

    // Somebody at the door comes first: they are waiting on you.
    Repeater {
        model: Together.knocks

        TogetherCard {
            required property var modelData

            objectName: "knock-" + modelData.who
            width: panel.width
            tone: "accent"
            who: modelData.name
            uuid: modelData.uuid || ""
            title: qsTr("%1 wants to join your world").arg(modelData.name)
            detail: qsTr("They come into the world you are playing now. You can send them away at any time.")

            Button {
                objectName: "knockLetIn"
                variant: "primary"
                size: "sm"
                iconName: "door-open"
                text: qsTr("Let in")
                onClicked: Together.letIn(modelData.id)
            }
            Button {
                objectName: "knockNotNow"
                size: "sm"
                text: qsTr("Not now")
                tip: qsTr("%1 is told that now is not a good time").arg(modelData.name)
                onClicked: Together.turnAway(modelData.id)
            }
        }
    }

    // The way into a friend's world.
    TogetherCard {
        id: way
        objectName: "visitCard"
        visible: panel.step.length > 0
        width: panel.width
        tone: panel.step === "failed" ? "danger" : panel.step === "there" ? "plain" : "accent"
        who: panel.host
        uuid: panel.visit.uuid || ""
        busy: panel.step === "asking" || panel.step === "waiting" || panel.step === "connecting" || (panel.step === "starting" && !panel.byHand)

        readonly property var instance: (panel.visit.instanceId || "").length > 0 ? Library.byId(panel.visit.instanceId) : null
        readonly property string instanceName: instance ? instance.name : qsTr("Minecraft")

        title: panel.step === "asking" ? qsTr("Asking %1").arg(panel.host)
             : panel.step === "waiting" ? qsTr("Waiting for %1").arg(panel.host)
             : panel.step === "connecting" ? qsTr("Connecting to %1").arg(panel.host)
             : panel.step === "starting" ? (panel.byHand ? qsTr("Ready to join %1").arg(panel.host) : qsTr("Starting %1").arg(way.instanceName))
             : panel.step === "there" ? qsTr("You are in %1's world").arg(panel.host)
             : panel.step === "failed" ? qsTr("Could not join %1").arg(panel.host) : ""
        detail: panel.step === "asking" ? qsTr("Looking for their world.")
              : panel.step === "waiting" ? qsTr("They were asked to let you in. The answer comes from their Portal.")
              : panel.step === "connecting" ? qsTr("Setting up a direct line between your two PCs.")
              : panel.step === "starting" ? (panel.byHand ? qsTr("Minecraft is already running. In Multiplayer, choose Direct Connection and paste this address.")
                                                          : qsTr("The game opens and joins by itself. Nothing to type."))
              : panel.step === "there" ? (panel.byHand ? qsTr("If the game lost the world, the address below still leads there.")
                                                       : qsTr("The line runs straight between your two PCs."))
              : panel.step === "failed" ? (panel.visit.problem || qsTr("Something went wrong on the way.")) : ""

        extra: Rectangle {
            visible: panel.byHand && (panel.visit.address || "").length > 0 && panel.step !== "failed"
            width: parent ? parent.width : 0
            height: 36
            radius: Theme.radius
            color: Theme.sunken
            border.width: 1
            border.color: Theme.line

            Label {
                objectName: "visitAddress"
                x: 12
                width: parent.width - 24 - copy.width - 6
                anchors.verticalCenter: parent.verticalCenter
                text: panel.visit.address || ""
                role: "meta"
                tabular: true
            }
            Button {
                id: copy
                objectName: "visitCopy"
                anchors.right: parent.right
                anchors.rightMargin: 4
                anchors.verticalCenter: parent.verticalCenter
                size: "sm"
                variant: "ghost"
                iconName: "copy"
                text: qsTr("Copy")
                onClicked: Together.copyAddress()
            }
        }

        Button {
            objectName: "visitRetry"
            visible: panel.step === "failed"
            variant: "primary"
            size: "sm"
            iconName: "rotate-cw"
            text: qsTr("Try again")
            onClicked: Together.join(panel.visit.host)
        }
        Button {
            objectName: "visitLeave"
            size: "sm"
            text: panel.step === "failed" ? qsTr("Dismiss") : panel.step === "there" ? qsTr("Disconnect") : qsTr("Cancel")
            tip: panel.step === "there" ? qsTr("Closes the line to %1. The game shows that the connection was lost.").arg(panel.host) : ""
            onClicked: Together.leave()
        }
    }

    readonly property bool byHand: visit.byHand === true

    Repeater {
        model: Together.invites

        TogetherCard {
            required property var modelData

            readonly property bool pack: modelData.kind === "pack"

            objectName: "togetherInvite-" + modelData.id
            width: panel.width
            who: modelData.name
            uuid: modelData.uuid || ""
            title: pack ? qsTr("%1 invites you to a pack").arg(modelData.name) : qsTr("%1 invites you to their world").arg(modelData.name)
            detail: pack ? (modelData.game && modelData.game.name ? modelData.game.name : qsTr("A pack they share"))
                         : (panel.gameLine(modelData.game) || qsTr("They are playing now"))

            Button {
                objectName: "togetherInviteAccept"
                variant: "primary"
                size: "sm"
                iconName: pack ? "download" : "play"
                text: pack ? qsTr("Get the pack") : qsTr("Join")
                onClicked: Together.acceptInvite(modelData.id)
            }
            Button {
                size: "sm"
                text: qsTr("Decline")
                onClicked: Together.declineInvite(modelData.id)
            }
        }
    }

    // Your own world, while you are in one.
    TogetherCard {
        id: mine
        objectName: "worldCard"
        visible: panel.showWorld && Together.hosting
        width: panel.width
        iconName: "globe"

        readonly property var instance: Together.hostingInstance.length > 0 ? Library.byId(Together.hostingInstance) : null
        readonly property int here: Together.guests.filter(g => g.here).length

        title: here === 0 ? qsTr("Your world") : here === 1 ? qsTr("Your world, with 1 friend in it") : qsTr("Your world, with %1 friends in it").arg(here)
        detail: Together.audience === "off" ? qsTr("Closed. Nobody sees that it can be joined, and nobody can ask.")
              : Together.audience === "friends" ? qsTr("Friends come in without asking. It opens for the first one who does.")
              : qsTr("Friends can ask to come in, and you answer each time.")

        extra: [
            Segmented {
                objectName: "worldAudience"
                options: [
                    { value: "off", label: qsTr("Closed") },
                    { value: "ask", label: qsTr("Ask me") },
                    { value: "friends", label: qsTr("Friends") }
                ]
                value: Together.audience
                onPicked: v => {
                    value = Qt.binding(() => Together.audience)
                    Together.audience = v
                }
            },
            Column {
                width: parent ? parent.width : 0
                spacing: 2

                Repeater {
                    model: Together.guests

                    Item {
                        id: guest
                        required property var modelData

                        width: parent.width
                        height: 36

                        FriendAvatar {
                            anchors.verticalCenter: parent.verticalCenter
                            size: 26
                            name: guest.modelData.name
                            minecraftUuid: guest.modelData.uuid || ""
                            bust: (guest.modelData.uuid || "").length > 0
                            presence: guest.modelData.here ? "playing" : ""
                            ringColor: Theme.surface
                        }
                        Label {
                            x: 36
                            width: parent.width - 36 - away.width - 8
                            anchors.verticalCenter: parent.verticalCenter
                            text: guest.modelData.here ? guest.modelData.name : qsTr("%1, on the way in").arg(guest.modelData.name)
                            role: "body"
                            color: guest.modelData.here ? Theme.text : Theme.textMuted
                        }
                        Button {
                            id: away
                            objectName: "sendAway-" + guest.modelData.id
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            size: "sm"
                            variant: "ghost"
                            text: qsTr("Send away")
                            tip: qsTr("Closes the line to %1. They can ask again.").arg(guest.modelData.name)
                            onClicked: Together.sendAway(guest.modelData.id)
                        }
                    }
                }
            },
            Label {
                visible: Together.audience !== "off"
                width: parent ? parent.width : 0
                text: qsTr("A friend who joins connects straight to this PC, so the two of you can see each other's internet address. Nothing about the world is sent to Portal.")
                role: "small"
                color: Theme.textDim
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
        ]
    }
}
