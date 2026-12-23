import QtQuick
import Portal

// One part of a profile: its name, what goes beside the name, and what it says.
Column {
    id: section

    property string title
    property string note: ""
    default property alias body: content.data

    width: parent ? parent.width : 0
    spacing: 0

    Accessible.role: Accessible.Grouping
    Accessible.name: title
    Accessible.description: note

    Item {
        width: parent.width
        height: 34

        Label {
            id: heading
            width: Math.min(implicitWidth, parent.width)
            text: section.title
            role: "heading"
            font.pixelSize: 21
            Accessible.role: Accessible.Heading
        }
        Label {
            anchors.left: heading.right
            anchors.leftMargin: 12
            anchors.right: parent.right
            anchors.baseline: heading.baseline
            text: section.note
            color: Theme.textDim
        }
    }
    Column {
        id: content
        width: parent.width
        topPadding: 10
        spacing: 0
    }
}
