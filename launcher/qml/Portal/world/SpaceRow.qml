import QtQuick
import QtQuick.Templates as T
import Portal

// A line that says what and how much, and can be picked: a dimension, or a heavy place.
T.Button {
    id: row

    property string title: ""
    property string detail: ""
    property string value: ""
    property string iconName: ""
    // How much of the whole it is, drawn behind it; 0 draws nothing.
    property real share: 0
    property bool chosen: false
    property string tip: ""

    signal picked()

    width: parent ? parent.width : 0
    height: detail.length > 0 ? 46 : 36
    onClicked: picked()
    Accessible.name: [title, detail, value].filter(t => t.length > 0).join(", ")
    Accessible.checked: chosen

    background: Rectangle {
        radius: Theme.radius
        color: row.down ? Theme.pressed : row.chosen ? Theme.accentWash : row.hovered ? Theme.hover : "transparent"

        FocusRing {
            visible: row.visualFocus
        }
        Rectangle {
            // Less than this is a speck, not a length.
            visible: width >= 6
            x: 12
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 4
            height: 2
            radius: 1
            width: (parent.width - 24) * Math.min(1, row.share)
            color: row.chosen ? Theme.accent : Theme.accentLine
        }
    }
    contentItem: Item {
        Icon {
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            visible: row.iconName.length > 0
            name: row.iconName
            color: row.chosen ? Theme.text : Theme.textMuted
        }
        Column {
            x: row.iconName.length > 0 ? 40 : 12
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - 12 - amount.width - 10
            spacing: 1

            Label {
                width: parent.width
                text: row.title
                role: row.detail.length > 0 || row.chosen ? "strong" : "body"
                tabular: row.detail.length > 0
                elide: Text.ElideRight
            }
            Label {
                visible: row.detail.length > 0
                width: parent.width
                text: row.detail
                role: "small"
                color: Theme.textMuted
                elide: Text.ElideRight
            }
        }
        Label {
            id: amount
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            text: row.value
            tabular: true
            color: Theme.textMuted
        }
    }
    Tip {
        text: row.tip
        shown: row.hovered && row.tip.length > 0
    }
}
