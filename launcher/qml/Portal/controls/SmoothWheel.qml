import QtQuick
import Portal

// Mouse wheel scrolling that glides instead of jumping a fixed step.
// Put it inside a Flickable and point `flickable` at it; touchpads keep
// their native pixel scrolling.
WheelHandler {
    id: wheel

    required property Flickable flickable
    property real step: 110
    property real goal: 0
    property bool gliding: false

    target: null
    acceptedDevices: PointerDevice.Mouse
    orientation: Qt.Vertical

    onWheel: event => {
        const f = flickable
        const top = f.originY - f.topMargin
        const bottom = Math.max(top, f.originY + f.contentHeight - f.height + f.bottomMargin)
        if (!gliding)
            goal = f.contentY
        goal = Math.max(top, Math.min(bottom, goal - event.angleDelta.y / 120 * step))
        if (Theme.reduceMotion) {
            f.contentY = goal
            return
        }
        gliding = true
        glide.to = goal
        glide.restart()
    }

    readonly property SmoothedAnimation glide: SmoothedAnimation {
        target: wheel.flickable
        property: "contentY"
        velocity: -1
        duration: 240
        easing.type: Easing.OutCubic
        onStopped: wheel.gliding = false
    }
}
