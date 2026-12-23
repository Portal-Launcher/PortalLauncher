import QtQuick
import Portal

// What a launch is doing and how far it is, written along the groove Play has gone into. Where the
// portal has filled the groove the same words stand in its ink, letter by letter, so they read at
// every length of the fill in both looks.
Item {
    id: words

    property LaunchState launch
    property string text: launch ? launch.stage : ""
    // How full the groove behind it is, in this item's own pixels.
    property real filled: 0
    property real inset: 14
    property string role: "strong"

    component Line: Item {
        id: line
        property color ink

        width: words.width
        height: words.height

        Label {
            x: words.inset
            width: amount.x - x - 8
            anchors.verticalCenter: parent.verticalCenter
            text: words.text
            role: words.role
            color: line.ink
        }
        Label {
            id: amount
            anchors.right: parent.right
            anchors.rightMargin: words.inset
            anchors.verticalCenter: parent.verticalCenter
            text: words.launch ? words.launch.percent : ""
            role: words.role
            tabular: true
            color: line.ink
        }
    }

    Line { ink: Theme.text }
    Item {
        width: Math.min(words.width, words.filled)
        height: parent.height
        clip: true
        visible: width > 0
        Line { ink: Theme.portalInk }
    }
}
