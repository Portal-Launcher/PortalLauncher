import QtQuick
import Portal

// The head of a group of rows, the same in Settings and on an instance's
// Settings tab: its name in small mono capitals on a rule that runs to the
// edge, and an optional line under it.
Column {
    id: head

    property string title
    property string caption: ""

    width: parent ? parent.width : 0
    spacing: 6
    visible: title.length > 0

    Item {
        width: parent.width
        height: name.height

        Label {
            id: name
            text: head.title
            role: "meta"
            font.pixelSize: 11
            color: Theme.textMuted
            Accessible.role: Accessible.Heading
        }
        Rectangle {
            x: name.width + 12
            anchors.verticalCenter: name.verticalCenter
            width: Math.max(0, parent.width - x)
            height: 1
            color: Theme.line
        }
    }
    Label {
        visible: head.caption.length > 0
        width: Math.min(parent.width, 600)
        text: head.caption
        role: "small"
        color: Theme.textDim
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        lineHeight: 1.3
    }
}
