import QtQuick
import Portal

// Placeholder block shown while real content loads. Breathes instead of
// sweeping, which is cheap enough to use a few dozen of at once.
Rectangle {
    id: skeleton

    radius: Theme.radiusSm
    color: Theme.raised

    SequentialAnimation on opacity {
        running: skeleton.visible && !Theme.reduceMotion && !Pace.asleep
        loops: Animation.Infinite
        OpacityAnimator { from: 1; to: 0.45; duration: 800; easing.type: Easing.InOutSine }
        OpacityAnimator { from: 0.45; to: 1; duration: 800; easing.type: Easing.InOutSine }
    }
}
