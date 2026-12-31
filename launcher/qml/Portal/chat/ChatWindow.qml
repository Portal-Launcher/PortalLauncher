import QtQuick
import QtQuick.Window
import Portal
import Portal.Backend

// Messages with friends, in a window beside the launcher: it can stand next to a game or on another screen, and the
// page the launcher is on stays as it was. Chat places it, shows it and hides it (ChatBackend::adopt).
Window {
    id: window

    signal navigate(string page, var args)

    objectName: "chatWindow"
    width: 860
    height: 620
    minimumWidth: 340
    minimumHeight: 420
    visible: false
    transientParent: null
    color: Theme.sunken
    // On the taskbar: whose conversation it is, and how many are waiting.
    title: {
        const name = Chat.peer.length > 0 ? qsTr("Messages with %1").arg(Chat.peerName) : qsTr("Messages")
        return Chat.unread > 0 ? qsTr("(%1) %2").arg(Chat.unread).arg(name) : name
    }

    onClosing: close => {
        close.accepted = false
        Chat.close()
    }

    function probe() { return panel.probe() }

    Shortcut { sequence: "Ctrl+M"; onActivated: Chat.close() }
    Shortcut { sequences: [StandardKey.Close]; onActivated: Chat.close() }
    Shortcut { sequences: [StandardKey.Find]; onActivated: panel.search() }
    Shortcut { sequence: "Ctrl+Tab"; onActivated: panel.step(1) }
    Shortcut { sequence: "Ctrl+Shift+Tab"; onActivated: panel.step(-1) }

    // The title bar, where the launcher draws its own.
    Item {
        id: bar
        width: parent.width
        height: App.customChrome ? 40 : 0
        visible: height > 0

        DragHandler {
            target: null
            onActiveChanged: if (active) window.startSystemMove()
        }
        TapHandler {
            onDoubleTapped: window.visibility === Window.Maximized ? window.showNormal() : window.showMaximized()
        }
        Image {
            id: mark
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            width: 18
            height: 18
            source: "../images/logo-128.png"
            sourceSize: Qt.size(36, 36)
            smooth: true
        }
        Label {
            x: 42
            anchors.verticalCenter: parent.verticalCenter
            width: chrome.x - x - 8
            text: qsTr("Messages")
            role: "strong"
            color: window.active ? Theme.text : Theme.textMuted
        }
        WindowButtons {
            id: chrome
            anchors.right: parent.right
            height: parent.height
        }
    }

    ChatPanel {
        id: panel
        y: bar.height
        width: parent.width
        height: parent.height - y
        focus: true
        onNavigate: (page, args) => {
            Chat.toLauncher()
            window.navigate(page, args)
        }
    }

    HoverHandler {
        onPointChanged: TipHost.follow(window.contentItem, point.position.x, point.position.y)
        onHoveredChanged: if (!hovered) TipHost.follow(null, 0, 0)
    }
}
