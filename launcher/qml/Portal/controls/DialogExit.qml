import QtQuick
import Portal

// A dialog goes with a fade a step longer than a menu's, so the scrim and the
// panel leave together.
Transition {
    NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.fast; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.exit }
}