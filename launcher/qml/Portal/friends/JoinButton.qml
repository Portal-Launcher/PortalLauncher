import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "Social.js" as Social

// Play together. One click starts the pack a friend is in and connects to
// the same server; when you only have an invite it installs the pack first.
// The button reports the whole way there: installing, starting, playing.
// For a friend in a world of their own (`world`), the click asks to come in,
// and the button follows that instead: asking, waiting, connecting, playing.
T.Button {
    id: button

    property var instance: null         // your copy of the pack, if you have it
    property var invite: null           // or your invite to it
    property string friendName
    property string packName
    property string server              // where they are playing, "" when single player or unknown
    // Only the best Join on a screen is violet; the others use the quiet style.
    property bool primary: true
    // On the card that leads the page.
    property bool large: false
    // "open" or "ask" when the friend is in a world you can come into; then `friendId` says whose.
    property string world: ""
    property string friendId: ""

    readonly property bool toWorld: world.length > 0
    // The way into this friend's world, while there is one.
    readonly property string step: toWorld && Together.visit.host === friendId ? (Together.visit.step || "") : ""
    readonly property bool reaching: step === "asking" || step === "waiting" || step === "connecting" || step === "matching" || step === "starting"

    readonly property color ink: primary ? Theme.portalInk : Theme.text
    // On its way, or there: it has gone in.
    readonly property bool sunk: running || working
    readonly property int thickness: large ? Theme.depthLg : Theme.depthSm
    readonly property bool installing: invite !== null && invite.state === "installing"
    readonly property LaunchState launch: LaunchState {
        instance: button.instance
    }
    readonly property bool launching: launch.starting
    // They went out to the title screen: this gives them the way back in.
    readonly property bool steppedOut: step === "there" && Together.visit.left === true
    readonly property bool running: toWorld ? step === "there" && !steppedOut : launch.running
    readonly property bool failed: toWorld ? step === "failed" : launch.phase === "failed"
    readonly property bool working: toWorld ? reaching : installing || launching
    readonly property real progress: installing ? invite.progress : launching ? launch.progress : 0

    text: toWorld ? (steppedOut ? qsTr("Go back in") : step === "there" ? qsTr("Playing now") : step === "asking" ? qsTr("Asking") : step === "waiting" ? qsTr("Waiting")
                     : step === "connecting" ? qsTr("Connecting") : step === "matching" ? qsTr("Matching mods") : step === "starting" ? qsTr("Starting") : step === "failed" ? qsTr("Didn't join")
                     : world === "open" ? qsTr("Join") : qsTr("Ask to join"))
        : running ? qsTr("Playing now") : launching ? qsTr("Starting") : installing ? qsTr("Installing") : failed ? qsTr("Didn't start") : instance === null ? qsTr("Install and join") : qsTr("Join")
    implicitHeight: large ? 44 : 30
    implicitWidth: Math.max(large ? 128 : 64, row.implicitWidth + (large ? 40 : 24))
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    topPadding: sunk ? 2 : body.travel
    bottomPadding: sunk ? 1 : thickness - topPadding

    Accessible.role: Accessible.Button
    Accessible.name: toWorld ? qsTr("%1, %2").arg(text).arg(friendName)
                   : working ? qsTr("%1, %2 percent").arg(text).arg(Math.round(progress * 100)) : qsTr("%1 %2").arg(text).arg(friendName)

    // Enter presses it as Space does, and stays here: a row it sits in has its own use for Enter.
    Keys.onReturnPressed: event => {
        if (enabled && !event.isAutoRepeat)
            click()
        event.accepted = true
    }
    Keys.onEnterPressed: event => {
        if (enabled && !event.isAutoRepeat)
            click()
        event.accepted = true
    }

    Behavior on implicitWidth {
        NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }

    contentItem: Item {
        Row {
            id: row
            anchors.centerIn: parent
            spacing: button.large ? 10 : 6

            // Only the large one, that leads the page, has a mark beside its word.
            PlayMark {
                visible: (button.large || button.failed) && !button.working && !button.running
                kind: button.failed ? "circle-alert" : button.toWorld ? (button.world === "open" ? "play" : "door-open") : button.instance === null ? "download" : "play"
                size: button.large ? 16 : 14
                color: button.failed ? Theme.danger : button.ink
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: button.text
                role: "strong"
                font.pixelSize: button.large ? 15 : 13
                font.weight: Font.DemiBold
                color: button.running || button.working || button.failed ? Theme.text : button.ink
                anchors.verticalCenter: parent.verticalCenter
            }
            Spinner {
                visible: button.toWorld && button.working
                running: visible
                calm: true
                size: 13
                color: Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                visible: button.working && !button.toWorld
                text: Math.round(button.progress * 100) + "%"
                role: "small"
                tabular: true
                color: Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }

    background: Item {
        Groove {
            anchors.fill: parent
            visible: button.sunk
            floor: button.hovered ? Theme.raised : Theme.groove
            fill: button.working && !button.toWorld ? button.progress : 0
            fillColor: Theme.mix(Theme.groove, Theme.portal, 0.62)
        }
        Block {
            id: body
            anchors.fill: parent
            visible: !button.sunk
            depth: button.thickness
            down: button.down
            readonly property bool violet: button.primary && !button.failed
            face: violet ? (down ? Theme.portalDown : button.hovered ? Theme.portalHover : Theme.portal)
                         : (down ? Theme.pieceDown : button.hovered ? Theme.pieceHover : Theme.piece)
            lit: violet ? Theme.portalLit : Theme.pieceLit
            side: violet ? Theme.portalSide : Theme.pieceSide
        }
        FocusRing {
            visible: button.visualFocus
            ringRadius: Theme.radiusPiece
        }
    }

    Tip {
        text: button.toWorld ? (button.steppedOut ? qsTr("Copies the address of %1's world for Direct Connection in Multiplayer").arg(button.friendName)
                : button.step === "there" ? qsTr("You are in %1's world").arg(button.friendName)
                : button.step === "waiting" ? qsTr("%1 has been asked. They answer in their Portal.").arg(button.friendName)
                : button.step === "failed" ? (Together.visit.problem || qsTr("Try again"))
                : button.working ? qsTr("On the way into %1's world").arg(button.friendName)
                : button.world === "open" ? qsTr("%1's world is open to friends. Portal starts the game and brings you in. Your two PCs connect directly, so each can see the other's internet address.").arg(button.friendName)
                : qsTr("Asks %1 to let you into their world. Once in, your two PCs connect directly, so each can see the other's internet address.").arg(button.friendName))
            : button.running ? qsTr("You are in %1").arg(button.packName)
            : button.working ? (button.installing && button.invite ? button.invite.stage : button.launch.stage)
            : button.failed ? button.launch.sentence
            : button.instance === null && button.invite ? (button.server.length > 0
                ? qsTr("Installs %1, starts it and connects to %2").arg(button.packName).arg(button.server)
                : qsTr("Installs %1, then starts it").arg(button.packName))
            : button.server.length > 0 ? qsTr("Starts %1 and connects to %2").arg(button.packName).arg(button.server)
            : qsTr("Starts %1").arg(button.packName)
        // What it does and what it shares (a direct line shows each PC the other's address) is said nowhere else.
        shown: (button.hovered || button.visualFocus) && !button.down
    }
}
