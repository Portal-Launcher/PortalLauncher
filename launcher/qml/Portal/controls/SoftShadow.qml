import QtQuick
import Portal

// The soft shadow under a rounded panel: fill the panel with it and put it
// behind. It takes the place of RectangularShadow from QtQuick.Effects, which
// in this Qt leaves its inner shader item behind each time it goes. Every menu,
// dialog and popover that closed kept one, with its graphics resources, for as
// long as the launcher ran.
Item {
    id: shadow

    property real radius: 0
    // How soft the edge is, in pixels: about how far past the box the shadow still shows.
    property real blur: 20
    // How much larger than the box the shadow is before it softens.
    property real spread: 0
    property point offset: Qt.point(0, 0)
    property color color: "black"

    readonly property real margin: Math.ceil(blur + Math.max(0, spread))

    ShaderEffect {
        x: shadow.offset.x - shadow.margin
        y: shadow.offset.y - shadow.margin
        width: shadow.width + shadow.margin * 2
        height: shadow.height + shadow.margin * 2
        visible: shadow.width > 0 && shadow.height > 0

        property real corner: Math.max(0, shadow.radius + shadow.spread)
        property real sigma: Math.max(0.5, shadow.blur / 2)
        property vector2d size: Qt.vector2d(width, height)
        property vector2d halfBox: Qt.vector2d(Math.max(0, shadow.width / 2 + shadow.spread), Math.max(0, shadow.height / 2 + shadow.spread))
        property color tone: shadow.color

        fragmentShader: "../shaders/softshadow.frag.qsb"
    }
}
