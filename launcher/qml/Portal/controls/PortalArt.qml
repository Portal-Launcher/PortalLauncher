import QtQuick
import Portal

// Portal's own artwork: the portal from first-run setup, as a picture for the
// places that used to show a scene (Home's welcome, empty pages, setup cards).
//
// It is still nearly all the time. When it first shows it turns for a moment,
// and an owner that sets `hovered` gets it turning for as long as the pointer
// is on it; either way it eases to a stop. A still portal draws nothing new, so
// a page with one on it costs no more at rest than a page with an image.
Item {
    id: art

    property bool hovered: false
    // Whether what is behind it is dark: the halo and the bright sparks only
    // read on a dark ground, and some owners are dark in both looks.
    property bool darkGround: Theme.dark
    // Share of the item's height the frame takes, before it is fitted to the width.
    property real fill: 0.8
    property real centerX: width / 2
    property real centerY: height / 2
    property real aimX: 0             // where the pointer is relative to the center, -1..1
    property real aimY: 0
    property var keepClear: []

    // Whole screen pixels per art pixel, so the art stays crisp at every size.
    readonly property int cell: Math.max(1, Math.floor(Math.min(height * fill / 71.4, width * 0.92 / 62)))
    readonly property real frameWidth: vortex.frameWidth
    readonly property real frameHeight: vortex.frameHeight

    readonly property bool turning: !Theme.reduceMotion && art.visible && (art.hovered || hello.running)

    Accessible.ignored: true

    PortalVortex {
        id: vortex
        anchors.fill: parent
        centerX: art.centerX
        centerY: art.centerY
        cell: art.cell
        running: false
        aimX: art.aimX
        aimY: art.aimY
        keepClear: art.keepClear
    }

    Binding {
        target: vortex.effect
        property: "glow"
        value: art.darkGround ? 1 : 0
    }
    Binding {
        target: vortex.effect
        property: "sparkColor"
        value: art.darkGround ? Theme.magenta : Qt.darker(Theme.magenta, 1.3)
    }

    // The moment of turning when it first shows.
    Timer {
        id: hello
        interval: 2400
    }

    // Drives the shader's clock by hand: on while turning, and a short ease to
    // a stop after, so it slows down instead of freezing mid-turn.
    NumberAnimation {
        id: clock
        target: vortex.effect
        property: "time"
    }

    function move() {
        clock.stop()
        const now = vortex.effect.time
        if (turning) {
            clock.easing.type = Easing.Linear
            clock.from = now
            clock.to = now + 600
            clock.duration = 600000
        } else {
            clock.easing.type = Easing.OutQuad
            clock.from = now
            clock.to = now + 0.9
            clock.duration = 1400
        }
        clock.start()
    }

    onTurningChanged: move()
    onVisibleChanged: if (visible) hello.restart()
    Component.onCompleted: if (visible) hello.restart()
}
