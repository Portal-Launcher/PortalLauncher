import QtQuick
import Portal

// Where the numbers under it come from, in two quiet lines: who counted the worlds and who sees
// them, then what counts the servers, with the one way to change it when there is one.
Column {
    id: source

    property string text
    property string reach
    property string actionText: ""
    signal activated()

    spacing: 6

    Accessible.role: Accessible.Grouping
    Accessible.name: reach.length > 0 ? text + " " + reach : text

    Row {
        width: parent.width
        spacing: 8

        Icon {
            y: 2
            name: "monitor"
            size: 13
            color: Theme.textDim
        }
        Label {
            width: parent.width - 21
            text: source.text
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
        }
    }
    Item {
        visible: source.reach.length > 0
        width: parent.width
        height: Math.max(reachText.implicitHeight, fix.visible ? fix.height : 0)

        Icon {
            id: reachIcon
            y: reachText.y + 2
            name: "server"
            size: 13
            color: Theme.textDim
        }
        Label {
            id: reachText
            x: 21
            width: Math.min(parent.width - 21 - (fix.visible ? fix.width + 12 : 0), implicitWidth)
            anchors.verticalCenter: fix.visible ? fix.verticalCenter : undefined
            text: source.reach
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
        }
        Button {
            id: fix
            objectName: "statsSourceFix"
            visible: source.actionText.length > 0
            x: reachText.x + reachText.width + 4
            variant: "ghost"
            size: "sm"
            text: source.actionText
            trailingIconName: "arrow-right"
            Accessible.description: source.reach
            onClicked: source.activated()
        }
    }
}
