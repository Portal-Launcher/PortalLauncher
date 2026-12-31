import QtQuick
import Portal
import Portal.Backend

// What the window with the messages holds: everybody the player writes with, and beside it the conversation that is
// open. A narrow window shows one of the two, and Escape goes from the conversation back to the list.
FocusScope {
    id: panel

    readonly property bool talking: Chat.peer.length > 0
    readonly property bool wide: width >= 640
    // The friend as the list has them now; null for somebody who is not on it.
    readonly property var friend: {
        const all = Friends.all
        return talking && all.length >= 0 ? Friends.byId(Chat.peer) : null
    }

    signal navigate(string page, var args)

    objectName: "chatPanel"
    Accessible.role: Accessible.Pane
    Accessible.name: talking ? qsTr("Messages with %1").arg(Chat.peerName) : qsTr("Messages")

    function arrive() {
        if (talking)
            talk.focusField()
        else
            list.focusList()
    }
    function back() {
        if (talking && !wide)
            Chat.show("")
        else
            Chat.close()
    }
    function search() {
        if (talking && !wide)
            Chat.show("")
        list.focusSearch()
    }
    function step(by) {
        const next = list.beside(Chat.peer, by)
        if (next.length > 0)
            Chat.show(next)
    }

    Component.onCompleted: Qt.callLater(arrive)
    Connections {
        target: Chat
        function onShownChanged() {
            if (Chat.shown)
                Qt.callLater(panel.arrive)
        }
        function onPeerChanged() {
            if (Chat.shown)
                Qt.callLater(panel.arrive)
        }
        // For whoever has the words read to them; everybody else sees them come in.
        function onSpoken(name, words) {
            panel.Accessible.announce(qsTr("%1: %2").arg(name).arg(words))
        }
        function onSaid(kind, title, detail) {
            said.show(kind, title, detail)
        }
    }

    Keys.onEscapePressed: panel.back()

    ChatList {
        id: list
        width: panel.wide ? Math.min(300, Math.round(panel.width * 0.34)) : panel.width
        height: parent.height
        wide: panel.wide
        visible: panel.wide || !panel.talking
        enabled: visible
    }

    // The conversation stands on a step lighter ground, with its corner toward the list.
    Rectangle {
        id: ground
        x: panel.wide ? list.width : 0
        width: parent.width - x
        height: parent.height
        visible: panel.wide || panel.talking
        topLeftRadius: panel.wide ? Theme.radiusLg : 0
        color: Theme.surface
        clip: true

        ChatTalk {
            id: talk
            anchors.fill: parent
            visible: panel.talking
            enabled: visible
            alone: !panel.wide
            friend: panel.friend
            onNavigate: (page, args) => panel.navigate(page, args)
        }
        EmptyState {
            anchors.fill: parent
            visible: !panel.talking
            iconName: "message-circle"
            title: list.rows > 0 ? qsTr("Pick a conversation") : qsTr("No messages yet")
            detail: list.rows > 0 ? qsTr("Or a friend from the list, to write to them for the first time.")
                  : Friends.count === 0 ? qsTr("Add a friend, and you can write to each other here.") : qsTr("None of your friends can get messages yet. They need a newer Portal.")
        }
    }

    // What the launcher would say in its top bar, said here where it was asked for.
    Rectangle {
        id: said
        property string kind: "info"
        property string title
        property string detail

        function show(kind, title, detail) {
            said.kind = kind
            said.title = title
            said.detail = detail
            up = true
            life.restart()
        }
        property bool up: false
        readonly property color tone: kind === "error" ? Theme.danger : kind === "success" ? Theme.positive : kind === "warning" ? Theme.warning : Theme.info

        objectName: "chatSaid"
        z: 5
        width: Math.min(ground.width - 32, 420)
        height: saidWords.height + 20
        x: ground.x + Math.round((ground.width - width) / 2)
        y: 66 - (up ? 0 : Theme.rise)
        radius: Theme.radiusLg
        color: Theme.raised
        border.width: 1
        border.color: Theme.lineStrong
        opacity: up ? 1 : 0
        visible: opacity > 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.fast }
        }
        Behavior on y {
            NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
        Timer {
            id: life
            interval: said.kind === "error" ? 8000 : 4200
            running: said.up && !saidHover.hovered
            onTriggered: said.up = false
        }
        HoverHandler { id: saidHover }
        Accessible.role: Accessible.AlertMessage
        Accessible.name: said.title + (said.detail.length > 0 ? ". " + said.detail : "")

        Icon {
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            name: said.kind === "error" ? "circle-alert" : said.kind === "success" ? "check" : said.kind === "warning" ? "triangle-alert" : "info"
            size: 17
            color: said.tone
        }
        Column {
            id: saidWords
            x: 42
            y: 10
            width: parent.width - x - 40
            spacing: 1
            Label {
                width: parent.width
                text: said.title
                role: "strong"
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Label {
                visible: text.length > 0
                width: parent.width
                text: said.detail
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
        }
        IconButton {
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            extent: 28
            iconName: "x"
            iconSize: 14
            tip: qsTr("Dismiss")
            onClicked: said.up = false
        }
    }

    // For scripted runs.
    function probe() {
        return { shown: Chat.shown, peer: Chat.peer, rows: list.rows, lines: talk.lines, note: talk.noteWords, atEnd: talk.atEnd, wide: wide, focus: String(panel.Window.activeFocusItem) }
    }
}
