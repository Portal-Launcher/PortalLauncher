import QtQuick
import Portal

// Plain surface for grouping content: one step lighter than the window.
Rectangle {
    property bool interactive: false
    property bool hovered: false

    radius: Theme.radiusLg
    color: interactive && hovered ? Theme.raised : Theme.surface
    border.width: 1
    border.color: interactive && hovered ? Theme.lineStrong : Theme.line

    Behavior on color {
        ColorAnimation { duration: Theme.fast }
    }
}
