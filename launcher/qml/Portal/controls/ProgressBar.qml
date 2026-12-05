import QtQuick
import Portal

// Thin progress line. Set indeterminate while the total is unknown.
Item {
    id: bar

    property real value: 0
    property bool indeterminate: false
    property color tone: Theme.accent

    implicitHeight: 4
    implicitWidth: 200
    clip: true

    Accessible.role: Accessible.ProgressBar
    Accessible.name: indeterminate ? qsTr("Working") : qsTr("%1 percent").arg(Math.round(value * 100))

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: Theme.hover
    }
    Rectangle {
        visible: !bar.indeterminate
        width: Math.max(0, Math.min(1, bar.value)) * parent.width
        height: parent.height
        radius: height / 2
        color: bar.tone

        Behavior on width {
            NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.standard }
        }
    }
    Rectangle {
        id: runner
        visible: bar.indeterminate
        // Still when motion is reduced: the whole track at half strength.
        width: Theme.reduceMotion ? parent.width : parent.width * 0.35
        opacity: Theme.reduceMotion ? 0.5 : 1
        height: parent.height
        radius: height / 2
        color: bar.tone

        XAnimator on x {
            running: bar.indeterminate && bar.visible && !Theme.reduceMotion && !Pace.asleep
            from: -runner.width
            to: bar.width
            duration: Theme.sweep
            loops: Animation.Infinite
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Theme.standard
        }
    }
}
