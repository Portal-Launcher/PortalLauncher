import QtQuick
import Portal

// What a page shows when it has nothing to list. Says why, and what to do next.
Item {
    id: empty

    property string iconName: "box"
    property string title
    property string detail
    default property alias actions: actionRow.data

    implicitHeight: column.implicitHeight
    implicitWidth: 420

    Column {
        id: column
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 420)
        spacing: 0

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 64
            height: 64
            radius: 18
            color: Theme.raised
            border.width: 1
            border.color: Theme.line

            Icon {
                anchors.centerIn: parent
                name: empty.iconName
                size: 26
                color: Theme.accentText
            }
        }
        Item { width: 1; height: 20 }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: empty.title
            role: "heading"
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        Item { width: 1; height: 8 }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: empty.detail
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.35
        }
        Item { width: 1; height: actionRow.children.length > 0 ? 22 : 0 }
        Row {
            id: actionRow
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 10
        }
    }
}
