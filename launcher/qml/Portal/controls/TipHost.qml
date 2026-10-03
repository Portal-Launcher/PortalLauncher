pragma Singleton

import QtQuick
import QtQuick.Templates as T
import Portal

// The one tooltip the whole interface shares. A popup per button made the
// first hover of every button cost a frame or three; this one is built once.
QtObject {
    id: host

    property Item owner: null
    property string text: ""
    property string shortcut: ""
    property string side: "bottom"
    // Moving from one control straight to the next should not wait again.
    property double lastShown: 0

    function request(item, text, shortcut, side, delay) {
        owner = item
        host.text = text
        host.shortcut = shortcut
        host.side = side
        if (popup.visible) {
            popup.parent = item
            return
        }
        wait.interval = delay >= 0 ? delay : Date.now() - lastShown < 400 ? 0 : 450
        wait.restart()
    }

    function release(item) {
        if (owner !== item)
            return
        wait.stop()
        if (popup.visible)
            lastShown = Date.now()
        popup.close()
        owner = null
    }

    readonly property Timer wait: Timer {
        onTriggered: {
            if (!host.owner || !host.owner.visible)
                return
            popup.parent = host.owner
            popup.open()
        }
    }

    readonly property T.ToolTip popup: T.ToolTip {
        readonly property real anchorWidth: parent ? parent.width : 0
        readonly property real anchorHeight: parent ? parent.height : 0

        x: host.side === "right" ? anchorWidth + 8 : Math.round((anchorWidth - width) / 2)
        y: host.side === "right" ? Math.round((anchorHeight - height) / 2) : host.side === "top" ? -height - 8 : anchorHeight + 8
        delay: 0
        timeout: 8000
        margins: 8
        padding: 0
        leftPadding: 9
        rightPadding: 9
        topPadding: 6
        bottomPadding: 6
        implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
        implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding
        closePolicy: T.Popup.NoAutoClose

        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
        }
        exit: Transition {
            NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.instant }
        }

        contentItem: Row {
            spacing: 8
            Label {
                text: host.text
                role: "small"
                color: Theme.text
            }
            Label {
                visible: host.shortcut.length > 0
                text: host.shortcut
                role: "meta"
                color: Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        background: Rectangle {
            color: Theme.pressed
            radius: Theme.radiusSm
            border.width: 1
            border.color: Theme.lineStrong
        }
    }
}
