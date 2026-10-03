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

    width: size
    height: size

    Shape {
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
            duration: 800
            loops: Animation.Infinite
            running: spinner.running && spinner.visible && !Pace.asleep
        }
    }
}
