import QtQuick
import Portal

// The icon of an instance, with its corners rounded like everything round it. Many packs' icons are
// full square pictures; one with clear corners is left as it is drawn. Rounded in the shader, so a
// view full of them needs no offscreen pass.
Item {
    id: icon

    property url source
    property real radius: Math.round(width * 0.2)
    // Set where the icon changes size as it is looked at, so its picture is read once.
    property size decodeSize: Qt.size(width * 2, height * 2)

    Image {
        id: image
        source: icon.source
        sourceSize: icon.decodeSize
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        visible: false
    }

    ShaderEffect {
        readonly property real aspect: image.implicitHeight > 0 ? image.implicitWidth / image.implicitHeight : 1

        anchors.centerIn: parent
        visible: image.status === Image.Ready
        width: aspect >= 1 ? icon.width : icon.width * aspect
        height: aspect >= 1 ? icon.height / aspect : icon.height

        property variant source: image
        property real zoom: 1
        property real scrim: 0
        property real scrimFrom: 0
        property real scrimTo: 1
        property color scrimTone: "black"
        property real dim: 0
        property vector2d size: Qt.vector2d(width, height)
        property vector2d crop: Qt.vector2d(1, 1)
        property vector4d radii: Qt.vector4d(icon.radius, icon.radius, icon.radius, icon.radius)

        fragmentShader: "../shaders/cover.frag.qsb"
    }
}
