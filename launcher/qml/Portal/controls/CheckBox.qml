import QtQuick
import QtQuick.Templates as T
import Portal

T.CheckBox {
    id: control

    // A box given less room than its words takes a second line rather than cutting them.
    implicitHeight: Math.max(24, label.implicitHeight)
    implicitWidth: indicator.width + (text.length > 0 ? label.implicitWidth + 9 : 0)
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    spacing: 9

    Accessible.role: Accessible.CheckBox
    Accessible.name: text
    Accessible.checked: checked

    // Level with the first line of the words.
    indicator: Rectangle {
        y: 3
        width: 18
        height: 18
        radius: 5
        // Off, on, held down and switched off each read differently, and a box that is
        // ticked but cannot be changed still shows its tick.
        color: !control.enabled ? (control.checkState !== Qt.Unchecked ? Theme.mix(Theme.raised, Theme.accent, 0.35) : Theme.raised)
             : control.checkState !== Qt.Unchecked ? (control.down ? Theme.accentPressed : control.hovered ? Theme.accentHover : Theme.accent)
             : control.down ? Theme.pressed : control.hovered ? Theme.hover : Theme.raised
        border.width: control.checkState !== Qt.Unchecked ? 0 : 1
        border.color: control.enabled ? Theme.lineStrong : Theme.line
        scale: control.down ? Theme.pressScaleSmall : 1

        Behavior on scale {
            NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
        }

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        Icon {
            anchors.centerIn: parent
            name: control.checkState === Qt.PartiallyChecked ? "minus" : "check"
            size: 13
            color: control.enabled ? Theme.accentInk : Theme.textMuted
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
        topPadding: 3
        bottomPadding: 3
        verticalAlignment: Text.AlignVCenter
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        text: control.text
        color: control.enabled ? Theme.text : Theme.textDisabled
    }
}
