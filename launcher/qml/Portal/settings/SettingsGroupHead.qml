import QtQuick
import Portal

// The head of a group of rows, the same in Settings and on an instance's
// Settings tab: its name in sentence case, like every group name in the shell,
// and an optional line under it.
Column {
    id: head

    property string title
    property string caption: ""

    width: parent ? parent.width : 0
    spacing: 4
    visible: title.length > 0

    Label {
        id: name
        width: parent.width
        text: head.title
        role: "group"
        color: Theme.textMuted
        Accessible.role: Accessible.Heading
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
