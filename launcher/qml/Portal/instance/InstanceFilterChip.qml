import QtQuick
import QtQuick.Templates as T
import Portal

// A filter in a dense toolbar. Selected is a flat step up in value, not the
// accent, so the page keeps one violet action.
T.AbstractButton {
    id: chip

    property int count: -1

    checkable: true
    implicitHeight: Theme.controlHeightSm
    implicitWidth: row.implicitWidth + 22
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: Accessible.CheckBox
    Accessible.name: count >= 0 ? text + ", " + count : text
    Accessible.checked: checked

    contentItem: Item {
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 6

            Label {
                text: chip.text
                role: "small"
                font.weight: chip.checked ? Font.DemiBold : Font.Medium
                color: chip.checked || chip.hovered ? Theme.text : Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                visible: chip.count >= 0
                text: chip.count
                role: "small"
                tabular: true
                color: chip.checked ? Theme.textMuted : Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }

    background: Rectangle {
        radius: height / 2
        color: chip.checked ? Theme.pressed : chip.down ? Theme.pressed : chip.hovered ? Theme.hover : Theme.raised
        border.width: 1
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
