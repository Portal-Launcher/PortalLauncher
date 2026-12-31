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
    // Whoever's Join stands large beside it already: their invite is quiet then.
    property string shownId: ""

    readonly property var visit: Together.visit
    readonly property string step: visit.step || ""
    readonly property string host: visit.name || ""
    readonly property bool byHand: visit.byHand === true || steppedOut
    // Out to the title screen, with the way back still open.
    readonly property bool steppedOut: step === "there" && visit.left === true
    readonly property bool showVisit: step.length > 0 && !(floating && step === "there")
    // Over another page an invite that was put aside waits under the bell; on the Friends page every one shows.
    readonly property var invites: floating ? Together.invites.filter(v => ShareFlow.setAside.indexOf(v.id) < 0) : Together.invites
    // The world being played, and who may come into it. One that was closed to everybody keeps its card, to open it again.
    readonly property var world: showWorld ? Together.world : ({})
    readonly property bool worldShown: showWorld && (Together.hosting || (world.here === true && (world.own === true || (world.cannot || "").length > 0)))
    // After a second evening in one of your worlds: once for a world, and only with no game open.
    readonly property var keep: showWorld && SharedWorlds.available && Library.running.length === 0 ? Together.keepGoing : ({})
    readonly property bool asksToKeep: (keep.people || []).length > 0
    readonly property bool any: showVisit || Together.knocks.length > 0 || invites.length > 0 || asksToKeep || worldShown || (showWorld && Together.worldsShut)
    // One violet button at a time: whoever is waiting on you first, then a way in that failed, then the newest invite.
    readonly property string lead: Together.knocks.length > 0 ? "knock" : step === "failed" || (step === "over" && visit.open === true) ? "visit" : invites.length > 0 ? "invite" : ""

    // The world is in Minecraft's own server list, so there is nothing to copy.
    readonly property bool listed: visit.listed === true

    // How long the visit was, and what ended it. That the world was closed and that somebody was sent away reads the same.
    function overLine() {
        const minutes = Math.floor((visit.spent || 0) / 60000)
        const h = Math.floor(minutes / 60)
        const spent = minutes < 1 ? qsTr("less than a minute") : h < 1 ? qsTr("%n minute(s)", "", minutes)
                   : minutes % 60 === 0 ? qsTr("%n hour(s)", "", h) : qsTr("%1 h %2 min").arg(h).arg(minutes % 60)
        const were = qsTr("You were in for %1.").arg(spent)
        if (visit.goesBack === true)
            return visit.why === "crashed" ? qsTr("%1's game stopped. %2 Portal brings you back in once the world is open again. Keep your game running.").arg(host).arg(were)
                                           : qsTr("The connection to %1 was lost. %2 Portal brings you back in once their world can be reached. Keep your game running.").arg(host).arg(were)
        return visit.why === "crashed" ? qsTr("%1's game stopped. %2").arg(host).arg(were)
             : visit.why === "lost" ? qsTr("The connection to %1 was lost. %2").arg(host).arg(were)
             : qsTr("The way into %1's world is closed now. %2").arg(host).arg(were)
    }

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
        return qsTr("Invited %1, %2").arg(Format.agoInside(sent)).arg(ends)
    }

    // How long somebody stays at the door, as the service keeps it.
    readonly property int knockLife: 60000
    property real now: Date.now()

    function names(people) {
        const all = people.map(p => p.name)
        return all.length < 2 ? all.join("") : qsTr("%1 and %2").arg(all.slice(0, -1).join(", ")).arg(all[all.length - 1])
    }

    function gameLine(game) {
        if (!game)
            return ""
        const parts = []
        if (game.name)
            parts.push(game.name)
        if (game.minecraft)
            parts.push(qsTr("Minecraft %1").arg(game.minecraft))
        if (game.loaderName)
            parts.push(game.loaderName)
        return parts.join(", ")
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
            detail: modelData.first ? qsTr("You haven't added them on this PC, so Portal asks you once. If you let them in, they can join without asking from then on.")
                                    : qsTr("They'll join the world you're playing now, and the game no longer pauses when you open the menu. You can remove them at any time.")
            // Counted to when both PCs end the question, so the bar runs out when the answer stops counting.
            timeLeft: modelData.expires > modelData.at ? (modelData.expires - panel.now) / (modelData.expires - modelData.at)
                                                       : 1 - (panel.now - modelData.at) / panel.knockLife

            Button {
                objectName: "knockLetIn"
                variant: index === 0 ? "primary" : "secondary"
                size: "sm"
                iconName: "door-open"
                text: qsTr("Accept")
                onClicked: Together.letIn(modelData.id)
            }
            Button {
                objectName: "knockNotNow"
                size: "sm"
                text: qsTr("Not now")
                tip: qsTr("Tells %1 that now isn't a good time").arg(modelData.name)
                onClicked: Together.turnAway(modelData.id)
            }
        }
    }

    TogetherCard {
        objectName: "keepGoingCard"
        visible: panel.asksToKeep
        width: panel.width
        iconName: "globe"
        title: !panel.asksToKeep ? ""
             : panel.keep.people.length === 1 ? qsTr("%1 was in %2 with you").arg(panel.keep.people[0].name).arg(panel.keep.name)
             : qsTr("%1 were in %2 with you").arg(panel.names(panel.keep.people)).arg(panel.keep.name)
        detail: qsTr("Keep it going together? Then friends you choose can open the world when you are not there, and everybody gets what was built.")

        Button {
            objectName: "keepGoingYes"
            size: "sm"
            iconName: "users"
            text: qsTr("Choose who")
            Accessible.name: panel.asksToKeep ? qsTr("Choose who keeps %1 going with you").arg(panel.keep.name) : text
            onClicked: {
                const world = { folder: panel.keep.folder, name: panel.keep.name, size: 0, people: panel.keep.people.map(p => p.id) }
                const instance = panel.keep.instance
                Together.keepGoingDone()
                ShareFlow.keepGoing(instance, world)
            }
        }
        Button {
            objectName: "keepGoingNo"
            size: "sm"
            text: qsTr("No thanks")
            tip: qsTr("Portal doesn't ask about this world again. You can still do it from the instance's Worlds tab.")
            onClicked: Together.keepGoingDone()
        }
    }

    // The way into a friend's world.
    TogetherCard {
        id: way
        objectName: "visitCard"
        visible: panel.showVisit
        width: panel.width
        floating: panel.floating
        tone: panel.step === "failed" ? "danger" : panel.step === "there" || panel.step === "over" ? "plain" : "accent"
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
             : panel.step === "over" ? qsTr("You are out of %1's world").arg(panel.host)
             : panel.step === "failed" ? qsTr("Could not join %1").arg(panel.host) : ""
        detail: panel.step === "asking" ? qsTr("Looking for their world.")
              : panel.step === "waiting" ? (panel.visit.waitsUntil > 0 ? qsTr("%1 is playing and will see your question. It stays until %2.").arg(panel.host).arg(Qt.formatTime(new Date(panel.visit.waitsUntil), Qt.locale().timeFormat(Locale.ShortFormat)))
                                                                       : qsTr("They need to accept your request."))
              : panel.step === "connecting" ? qsTr("Connecting your two PCs directly. Each of you can see the other's internet address.")
              : panel.step === "matching" ? qsTr("You need the same mods to join, so Portal checks them first. You have half an hour to join.")
              : panel.step === "starting" ? (panel.byHand && panel.listed ? qsTr("%1 is already running. In Multiplayer, choose %2's world at the top of the list. If it is not there, open Multiplayer again.").arg(way.instanceName).arg(panel.host)
                                             : panel.byHand ? qsTr("%1 is already running. In Multiplayer, choose Direct Connection and paste this address.").arg(way.instanceName)
                                                          : qsTr("The game opens and joins by itself. Nothing to type."))
              : panel.steppedOut && panel.listed ? qsTr("Your game is still open. To go back, choose %1's world in Multiplayer.").arg(panel.host)
              : panel.steppedOut ? qsTr("Your game is still open. To go back, choose Direct Connection in Multiplayer and paste this address.")
              : panel.step === "over" ? panel.overLine()
              : panel.step === "there" ? (panel.listed ? qsTr("If the game loses the world, choose %1's world in Multiplayer.").arg(panel.host)
                                          : panel.byHand ? qsTr("If you lose the connection, use this address to join again.") : "")
              : panel.step === "failed" ? (panel.visit.problem || qsTr("Something went wrong.")) : ""

        extra: [
        LineQuality {
            objectName: "visitLine"
            visible: known && (panel.step === "there" || panel.step === "matching" || panel.step === "starting")
            width: parent ? parent.width : 0
            line: panel.visit.line || null
            who: panel.host
        },
        Rectangle {
            visible: panel.byHand && !panel.listed && (panel.visit.address || "").length > 0 && panel.step !== "failed"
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
            objectName: "visitJoinAgain"
            visible: panel.step === "over" && panel.visit.open === true && panel.visit.goesBack !== true
            variant: panel.lead === "visit" ? "primary" : "secondary"
            size: "sm"
            iconName: "rotate-cw"
            text: qsTr("Join again")
            onClicked: Together.joinAgain()
        }
        Button {
            objectName: "visitTellMe"
            visible: panel.step === "over" && panel.visit.open !== true && panel.visit.goesBack !== true
            size: "sm"
            iconName: "bell"
            text: qsTr("Tell me when it opens")
            tip: qsTr("Portal tells you once, the next time %1's world can be joined").arg(panel.host)
            onClicked: Together.tellWhenOpen()
        }
        Button {
            objectName: "visitLeave"
            size: "sm"
            text: panel.step === "over" ? qsTr("Done") : panel.step === "failed" ? qsTr("Dismiss") : panel.step === "there" ? qsTr("Disconnect") : qsTr("Cancel")
            tip: panel.step === "there" ? qsTr("Disconnects you from %1's world.").arg(panel.host) : ""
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
            dismissTip: qsTr("Save for later")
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
                                                 : qsTr("%1. Shared packs use Modrinth, so you need to sign in there to get it.").arg(modelData.game && modelData.game.name ? modelData.game.name : qsTr("A pack they share")))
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
                variant: panel.lead === "invite" && index === 0 && modelData.from !== panel.shownId ? "primary" : "secondary"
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
        visible: panel.worldShown
        width: panel.width
        iconName: "globe"

        readonly property string who: panel.world.who || "off"
        readonly property bool together: panel.world.shared === true
        // What can be chosen, widest last. A world friends keep going together has its own people already.
        readonly property var ways: together ? [
            { value: "off", label: qsTr("Nobody") },
            { value: "ask", label: qsTr("Ask me") },
            { value: "friends", label: qsTr("Everyone who is in it") }
        ] : [
            { value: "off", label: qsTr("Nobody") },
            { value: "ask", label: qsTr("Ask me") },
            { value: "list", label: qsTr("These friends") },
            { value: "friends", label: qsTr("All friends") }
        ]
        readonly property var instance: (panel.world.instance || "").length > 0 ? Library.byId(panel.world.instance) : null
        readonly property int here: Together.guests.filter(g => g.playing).length
        // Nobody could get in, whatever is chosen: said before a friend tries.
        readonly property string cannot: who === "off" ? "" : panel.world.cannot || ""
        readonly property string place: instance ? qsTr("Your world in %1").arg(instance.name) : qsTr("Your world")

        title: here === 0 ? place : qsTr("%1, with %Ln friends in it", "", here).arg(place)
        detail: who === "off" ? qsTr("Friends can't join or ask to join.")
              : cannot === "lan-open" ? qsTr("Friends can't join through Portal, because you opened this world with Open to LAN. Leave it and enter it again to change that.")
              : cannot === "no-way" ? qsTr("Friends can't join this world. Portal can't open worlds in this version of Minecraft.")
              : cannot.length > 0 ? qsTr("Friends can't join this world right now. Leave it and enter it again to try once more.")
              : who === "list" ? qsTr("The friends you pick can join without asking, also the next time you play this world. Nobody else sees that it can be joined.")
              : who === "friends" ? (together ? qsTr("Everyone who is in this world can join without asking.")
                                              : qsTr("Friends you added on this PC can join without asking, also the next time you play this world. Other friends have to ask once."))
              : panel.world.known !== true ? qsTr("Friends can ask to join. Portal is still finding out which of your worlds this is.")
              : qsTr("Friends can ask to join. If you accept, they can rejoin until you leave this world.")

        extra: [
            Label {
                visible: mine.cannot.length === 0
                text: qsTr("Who can join")
                role: "small"
                color: Theme.textMuted
            },
            Select {
                id: whoCanJoin
                objectName: "worldAudience"
                visible: mine.cannot.length === 0
                width: parent ? Math.min(260, parent.width) : 260
                model: mine.ways.map(w => w.label)
                currentIndex: Math.max(0, mine.ways.findIndex(w => w.value === mine.who))
                Accessible.name: qsTr("Who can join your world")
                onActivated: index => {
                    const wanted = mine.ways[index].value
                    // It shows what is in force, and that comes back from Portal.
                    currentIndex = Qt.binding(() => Math.max(0, mine.ways.findIndex(w => w.value === mine.who)))
                    Together.chooseWorld(wanted)
                }
            },
            WorldGuestList {
                visible: mine.who === "list" && mine.cannot.length === 0
                people: visible ? panel.world.people || [] : []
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
                                                      : modelData.getting >= 0 ? qsTr("downloading mods, %1%").arg(modelData.getting)
                                                      : modelData.looking ? qsTr("checking mods")
                                                      : modelData.been ? qsTr("left the world, can rejoin") : qsTr("starting the game")

                        width: parent.width
                        height: 36

                        FriendAvatar {
                            anchors.verticalCenter: parent.verticalCenter
                            size: 26
                            name: guest.modelData.name
                            minecraftUuid: guest.modelData.uuid || ""
                            bust: (guest.modelData.uuid || "").length > 0
                            presence: guest.modelData.playing ? "playing" : ""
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
                            text: qsTr("Remove")
                            tip: mine.who === "list" ? qsTr("Disconnects %1. They can come back when you invite them, or the next time you play this world.").arg(guest.modelData.name)
                                                     : qsTr("Disconnects %1. They can ask to join again.").arg(guest.modelData.name)
                            Accessible.name: qsTr("Remove %1 from your world").arg(guest.modelData.name)
                            onClicked: Together.sendAway(guest.modelData.id)
                        }
                    }
                }
            },
            // The game went down with friends in this world. They are only asked back in with a press.
            Column {
                visible: Together.again.length > 0
                width: parent ? parent.width : 0
                spacing: 8

                Label {
                    width: parent.width
                    wrapMode: Text.WordWrap
                    text: Together.again.length === 0 ? "" : qsTr("Open again for %1?").arg(panel.names(Together.again))
                    role: "body"
                }
                Row {
                    spacing: 8

                    Button {
                        objectName: "openAgain"
                        size: "sm"
                        iconName: "door-open"
                        text: qsTr("Open again")
                        Accessible.name: Together.again.length === 0 ? text : qsTr("Open again for %1").arg(panel.names(Together.again))
                        onClicked: Together.openAgain()
                    }
                    Button {
                        objectName: "notAgain"
                        size: "sm"
                        text: qsTr("Not now")
                        onClicked: Together.notAgain()
                    }
                }
            },
            // Asked in and not here yet: paler, so nobody counts them among the ones who are.
            Column {
                visible: Together.invited.length > 0
                width: parent ? parent.width : 0
                spacing: 2

                Repeater {
                    model: Together.invited

                    Item {
                        id: asked
                        required property var modelData
                        readonly property string now: modelData.is === "coming" ? qsTr("coming")
                                                    : modelData.is === "busy" ? qsTr("in a game, sees it afterwards")
                                                    : modelData.is === "no" ? qsTr("not now")
                                                    : modelData.is === "silent" ? qsTr("no answer") : qsTr("invited")
                        readonly property bool open: modelData.is === "sent" || modelData.is === "busy"

                        objectName: "invited-" + modelData.id
                        width: parent.width
                        height: 36
                        Accessible.role: Accessible.StaticText
                        Accessible.name: askedName.text

                        FriendAvatar {
                            anchors.verticalCenter: parent.verticalCenter
                            size: 26
                            opacity: 0.55
                            name: asked.modelData.name
                            minecraftUuid: asked.modelData.uuid || ""
                            bust: (asked.modelData.uuid || "").length > 0
                        }
                        Label {
                            id: askedName
                            x: 36
                            width: parent.width - 36 - (askedAct.visible ? askedAct.width + 8 : 0)
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("%1, %2").arg(asked.modelData.name).arg(asked.now)
                            role: "body"
                            color: Theme.textDim
                        }
                        Button {
                            id: askedAct
                            objectName: "invitedAct-" + asked.modelData.id
                            visible: asked.modelData.is !== "coming"
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            size: "sm"
                            variant: "ghost"
                            text: asked.open ? qsTr("Take back") : qsTr("Remove")
                            tip: asked.open ? qsTr("Takes the invite to %1 back").arg(asked.modelData.name) : ""
                            Accessible.name: asked.open ? qsTr("Take the invite to %1 back").arg(asked.modelData.name) : qsTr("Remove %1 from this list").arg(asked.modelData.name)
                            onClicked: Together.takeInviteBack(asked.modelData.id)
                        }
                    }
                }
            },
            Label {
                visible: mine.who !== "off"
                width: parent ? parent.width : 0
                text: (mine.here > 0 ? qsTr("Your PC stays awake while a friend is in your world.") + " " : "")
                      + qsTr("Friends who join connect directly to this PC, so you can see each other's internet address.")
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

        title: qsTr("Friends can't join your worlds right now")
        detail: qsTr("The Portal file that lets friends join is missing or was changed, so your game starts without it. You can still join friends.")
                + " " + (!PortalUpdate.installer ? qsTr("Reinstall Portal to fix it.")
                         : playing ? qsTr("When you're done playing, close Minecraft and repair Portal to fix it.")
                         : qsTr("Repair Portal to fix it. Portal closes while it's being repaired."))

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
