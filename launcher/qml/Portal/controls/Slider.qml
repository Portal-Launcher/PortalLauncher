import QtQuick
import QtQuick.Templates as T
import Portal

T.Slider {
    id: control

    implicitWidth: 200
    implicitHeight: 24
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: Accessible.Slider

    background: Rectangle {
        x: control.leftPadding
        y: control.topPadding + (control.availableHeight - height) / 2
        width: control.availableWidth
        height: 4
        radius: 2
        color: Theme.hover

        Rectangle {
            width: control.visualPosition * parent.width
            height: parent.height
            radius: 2
            color: !control.enabled ? Theme.textDisabled : control.hovered || control.pressed ? Theme.accentHover : Theme.accent
        }
    }

    handle: Rectangle {
        x: control.leftPadding + control.visualPosition * (control.availableWidth - width)
        y: control.topPadding + (control.availableHeight - height) / 2
        width: 16
        height: 16
        radius: 8
        color: control.enabled ? Theme.text : Theme.textDisabled
        // The handle keeps its size: hovered it takes a ring, held the ring turns to the accent.
        border.width: control.enabled && (control.hovered || control.pressed) ? 3 : 0
        border.color: control.pressed ? Theme.accent : Theme.accentLine

        Behavior on border.color {
            ColorAnimation { duration: Theme.fast }
        }

        FocusRing {
            visible: control.visualFocus
            ringRadius: 8
        }
    }
}
