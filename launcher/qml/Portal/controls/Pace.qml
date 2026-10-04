pragma Singleton

import QtQuick

// Two things the shell and the controls tell each other about how busy the
// window is, so background work knows when to keep out of the way.
QtObject {
    // True while a game is running and the launcher is in the background.
    // Anything that animates on its own checks it, so a hidden launcher next
    // to a running game costs nothing.
    property bool asleep: false

    // When someone last moved the pointer or turned the wheel over the window.
    property double lastInput: 0
    // When a list last moved, whether or not a hand was on it (a glide or a fling keeps going).
    property double lastMotion: 0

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
