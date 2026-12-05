import QtQuick
import Portal

// Mouse wheel scrolling that glides instead of jumping a fixed step.
// Put it inside a Flickable and point `flickable` at it; touchpads keep
// their native pixel scrolling.
WheelHandler {
    id: wheel

    required property Flickable flickable
    property real step: 110
    property double lastNotch: 0
    property real boost: 1
    // Where the glide is heading.
    property real goal: 0
    // The animation below is made after this binding first runs.
    readonly property bool gliding: glide ? glide.running : false

    target: null
    acceptedDevices: PointerDevice.Mouse
    orientation: Qt.Vertical

    onWheel: event => {
        Pace.touch()
        const f = flickable
        const top = f.originY - f.topMargin
        const bottom = Math.max(top, f.originY + f.contentHeight - f.height + f.bottomMargin)
        // A glide that is still going keeps its goal, so the next notch adds to what
        // is left of it; a list at rest starts from where it is.
        if (!glide.running)
            goal = f.contentY
        // Spinning the wheel quickly means "take me far": each notch that follows
        // closely on the last one travels a little further, up to three times.
        const now = Date.now()
        boost = now - lastNotch < 90 ? Math.min(3, boost + 0.35) : 1
        lastNotch = now
        goal = Math.max(top, Math.min(bottom, goal - event.angleDelta.y / 120 * step * boost))
        if (Theme.reduceMotion) {
            f.contentY = goal
            return
        }
        glide.to = goal
        glide.restart()
    }

    readonly property SmoothedAnimation glide: SmoothedAnimation {
        target: wheel.flickable
        property: "contentY"
        velocity: -1
        duration: Theme.wheel
        easing.type: Easing.OutCubic
    }

    // Anything that is scrolling tells the window, so background work keeps out of the way.
    readonly property Connections watch: Connections {
        target: wheel.flickable
        function onContentYChanged() {
            Pace.motion()
        }
    }
}
