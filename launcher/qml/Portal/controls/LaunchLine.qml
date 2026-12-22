import QtQuick
import Portal

// The thin line along the bottom edge of whatever stands for an instance (a card,
// Home's banner, the instance page, the top bar) while it starts. It fills with
// the launch's real progress and runs to the end when the game is up. Under a
// picture it then `stays`, whole, for as long as the game runs: a lit line is how
// Portal says "being played" everywhere. A start that fails leaves it red for as
// long as the buttons say so.
Item {
    id: line

    property var instance: null
    property color tone: Theme.accent
    property bool stays: false
    readonly property LaunchState launch: LaunchState {
        instance: line.instance
    }
    readonly property bool shown: launch.phase === "starting" || launch.phase === "failed" || launch.phase === "cancelled" || (stays && launch.phase === "running")

    implicitHeight: 3
    visible: opacity > 0
    opacity: shown ? 1 : 0
    clip: true

    Behavior on opacity {
        NumberAnimation { duration: Theme.normal }
    }

    // Built only while there is something to say, so a resting banner or button carries none of it.
    Loader {
        anchors.fill: parent
        active: line.visible
        sourceComponent: Item {
            Rectangle {
                height: line.height
                radius: height / 2
                width: line.launch.phase === "starting" ? line.width * line.launch.progress : line.width
                color: line.launch.phase === "failed" ? Theme.danger : line.launch.phase === "cancelled" ? Theme.textDim : line.tone

                Behavior on width {
                    NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.standard }
                }
                Behavior on color {
                    ColorAnimation { duration: Theme.fast }
                }
            }

            // Before anything can be measured a short piece runs along the edge, so the
            // first second does not look like nothing happened. Still when motion is reduced.
            Rectangle {
                id: runner
                visible: line.launch.phase === "starting" && !line.launch.measured
                width: Math.max(24, line.width * 0.18)
                height: line.height
                radius: height / 2
                x: Theme.reduceMotion ? 0 : -width
                color: line.tone

                XAnimator on x {
                    running: runner.visible && line.visible && !Theme.reduceMotion && !Pace.asleep
                    from: -runner.width
                    to: line.width
                    duration: Theme.sweep
                    loops: Animation.Infinite
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Theme.standard
                }
            }
        }
    }
}
