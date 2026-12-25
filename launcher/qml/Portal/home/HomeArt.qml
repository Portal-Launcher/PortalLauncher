import QtQuick
import Portal

// Wide artwork that fills its box, for the top of Home. It darkens only in the
// lower left corner, where a name and buttons can sit, and it can be nudged a
// few pixels with panX and panY to follow the cursor.
Item {
    id: art

    property url source
    property real radius: Theme.radiusLg
    property real zoom: 1.04
    property real scrim: 0.72
    property real side: 0.2
    // Which part of a taller image to keep, 0 is the top and 1 the bottom.
    property real focusY: 0.5
    // -1 to 1 on each axis. `reach` is how many pixels a full push moves the art.
    property real panX: 0
    property real panY: 0
    property real reach: 12
    // Far out of focus: read tiny and drawn large, which is a blur that costs nothing.
    property bool soft: false
    // How large it is read; empty is as large as a banner needs.
    property size decodeSize: Qt.size(0, 0)
    readonly property bool ready: image.status === Image.Ready

    // Always there, and always dark: the name on top is white in both looks, and a
    // cover with clear corners (an icon standing in for one) lets this through.
    Rectangle {
        anchors.fill: parent
        radius: art.radius
        color: Theme.accentInk
    }

    Image {
        id: image
        source: art.source
        asynchronous: true
        cache: true
        visible: false
        smooth: true
        // A window wider than a usual one gets all the picture has.
        sourceSize: art.soft ? Qt.size(48, 27) : art.decodeSize.width > 0 ? art.decodeSize : art.width * Screen.devicePixelRatio > 1600 ? Qt.size(2560, 1440) : Qt.size(1600, 900)
    }

    ShaderEffect {
        id: effect
        anchors.fill: parent
        visible: art.ready
        opacity: art.ready ? 1 : 0

        property variant source: image
        property real zoom: art.zoom
        property real scrim: art.scrim
        property real side: art.side
        property vector2d size: Qt.vector2d(width, height)
        // The shader keeps the edges of a texel sharp once it is larger than a pixel. That is for small
        // pixel art; a full picture is told to be finer than it is, and is smoothed like any other.
        readonly property real fineness: art.soft ? 80 : image.implicitWidth >= 640 ? 8 : 1
        property vector2d texSize: Qt.vector2d(Math.max(1, image.implicitWidth), Math.max(1, image.implicitHeight)).times(fineness)
        property vector2d crop: {
            if (image.implicitWidth <= 0 || image.implicitHeight <= 0 || height <= 0)
                return Qt.vector2d(1, 1)
            const imageAspect = image.implicitWidth / image.implicitHeight
            const boxAspect = width / height
            return imageAspect > boxAspect ? Qt.vector2d(boxAspect / imageAspect, 1) : Qt.vector2d(1, imageAspect / boxAspect)
        }
        // The crop leaves this much of the texture spare on each side.
        readonly property real spareX: Math.max(0, (1 - crop.x / zoom) / 2)
        readonly property real spareY: Math.max(0, (1 - crop.y / zoom) / 2)
        property vector2d offset: {
            const stepX = art.reach * crop.x / (zoom * Math.max(1, width))
            const stepY = art.reach * 0.6 * crop.y / (zoom * Math.max(1, height))
            const rest = (art.focusY - 0.5) * 2 * Math.max(0, spareY - stepY)
            return Qt.vector2d(Math.max(-spareX, Math.min(spareX, art.panX * stepX)),
                               Math.max(-spareY, Math.min(spareY, rest + art.panY * stepY)))
        }
        property vector4d radii: Qt.vector4d(art.radius, art.radius, art.radius, art.radius)

        fragmentShader: "../shaders/homeart.frag.qsb"

        Behavior on opacity {
            NumberAnimation { duration: Theme.slow }
        }
    }
}
