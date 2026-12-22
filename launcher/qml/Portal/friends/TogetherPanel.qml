import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// Everything about playing in each other's worlds that is going on right now,
// newest need first: a friend asking to come in, the way into a friend's
// world, invites, and your own world with who is in it, or why it cannot be
// opened. Empty, it takes no room.
Column {
    id: panel

    // The card about your own world belongs on the Friends page; the notices over other pages leave it out.
    property bool showWorld: true
    // Over another page: the cards lift off it, and a visit that needs nothing from you makes no card.
    property bool floating: false

    readonly property var visit: Together.visit
    readonly property string step: visit.step || ""
    readonly property string host: visit.name || ""
    readonly property bool byHand: visit.byHand === true || steppedOut
    // Out to the title screen, with the way back still open.
    readonly property bool steppedOut: step === "there" && visit.left === true
    readonly property bool showVisit: step.length > 0 && !(floating && step === "there")
    // Over another page an invite that was put aside waits under the bell; on the Friends page every one shows.
    readonly property var invites: floating ? Together.invites.filter(v => ShareFlow.setAside.indexOf(v.id) < 0) : Together.invites
    readonly property bool any: showVisit || Together.knocks.length > 0 || invites.length > 0 || (showWorld && (Together.hosting || Together.worldsShut))
    // One violet button at a time: whoever is waiting on you first, then a way in that failed, then the newest invite.
    readonly property string lead: Together.knocks.length > 0 ? "knock" : step === "failed" ? "visit" : invites.length > 0 ? "invite" : ""

    // How long an invite stands, as the service keeps it: a world for half an hour, a pack for a week.
    function inviteLife(invite) {
        return invite.kind === "pack" ? 7 * 24 * 3600 * 1000 : 30 * 60 * 1000
    }
    function inviteWhen(invite) {
        const left = Math.max(0, (invite.expires || 0) - panel.now)
        const sent = (invite.expires || 0) - inviteLife(invite)
        const mins = Math.max(1, Math.round(left / 60000))
        const ends = left >= 48 * 3600 * 1000 ? qsTr("ends in %n day(s)", "", Math.round(left / 86400000))
                   : left >= 2 * 3600 * 1000 ? qsTr("ends in %n hour(s)", "", Math.round(left / 3600000))
                   : qsTr("ends in %n min", "", mins)
        return qsTr("Invited %1, %2").arg(Format.ago(sent).toLowerCase()).arg(ends)
    }

    // How long somebody stays at the door, as the service keeps it.
    readonly property int knockLife: 60000
    property real now: Date.now()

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

    add: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.normal }
    }
    move: Transition {
        NumberAnimation { properties: "y"; duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }

    // A knock counts down by the second; an invite's age and end only move by the minute.
    Timer {
        interval: Together.knocks.length > 0 ? 1000 : 30000
        repeat: true
        running: panel.visible && (Together.knocks.length > 0 || panel.invites.length > 0)
        triggeredOnStart: true
        onTriggered: panel.now = Date.now()
    }

    // Somebody at the door comes first: they are waiting on you.
    Repeater {
        model: Together.knocks

        TogetherCard {
            required property var modelData
            required property int index

            objectName: "knock-" + modelData.who
            width: panel.width
            floating: panel.floating
            urgent: true
            tone: "accent"
            who: modelData.name
            uuid: modelData.uuid || ""
            title: qsTr("%1 wants to join your world").arg(modelData.name)
            detail: modelData.first ? qsTr("You have not added them on this PC, so Portal asks you once. Let in, they come in without asking from then on.")
                                    : qsTr("They come into the world you are playing now. You can send them away at any time.")
            // Counted to when both PCs end the question, so the bar runs out when the answer stops counting.
            timeLeft: modelData.expires > modelData.at ? (modelData.expires - panel.now) / (modelData.expires - modelData.at)
                                                       : 1 - (panel.now - modelData.at) / panel.knockLife

            Button {
                objectName: "knockLetIn"
                variant: index === 0 ? "primary" : "secondary"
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
        visible: panel.showVisit
        width: panel.width
        floating: panel.floating
        tone: panel.step === "failed" ? "danger" : panel.step === "there" ? "plain" : "accent"
        who: panel.host
        uuid: panel.visit.uuid || ""
        busy: panel.step === "asking" || panel.step === "waiting" || panel.step === "connecting" || panel.step === "matching" || (panel.step === "starting" && !panel.byHand)

        readonly property var instance: (panel.visit.instanceId || "").length > 0 ? Library.byId(panel.visit.instanceId) : null
        readonly property string instanceName: instance ? instance.name : qsTr("Minecraft")

        title: panel.step === "asking" ? qsTr("Asking %1").arg(panel.host)
             : panel.step === "waiting" ? qsTr("Waiting for %1").arg(panel.host)
             : panel.step === "connecting" ? qsTr("Connecting to %1").arg(panel.host)
             : panel.step === "matching" ? qsTr("Matching mods with %1").arg(panel.host)
             : panel.step === "starting" ? (panel.byHand ? qsTr("Ready to join %1").arg(panel.host) : qsTr("Starting %1").arg(way.instanceName))
             : panel.steppedOut ? qsTr("You left %1's world").arg(panel.host)
             : panel.step === "there" ? qsTr("You are in %1's world").arg(panel.host)
             : panel.step === "failed" ? qsTr("Could not join %1").arg(panel.host) : ""
        detail: panel.step === "asking" ? qsTr("Looking for their world.")
              : panel.step === "waiting" ? qsTr("They were asked to let you in. The answer comes from their Portal.")
              : panel.step === "connecting" ? qsTr("Setting up a direct line between your two PCs. On it, each of you can see the other's internet address.")
              : panel.step === "matching" ? qsTr("The world only takes a game with the same mods, so Portal compares them first. The way in stays open for half an hour.")
              : panel.step === "starting" ? (panel.byHand ? qsTr("%1 is already running. In Multiplayer, choose Direct Connection and paste this address.").arg(way.instanceName)
                                                          : qsTr("The game opens and joins by itself. Nothing to type."))
              : panel.steppedOut ? qsTr("Your game is still open, and so is the way back. In Multiplayer, choose Direct Connection and paste this address.")
              : panel.step === "there" ? (panel.byHand ? qsTr("If the game loses the world, the address below still leads there.") : "")
              : panel.step === "failed" ? (panel.visit.problem || qsTr("Something went wrong on the way.")) : ""

        extra: [
        LineQuality {
            objectName: "visitLine"
            visible: known && (panel.step === "there" || panel.step === "matching" || panel.step === "starting")
            width: parent ? parent.width : 0
            line: panel.visit.line || null
            who: panel.host
        },
        Rectangle {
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
                Accessible.name: qsTr("Copy the address")
                onClicked: Together.copyAddress()
            }
        }
        ]

        Button {
            objectName: "visitRetry"
            visible: panel.step === "failed"
            variant: panel.lead === "visit" ? "primary" : "secondary"
            size: "sm"
            iconName: "rotate-cw"
            text: qsTr("Try again")
            onClicked: Together.joinAgain()
        }
        Button {
            objectName: "visitLeave"
            size: "sm"
            text: panel.step === "failed" ? qsTr("Dismiss") : panel.step === "there" ? qsTr("Disconnect") : qsTr("Cancel")
            tip: panel.step === "there" ? qsTr("Closes the line to %1. The game shows that the connection was lost.").arg(panel.host) : ""
            onClicked: Together.leave()
        }
    }

    Repeater {
        model: panel.invites

        TogetherCard {
            id: inviteCard
            required property var modelData
            required property int index

            readonly property bool pack: modelData.kind === "pack"

            objectName: "togetherInvite-" + modelData.id
            width: panel.width
            floating: panel.floating
            urgent: true
            timeLeft: ((modelData.expires || 0) - panel.now) / panel.inviteLife(modelData)
            dismissible: panel.floating
            dismissTip: qsTr("Keep it for later")
            onDismissed: ShareFlow.putAside(modelData.id)

            // Over another page it folds into the bell by itself once it has been seen and left alone.
            Timer {
                interval: 20000
                running: panel.floating && !inviteCard.hovered && !Pad.within(inviteCard)
                onTriggered: ShareFlow.putAside(inviteCard.modelData.id)
            }
            who: modelData.name
            uuid: modelData.uuid || ""
            title: pack ? qsTr("%1 invites you to a pack").arg(modelData.name) : qsTr("%1 invites you to their world").arg(modelData.name)
            // A pack travels through Modrinth. Saying yes here fetches it as a new instance; the Friends page shows it arrive.
            detail: pack ? (Friends.packsSignedIn ? qsTr("%1. It is added to your library as a new instance.").arg(modelData.game && modelData.game.name ? modelData.game.name : qsTr("A pack they share"))
                                                 : qsTr("%1. Shared packs come through Modrinth, so getting it asks you to sign in there.").arg(modelData.game && modelData.game.name ? modelData.game.name : qsTr("A pack they share")))
                         : (panel.gameLine(modelData.game) || qsTr("They are playing now"))

            extra: [
                Label {
                    text: panel.inviteWhen(inviteCard.modelData)
                    role: "small"
                    color: Theme.textDim
                    tabular: true
                }
            ]

            Button {
                objectName: "togetherInviteAccept"
                variant: panel.lead === "invite" && index === 0 ? "primary" : "secondary"
                size: "sm"
                iconName: pack ? "package" : "play"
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
        readonly property int here: Together.guests.filter(g => g.playing).length
        readonly property string place: instance ? qsTr("Your world in %1").arg(instance.name) : qsTr("Your world")

        title: here === 0 ? place : here === 1 ? qsTr("%1, with 1 friend in it").arg(place) : qsTr("%1, with %2 friends in it").arg(place).arg(here)
        detail: Together.audience === "off" ? qsTr("Nobody can join. Friends do not see that it could be joined, and nobody can ask.")
              : Together.audience === "friends" ? qsTr("Friends you added on this PC come in without asking. Anybody else on your list asks once.")
              : qsTr("Friends can ask to come in. A yes counts until you leave this world.")

        extra: [
            Label {
                text: qsTr("Who can join")
                role: "small"
                color: Theme.textMuted
            },
            Segmented {
                objectName: "worldAudience"
                Accessible.name: qsTr("Who can join your world")
                options: [
                    { value: "off", label: qsTr("Nobody") },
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
                visible: Together.guests.length > 0
                width: parent ? parent.width : 0
                spacing: 2

                Repeater {
                    model: Together.guests

                    Item {
                        id: guest
                        required property var modelData
                        // What they are doing on the way: each of these is something their launcher or the line really says.
                        readonly property string doing: !modelData.here ? qsTr("connecting")
                                                      : modelData.playing ? ""
                                                      : modelData.getting >= 0 ? qsTr("getting the mods, %1%").arg(modelData.getting)
                                                      : modelData.looking ? qsTr("looking at the mods")
                                                      : modelData.been ? qsTr("left the world, can come back") : qsTr("starting the game")

                        width: parent.width
                        height: 36

                        FriendAvatar {
                            anchors.verticalCenter: parent.verticalCenter
                            size: 26
                            name: guest.modelData.name
                            minecraftUuid: guest.modelData.uuid || ""
                            bust: (guest.modelData.uuid || "").length > 0
                            presence: guest.modelData.playing ? "playing" : ""
                            ringColor: Theme.surface
                        }
                        Label {
                            x: 36
                            width: parent.width - 36 - away.width - 8 - (line.visible ? line.width + 10 : 0)
                            anchors.verticalCenter: parent.verticalCenter
                            text: guest.doing.length === 0 ? guest.modelData.name : qsTr("%1, %2").arg(guest.modelData.name).arg(guest.doing)
                            role: "body"
                            color: guest.modelData.playing ? Theme.text : Theme.textMuted
                        }
                        LineQuality {
                            id: line
                            objectName: "guestLine-" + guest.modelData.id
                            compact: true
                            visible: known && guest.modelData.here
                            anchors.right: away.left
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            line: guest.modelData.line || null
                            who: guest.modelData.name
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
                            Accessible.name: qsTr("Send %1 away").arg(guest.modelData.name)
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

    // The game had to start without the part that opens a world. Nothing is broken for the person but this.
    TogetherCard {
        id: shut
        objectName: "worldsShutCard"
        visible: panel.showWorld && Together.worldsShut
        width: panel.width
        iconName: "globe"

        readonly property bool playing: PortalUpdate.game !== "none"

        title: qsTr("Friends can't come into your worlds right now")
        detail: qsTr("The file of Portal that opens a world to friends is missing or was changed, so your game starts without it. Your worlds are fine, and you can still join friends.")
                + " " + (!PortalUpdate.installer ? qsTr("Install Portal again to bring it back.")
                         : playing ? qsTr("When you are done playing, close Minecraft and repair Portal to bring it back.")
                         : qsTr("Repairing Portal brings it back. Portal closes while it works."))

        Button {
            objectName: "worldsShutRepair"
            visible: PortalUpdate.installer
            enabled: !shut.playing
            size: "sm"
            text: qsTr("Repair Portal")
            onClicked: PortalUpdate.repair()
        }
    }
}
