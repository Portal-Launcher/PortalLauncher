import QtQuick
import Portal

// Stand-in picture for a mod, pack or project that has no icon: a small
// thing of pixels made from its name, so the same thing always looks the same
// and a list of them does not read as a column of letters.
ShaderEffect {
    id: glyph

    property string name
    property real cornerRadius: Theme.radius

    readonly property real seed: (Theme.hash(name) % 100000) / 7.0
    readonly property real radius: cornerRadius
    readonly property real dark: Theme.dark ? 1.0 : 0.0
    readonly property vector2d size: Qt.vector2d(width, height)

    implicitWidth: 36
    implicitHeight: 36
    fragmentShader: Qt.resolvedUrl("../shaders/glyph.frag.qsb")
}
