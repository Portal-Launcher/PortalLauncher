import QtQuick
import Portal

// How a menu, a popover, a list that drops down or any small panel arrives: it
// fades in and grows the last few percent out of the corner it hangs from. Set the
// popup's transformOrigin to that corner.
Transition {
    ParallelAnimation {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
        NumberAnimation { property: "scale"; from: Theme.popFrom; to: 1; duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }
}