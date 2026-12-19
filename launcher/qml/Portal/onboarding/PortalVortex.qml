import QtQuick
import Portal

// The living portal: the logo's hexagon and vortex, drawn by shaders/vortex.frag.
// Size the item to the area sparks may drift over and place the portal itself
// with centerX and centerY. This is the one showpiece effect in the app: first-run
// setup runs it live, and PortalArt shows it as the app's artwork elsewhere.
Item {
    id: portal

    property real centerX: width / 2
    property real centerY: height / 2
    property real cell: 6             // screen pixels per art pixel; whole numbers keep the pixels even
    property bool running: true
    property bool covering: false     // also paint the backdrop, so nothing shows through outside the frame
    property real aimX: 0             // where the cursor is relative to the center, -1..1
    property real aimY: 0
    // Up to four rectangles (x, y, width, height in this item's pixels) that
    // sparks keep out of, so nothing drifts behind text or controls.
    property var keepClear: []

    function keepRect(i) {
        const r = i < keepClear.length ? keepClear[i] : null
        return r ? Qt.vector4d(Math.round(r.x), Math.round(r.y), Math.round(r.width), Math.round(r.height)) : Qt.vector4d(0, 0, 0, 0)
    }

    // Drawn size of the frame, for laying things out around it.
    readonly property real frameHeight: 71.4 * cell
    readonly property real frameWidth: 62 * cell
    readonly property alias effect: effect

    ShaderEffect {
        id: effect
        anchors.fill: parent

        property real time: 11
        property real cell: portal.cell
        property real zoom: 1
        property real open: 0
        property real veil: 0
        property real cover: portal.covering ? 1 : 0
        property real glow: Theme.dark ? 1 : 0
        property real rush: 0
        property vector2d size: Qt.vector2d(width, height)
        property vector2d center: Qt.vector2d(Math.round(portal.centerX), Math.round(portal.centerY))
        property vector2d pointer: Qt.vector2d(portal.aimX, portal.aimY)
        property color backdrop: Theme.sunken
        property color sparkColor: Theme.dark ? Theme.magenta : Qt.darker(Theme.magenta, 1.3)
        property vector4d keepA: portal.keepRect(0)
        property vector4d keepB: portal.keepRect(1)
        property vector4d keepC: portal.keepRect(2)
        property vector4d keepD: portal.keepRect(3)

        fragmentShader: "../shaders/vortex.frag.qsb"

        UniformAnimator {
            target: effect
            uniform: "time"
            from: 11
            to: 3611
            duration: 3600000
            loops: Animation.Infinite
            running: portal.running && portal.visible && !Theme.reduceMotion
        }
    }

    Behavior on aimX {
        enabled: !Theme.reduceMotion
        SmoothedAnimation { velocity: -1; duration: Theme.follow }
    }
    Behavior on aimY {
        enabled: !Theme.reduceMotion
        SmoothedAnimation { velocity: -1; duration: Theme.follow }
    }
}
