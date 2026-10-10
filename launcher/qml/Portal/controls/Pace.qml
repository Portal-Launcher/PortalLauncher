pragma Singleton

import QtQuick

// Two things the shell and the controls tell each other about how busy the
// window is, so background work knows when to keep out of the way.
QtObject {
    id: pace

    // True while a game is running and the launcher is in the background.
    // Anything that animates on its own checks it, so a hidden launcher next
    // to a running game costs nothing.
    property bool asleep: false

    // When someone last moved the pointer or turned the wheel over the window.
    property double lastInput: 0
    // When a list last moved, whether or not a hand was on it (a glide or a fling keeps going).
    property double lastMotion: 0

    // One clock for every mark that turns in steps (a calm Spinner). However many
    // of them are on screen, the window draws eight times a second for all of them
    // together, and the clock stops when the last one goes.
    property int steppers: 0
    property int step: 0
    readonly property Timer stepClock: Timer {
        interval: 125
        repeat: true
        running: pace.steppers > 0 && !pace.asleep
        onTriggered: pace.step = (pace.step + 1) % 8
    }

    function touch() {
        lastInput = Date.now()
    }

    function motion() {
        lastMotion = Date.now()
    }

    // Nobody has used the window, and nothing has been scrolling, for `ms`.
    function quiet(ms) {
        return Date.now() - Math.max(lastInput, lastMotion) > ms
    }
}
