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
            duration: 800
            loops: Animation.Infinite
            running: !spinner.calm && spinner.running && spinner.visible && !Pace.asleep
        }
    }

    Timer {
        interval: 125
        repeat: true
        running: spinner.calm && spinner.running && spinner.visible && !Pace.asleep
        onTriggered: turner.rotation = (turner.rotation + 45) % 360
    }
}
