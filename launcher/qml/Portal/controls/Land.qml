import QtQuick
import Portal

// One part of a small land of blocks (see shaders/poster.frag): ridges in flat
// tones of one ink over a ground, worked out from a seed the way a world is.
// It comes in two parts so type or an icon can stand in it: part 0 is the far
// ridge, part 1 the two near ones. Put one of each around what stands between.
ShaderEffect {
    // 0 the far ridge, 1 the two near ones.
    property real part: 0
    property real seed: 0
    // Side of one block in pixels. Keep it a whole number so edges stay sharp.
    property real block: 4
    // Pixels the nearest ridge has slid; the far ones follow less.
    property real drift: 0
    // How high the land reaches, as a share of the height.
    property real horizon: 0.42
    // 1 where the land stands alone, less where text is set on it.
    property real strength: 1
    property real radius: 0
    property vector4d radii: Qt.vector4d(radius, radius, radius, radius)
    property color ground: Theme.obsidian
    property color ink: Theme.accent
    property vector2d size: Qt.vector2d(width, height)

    fragmentShader: "../shaders/poster.frag.qsb"
}
