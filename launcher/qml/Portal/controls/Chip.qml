import QtQuick
import QtQuick.Templates as T
import Portal

// Toggle pill used for filters.
T.AbstractButton {
    id: chip

    property string iconName: ""
    property int count: -1
    // A chip that filters or switches something should not compete with the
    // page's one violet action. Quiet marks its on-state with a step of value
    // and a border instead of the accent.
    property bool quiet: false

    readonly property color onInk: quiet ? Theme.text : Theme.accentInk

    checkable: true
    implicitHeight: Theme.controlHeightSm
    implicitWidth: row.implicitWidth + 22
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    opacity: enabled ? 1 : 0.5
    scale: down ? Theme.pressScale : 1

    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    // Qt presses a button on Space alone.
    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click() }
    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click() }

    Accessible.role: Accessible.CheckBox
    Accessible.name: text
    Accessible.checked: checked

    contentItem: Item {
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 6

            Icon {
                visible: chip.iconName.length > 0
                name: chip.iconName
                size: 13
                color: chip.checked ? chip.onInk : Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: chip.text
                role: "small"
                font.weight: Font.Medium
                color: chip.checked ? chip.onInk : chip.hovered ? Theme.text : Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                visible: chip.count >= 0
                text: chip.count
                role: "small"
                tabular: true
                color: chip.checked ? Theme.alpha(chip.onInk, 0.65) : Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }

    background: Rectangle {
        radius: height / 2
        color: chip.checked ? (chip.quiet ? Theme.pressed : Theme.accent) : chip.down ? Theme.pressed : chip.hovered ? Theme.hover : Theme.raised
        border.width: chip.checked && !chip.quiet ? 0 : 1
        border.color: chip.checked ? Theme.lineStrong : Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        FocusRing {
            visible: chip.visualFocus
            ringRadius: parent.height / 2
        }
    }
}
