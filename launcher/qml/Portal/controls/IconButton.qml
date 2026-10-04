import QtQuick
import QtQuick.Templates as T
import Portal

// Square button that is only an icon. Always give it a tip, it doubles as
// the accessible name.
T.Button {
    id: control

    property string iconName
    property string tip: ""
    property string shortcut: ""
    property real iconSize: 16
    property int extent: Theme.controlHeight
    property bool active: false
    // Marks the on-state with a step of value instead of the accent.
    property bool quiet: false
    // Off while something the button opened is covering the place the tip would go.
    property bool showTip: true
    property color iconColor: active ? (quiet ? Theme.text : Theme.accentText) : hovered || down ? Theme.text : Theme.textMuted
    property bool onImage: false

    implicitWidth: extent
    implicitHeight: extent
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    scale: down ? 0.94 : 1

    Accessible.role: Accessible.Button
    Accessible.name: tip

    // Enter presses a button that has the keyboard, as Space does.
    Keys.onReturnPressed: event => {
        if (enabled)
            click()
        event.accepted = true
    }
    Keys.onEnterPressed: event => {
        if (enabled)
            click()
        event.accepted = true
    }

    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    contentItem: Item {
        Icon {
            anchors.centerIn: parent
            name: control.iconName
            size: control.iconSize
            color: control.enabled ? control.iconColor : Theme.textDisabled

            Behavior on color {
                ColorAnimation { duration: Theme.fast }
            }
        }
    }

    background: Rectangle {
        radius: Theme.radius
        color: {
            if (control.onImage)
                return control.down ? Qt.rgba(0, 0, 0, 0.7) : control.hovered ? Qt.rgba(0, 0, 0, 0.6) : Qt.rgba(0, 0, 0, 0.42)
            if (control.active)
                return control.quiet ? Theme.pressed : Theme.accentWash
            return control.down ? Theme.pressed : control.hovered ? Theme.hover : "transparent"
        }

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        FocusRing {
            visible: control.visualFocus
        }
    }

    Tip {
        text: control.tip
        shortcut: control.shortcut
        shown: control.hovered && !control.down && control.showTip
    }
}
