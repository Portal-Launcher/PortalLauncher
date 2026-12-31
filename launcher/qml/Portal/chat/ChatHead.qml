import QtQuick
import Portal

// The strip along the top of the list and of the conversation, equally high so they line up.
Item {
    id: head

    default property alias content: slot.data
    property bool ruled: true

    width: parent ? parent.width : 0
    height: 56

    Item {
        id: slot
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
    }
    Rectangle {
        visible: head.ruled
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.line
    }
}
