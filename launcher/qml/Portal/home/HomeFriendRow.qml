import QtQuick
import Portal
import Portal.Backend
import "../friends"

// A friend who is online: who, what they are in, and Join when it is a pack
// you have too.
HomeRow {
    id: row

    property var friend: null

    // Your own copy of the pack they are playing, when you have it.
    readonly property var instance: friend && friend.presence === "playing" && friend.instanceId ? Library.byId(friend.instanceId) : null
    readonly property bool playing: friend !== null && friend.presence === "playing"
    readonly property bool together: instance !== null && instance.running
    // "open" or "ask": they are in a world of their own that you can come into.
    readonly property string world: friend ? (friend.world || "") : ""
    readonly property string step: world.length > 0 && Together.visit.host === friend.userId ? (Together.visit.step || "") : ""
    // They are out at the title screen, with the line to the world still open.
    readonly property bool steppedOut: step === "there" && Together.visit.left === true

    // Join is up on the row, so Return joins rather than opening the friend.
    readonly property bool canJoin: join.visible && join.enabled

    signal joinRequested()

    function span(minutes) {
        if (minutes < 1)
            return qsTr("just started")
        if (minutes < 60)
            return qsTr("%1 min").arg(minutes)
        const h = Math.floor(minutes / 60)
        const m = minutes % 60
        return m === 0 ? qsTr("%1 h").arg(h) : qsTr("%1 h %2 min").arg(h).arg(m)
    }

    implicitHeight: 46
    inner: join

    Accessible.role: Accessible.ListItem
    Accessible.name: !friend ? "" : playing ? (world === "open" ? qsTr("%1, playing %2, world open to friends").arg(friend.name).arg(friend.playing)
                                              : world === "ask" ? qsTr("%1, playing %2, you can ask to join").arg(friend.name).arg(friend.playing)
                                              : qsTr("%1, playing %2").arg(friend.name).arg(friend.playing))
                   : friend.idle === true ? qsTr("%1, away").arg(friend.name) : qsTr("%1, online").arg(friend.name)

    // Head and shoulders from their skin, as on the Friends page.
    FriendAvatar {
        x: 9
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 6
        size: 36
        name: row.friend ? row.friend.name : ""
        image: row.friend && row.friend.avatar ? row.friend.avatar : ""
        minecraftUuid: row.friend && Friends.source === "portal" ? row.friend.userId : ""
        bust: minecraftUuid.length > 0
        presence: row.playing ? "playing" : "online"
        away: row.friend !== null && row.friend.idle === true && !row.playing
    }

    Label {
        x: 52
        y: 5
        width: Math.max(40, (join.visible ? join.x - 12 : parent.width - 12) - x)
        text: row.friend ? row.friend.name : ""
        role: "strong"
    }

    Row {
        x: 52
        y: 25
        spacing: 6

        Icon {
            visible: row.playing
            name: "gamepad-2"
            size: 13
            color: Theme.textMuted
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            width: Math.min(implicitWidth, Math.max(40, (join.visible ? join.x - 12 : row.width - 12) - 52 - (row.playing ? 19 : 0) - (since.visible ? since.width + 6 : 0)))
            text: !row.friend ? "" : row.together ? qsTr("With you in %1").arg(row.friend.playing) : row.playing ? row.friend.playing : row.friend.idle === true ? qsTr("Away") : qsTr("Online")
            role: "small"
            color: row.playing ? Theme.textMuted : Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            id: since
            visible: row.playing && !row.together
            text: row.friend ? row.span(row.friend.since) : ""
            role: "small"
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    Button {
        id: join
        visible: row.world.length > 0 ? row.step !== "there" || row.steppedOut : row.instance !== null && !row.together
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        size: "sm"
        // The words stay readable on the way in; only starting the game itself shows the spinner alone.
        text: row.steppedOut ? qsTr("Rejoin") : row.step === "asking" ? qsTr("Asking") : row.step === "waiting" ? qsTr("Waiting") : row.step === "connecting" ? qsTr("Connecting") : row.step === "matching" ? qsTr("Matching mods")
            : row.step === "starting" ? qsTr("Starting") : row.step === "failed" ? qsTr("Try again") : row.world === "ask" ? qsTr("Ask to join") : qsTr("Join")
        iconName: row.step === "failed" ? "rotate-cw" : ""
        busy: row.world.length === 0 && row.instance !== null && row.instance.launching
        // As wide as its longest word here, so the row does not shift while the words change.
        width: Math.max(implicitWidth, row.world === "ask" ? 96 : 84)
        focusPolicy: Qt.NoFocus
        tip: !row.friend ? "" : row.steppedOut ? (Together.visit.listed === true ? qsTr("In Minecraft, open Multiplayer and choose %1's world").arg(row.friend.name) : qsTr("Copies the address of %1's world for Direct Connection in Multiplayer").arg(row.friend.name)) : row.step === "failed" ? (Together.visit.problem || qsTr("That did not work. Try again."))
           : row.step === "waiting" ? qsTr("%1 has been asked. They answer in their Portal.").arg(row.friend.name)
           : row.world === "open" ? qsTr("%1's world is open to friends").arg(row.friend.name)
           : row.world === "ask" ? qsTr("Asks %1 to let you into their world").arg(row.friend.name)
           : row.instance ? qsTr("Starts %1 and joins the server %2 is on").arg(row.instance.name).arg(row.friend.name) : ""
        onClicked: row.joinRequested()
        Accessible.onPressAction: clicked()
    }
}
