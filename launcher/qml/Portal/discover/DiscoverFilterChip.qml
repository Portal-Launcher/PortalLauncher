import QtQuick
import QtQuick.Templates as T
import Portal

// An active filter shown above the results. Clicking it removes the filter.
T.AbstractButton {
    id: chip

    implicitHeight: Theme.controlHeightSm
    implicitWidth: row.implicitWidth + 20
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Remove filter %1").arg(text)

    contentItem: Item {
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 6

            Label {
                text: chip.text
                role: "small"
                font.weight: Font.Medium
                color: Theme.accentText
                anchors.verticalCenter: parent.verticalCenter
            }
            Icon {
                name: "x"
                size: 12
                color: chip.hovered ? Theme.text : Theme.accentText
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }

    background: Rectangle {
        radius: height / 2
        color: chip.down ? Theme.pressed : chip.hovered ? Theme.hover : Theme.accentWash
        border.width: 1
        border.color: chip.hovered ? Theme.lineStrong : Theme.accentLine

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        FocusRing {
            visible: chip.visualFocus
            ringRadius: parent.height / 2
        }
    }
}
