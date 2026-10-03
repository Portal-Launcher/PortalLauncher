import QtQuick
import QtQuick.Effects
import Portal

// A short-lived "done, undo?" bar for changes that are easy to regret: deleting
// a world, removing a mod, going back to an earlier set. It leaves by itself
// and waits while the pointer is on it.
Item {
    id: bar

    property string text
    property var action: null
    property bool open: false
    // How far the page's own floating bar already lifts the bottom edge.
    property real lift: 0

    readonly property int stay: 7000

    function show(message, undo) {
        text = message
        action = undo
        open = true
        leave.restart()
    }

    function dismiss() {
        open = false
        leave.stop()
    }

    function take() {
        const run = action
        dismiss()
        if (run)
            run()
    }

    objectName: "undoBar"
    x: 28
    y: parent.height - height - 20 - lift
    width: Math.min(parent.width - 48, row.implicitWidth + 28)
    height: 46
    opacity: open ? 1 : 0
    visible: opacity > 0
    z: 5

    Accessible.role: Accessible.AlertMessage
    Accessible.name: text

    Behavior on opacity {
        NumberAnimation { duration: Theme.normal }
    }
    Behavior on y {
        NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }
    transform: Translate {
        y: bar.open ? 0 : 14

        Behavior on y {
            NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }

    Timer {
        id: leave
        interval: bar.stay
        onTriggered: bar.dismiss()
    }

    HoverHandler {
        onHoveredChanged: {
            if (!bar.open)
                return
            if (hovered)
                leave.stop()
            else
                leave.restart()
        }
    }

    RectangularShadow {
        anchors.fill: panel
        offset.y: 10
        radius: panel.radius
        blur: 28
        color: Qt.rgba(0, 0, 0, Theme.dark ? 0.5 : 0.2)
    }
    Rectangle {
        id: panel
        anchors.fill: parent
        radius: Theme.radiusLg
        color: Theme.raised
        border.width: 1
        border.color: Theme.lineStrong
    }

    Row {
        id: row
        x: 14
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10

        Icon {
            name: "undo-2"
            size: 16
            color: Theme.textMuted
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            width: Math.min(implicitWidth, Math.max(120, bar.parent.width - 48 - 190))
            text: bar.text
            role: "strong"
            anchors.verticalCenter: parent.verticalCenter
        }
        Button {
            objectName: "undoAction"
            size: "sm"
            text: qsTr("Undo")
            anchors.verticalCenter: parent.verticalCenter
            onClicked: bar.take()
        }
        IconButton {
            extent: 28
            iconName: "x"
            iconSize: 14
            tip: qsTr("Dismiss")
            anchors.verticalCenter: parent.verticalCenter
            onClicked: bar.dismiss()
        }
    }
}
