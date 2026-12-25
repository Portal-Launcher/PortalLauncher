import QtQuick
import Portal

// What a Home list says when it has nothing to list: a hairline tile, one
// sentence about what will appear, and optionally the way to get there.
Item {
    id: empty

    property string iconName: ""
    property string text: ""
    property string actionText: ""

    signal action()

    implicitHeight: Math.max(56, copy.height + 12)

    Rectangle {
        id: tile
        y: 8
        width: 40
        height: 40
        radius: Theme.radius
        color: "transparent"
        border.width: 1
        border.color: Theme.line

        Icon {
            anchors.centerIn: parent
            name: empty.iconName
            size: 18
            color: Theme.textDim
        }
    }

    Column {
        id: copy
        x: tile.width + 14
        // A single line stands level with the middle of the tile.
        y: height < tile.height ? tile.y + Math.round((tile.height - height) / 2) : 6
        width: Math.max(120, empty.width - x)
        spacing: 6

        Label {
            width: parent.width
            text: empty.text
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.25
        }
        Button {
            visible: empty.actionText.length > 0
            size: "sm"
            text: empty.actionText
            trailingIconName: "arrow-right"
            onClicked: empty.action()
            Keys.onReturnPressed: clicked()
            Keys.onEnterPressed: clicked()
            Accessible.onPressAction: clicked()
        }
    }
}
