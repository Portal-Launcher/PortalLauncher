import QtQuick
import Portal

// Small panels leave at once: a short fade, nothing that moves.
Transition {
    NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.instant }
}