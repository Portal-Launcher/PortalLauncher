import QtQuick
import QtQuick.Templates as T
import Portal

T.MenuSeparator {
    implicitHeight: 9
    implicitWidth: 100
    contentItem: Item {
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            x: 6
            width: parent.width - 12
            height: 1
            color: Theme.line
        }
    }
}
