import QtQuick
import QtQuick.Templates as T
import Portal

// One place in a recipe. Pressing it goes on to what lies there.
T.AbstractButton {
    id: slot

    // { item, picture, count, many, name, tip }, or nothing for a gap in a pattern
    property var place: ({})
    property int side: 40
    // What comes out stands a little forward.
    property bool result: false
    readonly property bool filled: place !== undefined && place.picture !== undefined

    implicitWidth: side
    implicitHeight: side
    enabled: filled
    hoverEnabled: true
    Accessible.name: filled ? (place.count !== "" ? place.count + " " : "") + place.name : ""
    Accessible.ignored: !filled

    background: Rectangle {
        radius: Math.min(6, slot.side * 0.18)
        color: slot.filled && (slot.hovered || slot.visualFocus) ? Theme.hover : slot.result ? Theme.raised : Theme.window
        border.width: 1
        border.color: slot.visualFocus ? Theme.accent : slot.filled && slot.hovered ? Theme.lineStrong : Theme.line
    }

    contentItem: Item {
        Image {
            anchors.centerIn: parent
            width: Math.round(slot.side * 0.78)
            height: width
            source: slot.filled ? slot.place.picture : ""
            sourceSize: Qt.size(64, 64)
            asynchronous: true
            mipmap: true
        }
        // More than one thing fits here.
        Rectangle {
            visible: slot.filled && slot.place.many
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 4
            width: 5
            height: 5
            radius: 2.5
            color: Theme.textMuted
        }
        Text {
            visible: slot.filled && text !== ""
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.rightMargin: 3
            anchors.bottomMargin: 1
            text: slot.filled ? slot.place.count : ""
            textFormat: Text.PlainText
            color: Theme.text
            style: Text.Outline
            styleColor: Theme.window
            font.family: Theme.fontUi
            font.pixelSize: slot.side < 30 ? 9 : 12
            font.weight: Font.DemiBold
        }
    }

    HoverHandler {
        cursorShape: slot.filled ? Qt.PointingHandCursor : Qt.ArrowCursor
    }
    Tip {
        text: slot.filled ? slot.place.tip : ""
        shown: slot.filled && (slot.hovered || slot.visualFocus)
    }
}
