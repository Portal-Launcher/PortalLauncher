import QtQuick
import QtQuick.Shapes
import Portal

// Indeterminate progress: a three-quarter arc that turns.
Item {
    id: spinner

    property real size: 18
    property color color: Theme.accent
    property bool running: true
    property real thickness: Math.max(1.5, size / 9)
    // Turns in eight steps a second instead of smoothly. For a mark that sits on a page
    // for seconds (waiting for a server to answer): a smooth turn redraws the whole
    // window every frame for as long as it shows.
    property bool calm: false

    width: size
    height: size

    Shape {
        id: turner
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: spinner.color
            strokeWidth: spinner.thickness
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap

            PathAngleArc {
                centerX: spinner.size / 2
                centerY: spinner.size / 2
                radiusX: (spinner.size - spinner.thickness) / 2
                radiusY: radiusX
                startAngle: 0
                sweepAngle: 250
            }
        }

        RotationAnimator on rotation {
            from: 0
            to: 360
            duration: Theme.turn
            loops: Animation.Infinite
            running: !spinner.stepped && spinner.running && spinner.visible && !Pace.asleep
        }
    }

    // Calm ones all step on the one clock in Pace, so ten of them cost what one does.
    // With motion reduced every spinner steps instead of turning.
    readonly property bool stepped: calm || Theme.reduceMotion
    readonly property bool stepping: stepped && running && visible
    onSteppingChanged: Pace.steppers += stepping ? 1 : -1
    Component.onDestruction: if (stepping) Pace.steppers -= 1

    Connections {
        target: Pace
        enabled: spinner.stepping
        function onStepChanged() {
            turner.rotation = Pace.step * 45
        }
    }
}
