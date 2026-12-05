import QtQuick
import QtQuick.Templates as T
import Portal

// Previous and next arrows for a row on Home. Looks like an IconButton, but its
// tip is a plain item in the page: the shared tooltip is a popup, and the first
// time one opens it costs a 25 to 45 ms frame, which landed on the paging click.
T.Button {
    id: control

    property string iconName
    property string tip: ""

    implicitWidth: 30
    implicitHeight: 30
    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    scale: down ? Theme.pressScaleSmall : 1

    Accessible.role: Accessible.Button
    Accessible.name: tip
    Accessible.onPressAction: clicked()

    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    // Waits out the delay, then fades in; leaving or pressing hides it again.
    property bool tipReady: false
    onHoveredChanged: {
        tipReady = false
        if (hovered)
            tipDelay.restart()
        else
            tipDelay.stop()
    }
    onDownChanged: if (down) tipReady = false

    Timer {
        id: tipDelay
        interval: 450
        onTriggered: control.tipReady = control.hovered && !control.down
    }

    contentItem: Item {
        Icon {
            anchors.centerIn: parent
            name: control.iconName
            size: 16
            color: control.enabled ? (control.hovered || control.down ? Theme.text : Theme.textMuted) : Theme.textDisabled

            Behavior on color {
                ColorAnimation { duration: Theme.fast }
            }
        }
    }

    background: Rectangle {
        radius: Theme.radius
        color: control.down ? Theme.pressed : control.hovered ? Theme.hover : "transparent"

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
    }

    Rectangle {
        id: bubble
        visible: opacity > 0
        opacity: control.tipReady && control.tip.length > 0 ? 1 : 0
        x: Math.round((control.width - width) / 2)
        y: control.height + 8
        z: 20
        width: label.implicitWidth + 18
        height: label.implicitHeight + 12
        color: Theme.pressed
        radius: Theme.radiusSm
        border.width: 1
        border.color: Theme.lineStrong

        Behavior on opacity {
            NumberAnimation { duration: control.tipReady ? Theme.fast : Theme.instant }
        }

        Label {
            id: label
            anchors.centerIn: parent
            text: control.tip
            role: "small"
        }
    }
}
