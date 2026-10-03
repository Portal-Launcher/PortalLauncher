import QtQuick
import QtQuick.Effects
import Portal

// Appears after a change that is easy to regret, and offers to take it back.
// It leaves on its own; the line along the bottom shows how long is left.
Item {
    id: bar

    readonly property bool open: SettingsUi.undoText.length > 0
    readonly property int stay: 7000
    // The page creates this bar when the first undo is offered, so it starts
    // hidden and slides in once it exists.
    property bool ready: false

    implicitWidth: Math.min(520, row.implicitWidth + 28)
    implicitHeight: 46
    visible: opacity > 0
    opacity: open && ready ? 1 : 0

    Accessible.role: Accessible.AlertMessage
    Accessible.name: SettingsUi.undoText
    Accessible.description: qsTr("Press Ctrl Z to undo")

    Behavior on opacity {
        NumberAnimation { duration: Theme.normal }
    }

    transform: Translate {
        y: bar.open && bar.ready ? 0 : 14
        Behavior on y {
            NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }

    Component.onCompleted: {
        ready = true
        if (open) {
            leave.restart()
            drain.restart()
        }
    }

    Connections {
        target: SettingsUi
        function onUndoSerialChanged() {
            leave.restart()
            drain.restart()
        }
    }

    Timer {
        id: leave
        interval: bar.stay
        onTriggered: SettingsUi.dismissUndo()
    }

    HoverHandler {
        onHoveredChanged: {
            if (!bar.open)
                return
            if (hovered) {
                leave.stop()
                drain.stop()
                timeLeft.width = panel.width - 24
            } else {
                leave.restart()
                drain.restart()
            }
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
            color: Theme.accentText
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            width: Math.min(implicitWidth, 330)
            text: SettingsUi.undoText
            role: "strong"
            anchors.verticalCenter: parent.verticalCenter
        }
        Button {
            objectName: "settingsUndo"
            size: "sm"
            text: qsTr("Undo")
            tip: "Ctrl Z"
            anchors.verticalCenter: parent.verticalCenter
            onClicked: SettingsUi.takeUndo()
        }
        IconButton {
            extent: 28
            iconName: "x"
            iconSize: 14
            tip: qsTr("Dismiss")
            anchors.verticalCenter: parent.verticalCenter
            onClicked: SettingsUi.dismissUndo()
        }
    }

    Rectangle {
        id: timeLeft
        x: 12
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 1
        width: panel.width - 24
        height: 2
        radius: 1
        color: Theme.accentLine

        NumberAnimation {
            id: drain
            target: timeLeft
            property: "width"
            from: panel.width - 24
            to: 0
            duration: bar.stay
        }
    }
}
