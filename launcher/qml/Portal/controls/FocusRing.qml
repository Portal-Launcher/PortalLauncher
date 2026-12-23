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
    // A bright accent is all but lost on a light page.
    border.color: Theme.dark ? Theme.accent : Theme.accentText
    visible: false
}
