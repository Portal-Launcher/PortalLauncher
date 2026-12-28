import QtQuick
import Portal

// The strip along the top of the panel, as high as the window's own.
Item {
    id: head

    default property alias content: slot.data

    width: parent ? parent.width : 0
    height: 56

    Item {
        id: slot
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
    }
    Rectangle {
        anchors.bottom: parent.bottom
        x: 1
        width: parent.width - 1
        height: 1
        color: Theme.line
    }
}
