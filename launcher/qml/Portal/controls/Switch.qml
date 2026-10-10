import QtQuick
import QtQuick.Templates as T
import Portal

T.Switch {
    id: control

    // In a long list of toggles the full accent on every row drowns out the page's
    // one primary action. quiet keeps the on state readable without shouting.
    property bool quiet: false

    implicitWidth: 38
    implicitHeight: 22
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: Accessible.CheckBox
    Accessible.checked: checked

    indicator: Rectangle {
        width: 38
        height: 22
        radius: 11
        color: !control.enabled ? (control.checked ? Theme.mix(Theme.raised, Theme.accent, 0.35) : Theme.raised) : control.checked ? (control.quiet ? Theme.mix(Theme.pressed, Theme.accent, control.hovered ? 0.6 : 0.42) : Theme.accent) : control.hovered ? Theme.pressed : Theme.hover
        border.width: control.checked ? 0 : 1
        border.color: Theme.lineStrong

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        Rectangle {
            x: control.checked ? parent.width - width - 3 : 3
            anchors.verticalCenter: parent.verticalCenter
            width: control.down ? 20 : 16
            height: 16
            radius: 8
            color: !control.enabled ? Theme.textDisabled : control.checked ? (control.quiet ? Theme.text : Theme.accentInk) : Theme.textMuted

            Behavior on x {
                NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }
            Behavior on width {
                NumberAnimation { duration: Theme.fast }
            }
        }

        FocusRing {
            visible: control.visualFocus
            ringRadius: 11
        }
    }
}
