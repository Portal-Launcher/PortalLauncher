import QtQuick
import Portal

// One part of a statistics view or of an instance's overview: its name, set like the name of any
// part of a page, a short note beside it, the part's own controls at the right (`trailing`), and
// everything else under it. It stands on the page itself; the space round it is what holds it together.
Rectangle {
    id: panel

    property string title
    property string note: ""
    // What the body keeps clear of the edge. Nothing, unless a part is given a surface of its own.
    property int pad: 0
    property alias trailing: trailingRow.data
    default property alias body: bodyColumn.data
    property alias spacing: bodyColumn.spacing

    implicitHeight: bodyColumn.y + bodyColumn.implicitHeight + pad
    color: "transparent"

    Accessible.role: Accessible.Grouping
    Accessible.name: title

    // A part that is one stop for the keyboard (activeFocusOnTab set where it is used) is ringed when it has it.
    FocusRing {
        visible: panel.activeFocus
        anchors.margins: -12
        ringRadius: Theme.radiusLg
    }

    Row {
        id: heading
        // What the title and the note may take: the width of the part less whatever sits on the right.
        readonly property real room: panel.width - panel.pad * 2 - (trailingRow.width > 0 ? trailingRow.width + 12 : 0)
        x: panel.pad
        y: panel.pad
        height: 28
        spacing: 12

        Label {
            id: titleLabel
            // A long title gives way to the controls on the right, never runs under them.
            width: Math.min(implicitWidth, Math.max(60, heading.room))
            text: panel.title
            role: "heading"
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            // The note is the first thing to go when the heading is short of room.
            visible: panel.note.length > 0 && titleLabel.implicitWidth + implicitWidth + 12 <= heading.room
            text: panel.note
            color: Theme.textMuted
            anchors.baseline: titleLabel.baseline
        }
    }

    Row {
        id: trailingRow
        anchors.right: parent.right
        anchors.rightMargin: panel.pad
        anchors.verticalCenter: heading.verticalCenter
        spacing: 4
    }

    Column {
        id: bodyColumn
        x: panel.pad
        y: panel.pad + 28 + 14
        width: panel.width - panel.pad * 2
        spacing: 0
    }
}
