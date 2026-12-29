import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../friends"
import "../people"

// Messages with friends: the list of conversations, and the one that is open. It comes in at the right side over whatever
// page is there and leaves the page in use, so a friend can be answered from anywhere. Escape goes one step back.
FocusScope {
    id: panel

    // How much of the window it takes up now, for what else sits at that side.
    readonly property real taken: Chat.shown ? width : 0
    readonly property bool talking: Chat.peer.length > 0
    // The friend as the list has them now; null for somebody who is not on it.
    readonly property var friend: {
        const all = Friends.all
        return talking && all.length >= 0 ? Friends.byId(Chat.peer) : null
    }
    // The page behind had the keyboard, and gets it back.
    property Item before: null

    signal navigate(string page, var args)

    objectName: "chatPanel"
    width: Math.min(396, parent ? parent.width - 40 : 396)
    x: (parent ? parent.width : 0) - width * reveal
    visible: reveal > 0
    property real reveal: Chat.shown ? 1 : 0

    Behavior on reveal {
        NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }

    Accessible.role: Accessible.Pane
    Accessible.name: talking ? qsTr("Messages with %1").arg(Chat.peerName) : qsTr("Messages")

    function arrive() {
        if (talking)
            talk.focusField()
        else
            list.focusList()
    }
    function back() {
        if (talking)
            Chat.open("")
        else
            Chat.close()
    }

    Connections {
        target: Chat
        function onShownChanged() {
            if (Chat.shown) {
                panel.before = panel.Window.activeFocusItem
                Qt.callLater(panel.arrive)
            } else if (panel.activeFocus) {
                const item = panel.before
                panel.before = null
                if (item && item.visible)
                    item.forceActiveFocus(Qt.OtherFocusReason)
                else
                    panel.focus = false
            }
        }
        function onPeerChanged() {
            if (Chat.shown)
                Qt.callLater(panel.arrive)
        }
        // For whoever has the words read to them; everybody else sees them come in.
        function onSpoken(name, words) {
            panel.Accessible.announce(qsTr("%1: %2").arg(name).arg(words))
        }
    }

    Keys.onEscapePressed: panel.back()
    // Clicks and the wheel stay here instead of reaching the page under it.
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
        onWheel: wheel => wheel.accepted = true
    }

    SoftShadow {
        anchors.fill: ground
        radius: ground.topLeftRadius
        blur: 40
        color: Theme.shadow
    }
    Rectangle {
        id: ground
        width: parent.width + 24
        height: parent.height + 24
        topLeftRadius: 14
        color: Theme.surface
        border.width: 1
        border.color: Theme.lineStrong
    }

    ChatList {
        id: list
        anchors.fill: parent
        visible: !panel.talking
        enabled: visible
    }
    ChatTalk {
        id: talk
        anchors.fill: parent
        visible: panel.talking
        enabled: visible
        friend: panel.friend
        onNavigate: (page, args) => panel.navigate(page, args)
    }

    // For scripted runs.
    function probe() {
        return { shown: Chat.shown, peer: Chat.peer, rows: list.rows, lines: talk.lines, note: talk.noteWords, atEnd: talk.atEnd, focus: String(panel.Window.activeFocusItem) }
    }
}
