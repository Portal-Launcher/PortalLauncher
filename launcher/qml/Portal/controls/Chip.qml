import QtQuick
import QtQuick.Templates as T
import Portal

// Toggle pill used for filters.
T.AbstractButton {
    id: chip

    property string iconName: ""
    property int count: -1

    checkable: true
    implicitHeight: Theme.controlHeightSm
    implicitWidth: row.implicitWidth + 22
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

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
                color: chip.checked ? Theme.accentInk : Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: chip.text
                role: "small"
                font.weight: Font.Medium
                color: chip.checked ? Theme.accentInk : chip.hovered ? Theme.text : Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                visible: chip.count >= 0
                text: chip.count
                role: "small"
                tabular: true
                color: chip.checked ? Theme.alpha(Theme.accentInk, 0.65) : Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }

    background: Rectangle {
        radius: height / 2
        color: chip.checked ? Theme.accent : chip.down ? Theme.pressed : chip.hovered ? Theme.hover : Theme.raised
        border.width: chip.checked ? 0 : 1
        border.color: Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        FocusRing {
            visible: chip.visualFocus
            ringRadius: parent.height / 2
        }
    }
}
