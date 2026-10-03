import QtQuick
import QtQuick.Templates as T
import Portal

T.CheckBox {
    id: control

    implicitHeight: 24
    implicitWidth: indicator.width + (text.length > 0 ? label.implicitWidth + 9 : 0)
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    spacing: 9

    Accessible.role: Accessible.CheckBox
    Accessible.name: text
    Accessible.checked: checked

    indicator: Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: 18
        height: 18
        radius: 5
        color: control.checkState !== Qt.Unchecked ? Theme.accent : control.hovered ? Theme.hover : Theme.raised
        border.width: control.checkState !== Qt.Unchecked ? 0 : 1
        border.color: Theme.lineStrong

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        Icon {
            anchors.centerIn: parent
            name: control.checkState === Qt.PartiallyChecked ? "minus" : "check"
            size: 13
            color: Theme.accentInk
            visible: control.checkState !== Qt.Unchecked
        }

        FocusRing {
            visible: control.visualFocus
            ringRadius: 5
        }
    }

    contentItem: Label {
        id: label
        leftPadding: control.indicator.width + control.spacing
        verticalAlignment: Text.AlignVCenter
        text: control.text
        color: control.enabled ? Theme.text : Theme.textDisabled
    }
}
