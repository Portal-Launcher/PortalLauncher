import QtQuick
import Portal

// Flat blocks where a page's title, tools and first cards will be, shown while
// the page itself is still being built. Nothing here moves or is measured.
Item {
    id: skeleton

    readonly property int gutter: 28
    readonly property int gap: 16
    readonly property int columns: Math.max(1, Math.floor((width - gutter * 2 + gap) / (232 + gap)))
    readonly property real cardWidth: Math.floor((width - gutter * 2 - (columns - 1) * gap) / columns)

    Rectangle {
        x: skeleton.gutter
        y: 32
        width: 150
        height: 26
        radius: Theme.radiusSm
        color: Theme.raised
    }
    Rectangle {
        x: skeleton.gutter
        y: 86
        width: 250
        height: Theme.controlHeight
        radius: Theme.radius
        color: Theme.raised
    }
    Repeater {
        model: 4

        Rectangle {
            required property int index

            x: skeleton.gutter + 266 + index * 84
            y: 89
            width: 72
            height: 28
            radius: 14
            color: Theme.raised
            visible: x + width < skeleton.width - skeleton.gutter - 120
        }
    }
    Repeater {
        model: skeleton.columns * 2

        Rectangle {
            required property int index

            x: skeleton.gutter + (index % skeleton.columns) * (skeleton.cardWidth + skeleton.gap)
            y: 150 + Math.floor(index / skeleton.columns) * (Math.round(skeleton.cardWidth * 9 / 16) + 64 + skeleton.gap)
            width: skeleton.cardWidth
            height: Math.round(skeleton.cardWidth * 9 / 16) + 64
            radius: Theme.radiusLg
            color: Theme.surface
            border.width: 1
            border.color: Theme.line
            visible: y < skeleton.height
        }
    }
}
