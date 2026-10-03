import QtQuick
import Portal

// The living portal: the logo's hexagon and vortex, drawn by shaders/vortex.frag.
// Size the item to the area sparks may drift over and place the portal itself
// with centerX and centerY. This is the one showpiece effect in the app; it is
// used by first-run setup and nowhere else.
Item {
    id: portal

    property real centerX: width / 2
    property real centerY: height / 2
    property real cell: 6             // screen pixels per art pixel; whole numbers keep the pixels even
    property bool running: true
    property bool covering: false     // also paint the backdrop, so nothing shows through outside the frame
    property real aimX: 0             // where the cursor is relative to the center, -1..1
    property real aimY: 0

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
        SmoothedAnimation { velocity: -1; duration: 500 }
    }
    Behavior on aimY {
        enabled: !Theme.reduceMotion
        SmoothedAnimation { velocity: -1; duration: 500 }
    }
}
