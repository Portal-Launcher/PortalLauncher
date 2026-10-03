import QtQuick
import Portal

// Keyboard focus outline. Sits just outside the control it belongs to.
Rectangle {
    property real ringRadius: Theme.radius

    anchors.fill: parent
    anchors.margins: -3
    radius: ringRadius + 3
    color: "transparent"
    border.width: 2
    border.color: Theme.accent
    visible: false
}
