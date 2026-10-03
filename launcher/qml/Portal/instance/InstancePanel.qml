import QtQuick
import Portal

// A titled card on the instance overview. Controls for the header go in
// `trailing`, everything else stacks in the body.
Panel {
    id: panel

    property string title
    property string iconName: ""
    property color iconTone: Theme.textDim
    property string note: ""
    property int pad: 16
    property alias trailing: trailingRow.data
    default property alias body: bodyColumn.data
    property alias spacing: bodyColumn.spacing

    implicitHeight: bodyColumn.y + bodyColumn.implicitHeight + pad

    Accessible.role: Accessible.Grouping
    Accessible.name: title

    Row {
        id: heading
        x: panel.pad
        y: panel.pad
        height: 20
        spacing: 8

        Icon {
            visible: panel.iconName.length > 0
            name: panel.iconName
            size: 16
            color: panel.iconTone
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            text: panel.title
            role: "title"
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            visible: panel.note.length > 0
            text: panel.note
            role: "small"
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: 1
        }
    }

    Row {
        id: trailingRow
        anchors.right: parent.right
        anchors.rightMargin: panel.pad - 4
        anchors.verticalCenter: heading.verticalCenter
        spacing: 4
    }

    Column {
        id: bodyColumn
        x: panel.pad
        y: panel.pad + 20 + 12
        width: panel.width - panel.pad * 2
        spacing: 0
    }
}
