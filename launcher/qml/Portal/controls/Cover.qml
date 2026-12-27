import QtQuick
import Portal

// An image that fills its box (cropped), with rounded corners done in the
// shader so a grid full of these stays one draw call each.
Item {
    id: cover

    property url source
    property real radius: Theme.radiusLg
    property real topRadius: radius
    property real bottomRadius: radius
    // For a banner that only rounds one top corner; both follow topRadius otherwise.
    property real topLeftRadius: topRadius
    property real topRightRadius: topRadius
    property real zoom: 1.0
    property real scrim: 0.0
    // Where down the picture the darkening starts and where it is at full strength, 0 at the top.
    property real scrimFrom: 0.3
    property real scrimTo: 1.0
    // What the darkening ends in.
    property color scrimTone: "black"
    property real dim: 0.0
    property bool pixelated: false
    // Shown until the image is ready. Give it the art's main colour and a fast
    // scroll shows colour instead of empty tiles.
    property color placeholder: Theme.raised
    property bool fade: false
    property size decodeSize: Qt.size(640, 400)
    // How far across the picture what matters stands, 0 at the left: a wide one is cut around that place, not
    // around its middle.
    property real focusAt: 0.5
    readonly property bool ready: image.status === Image.Ready

    Rectangle {
        anchors.fill: parent
        topLeftRadius: cover.topLeftRadius
        topRightRadius: cover.topRightRadius
        bottomLeftRadius: cover.bottomRadius
        bottomRightRadius: cover.bottomRadius
        color: cover.placeholder
        visible: effect.opacity < 1
    }

    Image {
        id: image
        source: cover.source
        asynchronous: true
        cache: true
        visible: false
        // An image that comes straight from the cache never reports Loading, so only
        // art that really had to be decoded fades in.
        onStatusChanged: if (status === Image.Loading) cover.fade = true
        smooth: !cover.pixelated
        mipmap: false
        sourceSize: cover.decodeSize
    }

    // The part of a picture that is shown around its own place, for the few that say where that is.
    Loader {
        id: aimed
        active: cover.focusAt !== 0.5 && cover.ready && cover.height > 0
        sourceComponent: ShaderEffectSource {
            readonly property real frame: cover.width / cover.height
            readonly property real shape: image.implicitWidth / Math.max(1, image.implicitHeight)
            // How much of its width is in the frame, and how much of its height. Only what is cut at the sides can move.
            readonly property real across: Math.min(1, frame / shape)
            readonly property real down: Math.min(1, shape / frame)

            visible: false
            sourceItem: image
            sourceRect: Qt.rect(image.implicitWidth * Math.max(0, Math.min(1 - across, cover.focusAt - across / 2)), image.implicitHeight * (1 - down) / 2, image.implicitWidth * across, image.implicitHeight * down)
            textureSize: Qt.size(Math.round(sourceRect.width), Math.round(sourceRect.height))
        }
    }

    ShaderEffect {
        id: effect
        anchors.fill: parent
        visible: cover.ready
        opacity: cover.ready ? 1 : 0

        property variant source: aimed.item || image
        property real zoom: cover.zoom
        property real scrim: cover.scrim
        property real scrimFrom: cover.scrimFrom
        property real scrimTo: cover.scrimTo
        property color scrimTone: cover.scrimTone
        property real dim: cover.dim
        property vector2d size: Qt.vector2d(width, height)
        property vector2d crop: {
            if (image.implicitWidth <= 0 || image.implicitHeight <= 0 || height <= 0)
                return Qt.vector2d(1, 1)
            const imageAspect = image.implicitWidth / image.implicitHeight
            const boxAspect = width / height
            // What is cut off is off already.
            if (aimed.item)
                return Qt.vector2d(1, 1)
            return imageAspect > boxAspect ? Qt.vector2d(boxAspect / imageAspect, 1) : Qt.vector2d(1, imageAspect / boxAspect)
        }
        property vector4d radii: Qt.vector4d(cover.topLeftRadius, cover.topRightRadius, cover.bottomRadius, cover.bottomRadius)

        fragmentShader: "../shaders/cover.frag.qsb"

        onOpacityChanged: if (opacity === 1) cover.fade = false

        // Only where it can be seen: pages built ahead out of sight load their pictures too, and
        // a fade there would keep the window drawing for nobody.
        Behavior on opacity {
            enabled: cover.fade && cover.visible
            NumberAnimation { duration: Theme.slow }
        }
    }
}
