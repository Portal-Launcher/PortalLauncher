import QtQuick
import Portal

// One of the two surfaces beside the hero: who is online, and where to go.
Rectangle {
    id: panel

    readonly property int pad: 16
    default property alias content: inside.data

    radius: Theme.radiusLg
    color: Theme.surface
    border.width: 1
    border.color: Theme.line

    Item {
        id: inside
        x: panel.pad
        y: panel.pad
        width: panel.width - panel.pad * 2
        height: panel.height - panel.pad * 2
    }
}
