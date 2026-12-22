import QtQuick
import QtQuick.Shapes
import Portal

// What a list shows when it has nothing in it: an outline the size and shape of the first
// item, standing where that item will go. The page around it keeps its toolbar and its
// layout, so an empty tab looks like the same tab with room in it instead of a notice put
// in its place. A whole page that has nothing yet wants EmptyState; a filter that hides
// everything wants EmptyState's quiet form.
Item {
    id: slot

    // What is true, first: "No worlds in this instance".
    property string text
    // How that changes, in one sentence. Optional.
    property string detail
    // A key that fills the list, drawn as a key cap above the words (F2 for a screenshot).
    property string keyCap: ""
    property real radius: Theme.radiusLg
    // Words above the buttons, centred, for a slot shaped like a tile rather than a row.
    property bool stacked: width < 560
    // Off: only the words, starting where the page's own words start.
    property bool outlined: true
    default property alias actions: actionRow.data

    // A button that is hidden takes no room, so this asks for width, not children.
    readonly property bool hasActions: actionRow.implicitWidth > 0

    implicitHeight: stacked ? column.implicitHeight + 32 : Math.max(column.implicitHeight, actionRow.implicitHeight) + 32

    Accessible.role: Accessible.Grouping
    Accessible.name: detail.length > 0 ? text + ". " + detail : text

    // Dashed, because the worlds and content tabs take a file dropped here, and a slot
    // drawn solid reads as an item that failed to load.
    Shape {
        visible: slot.outlined
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: Theme.lineStrong
            strokeWidth: 1
            strokeStyle: ShapePath.DashLine
            dashPattern: [4, 3]
            fillColor: "transparent"

            PathRectangle {
                x: 0.5
                y: 0.5
                width: slot.width - 1
                height: slot.height - 1
                radius: slot.radius
            }
        }
    }

    Column {
        id: column
        x: !slot.outlined ? 0 : slot.stacked ? 16 : 20
        width: !slot.outlined ? slot.width - (slot.hasActions && !slot.stacked ? actionRow.width + 20 : 0) : slot.stacked ? slot.width - 32 : slot.width - 40 - (slot.hasActions ? actionRow.width + 20 : 0)
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: slot.stacked && slot.hasActions ? -(actionRow.height + 12) / 2 : 0
        spacing: 4

        Rectangle {
            visible: slot.keyCap.length > 0
            anchors.horizontalCenter: slot.stacked && slot.outlined ? parent.horizontalCenter : undefined
            width: Math.max(28, cap.implicitWidth + 14)
            height: 24
            radius: 5
            color: Theme.raised
            border.width: 1
            border.color: Theme.lineStrong

            // The lower edge a key has, so the cap reads as something to press.
            Rectangle {
                anchors.bottom: parent.bottom
                anchors.horizontalCenter: parent.horizontalCenter
                width: parent.width - 2
                height: 2
                radius: 1
                color: Theme.lineStrong
            }
            Label {
                id: cap
                anchors.centerIn: parent
                anchors.verticalCenterOffset: -1
                text: slot.keyCap
                role: "meta"
                color: Theme.text
            }
        }
        Item {
            visible: slot.keyCap.length > 0
            width: 1
            height: 4
        }
        Label {
            width: parent.width
            horizontalAlignment: slot.stacked && slot.outlined ? Text.AlignHCenter : Text.AlignLeft
            text: slot.text
            role: "strong"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            maximumLineCount: 2
        }
        Label {
            visible: text.length > 0
            width: parent.width
            horizontalAlignment: slot.stacked && slot.outlined ? Text.AlignHCenter : Text.AlignLeft
            text: slot.detail
            role: "small"
            color: slot.outlined ? Theme.textDim : Theme.textMuted
            wrapMode: Text.WordWrap
            maximumLineCount: 3
            lineHeight: 1.25
        }
    }

    Row {
        id: actionRow
        x: !slot.outlined ? (slot.stacked ? 0 : slot.width - width) : slot.stacked ? Math.round((slot.width - width) / 2) : slot.width - width - 16
        y: slot.stacked ? column.y + column.height + 12 : Math.round((slot.height - height) / 2)
        spacing: 8
    }
}
