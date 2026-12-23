import QtQuick
import QtQuick.Shapes
import Portal

// Portal's own marks for a game: a solid triangle to play it and a solid square to stop it, drawn
// here and nowhere else. The triangle's weight sits in its back, so it stands a little towards its
// point; its corners are eased by as much as a piece's are. `launch` picks the mark by itself.
Item {
    id: mark

    property real size: 16
    property color color: Theme.text
    // play, stop, or the name of an icon for what is neither
    property string kind: "play"
    readonly property bool drawn: kind === "play" || kind === "stop"

    implicitWidth: size
    implicitHeight: size

    Shape {
        visible: mark.kind === "play"
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            // The eased corners are a line of the same ink round the triangle.
            strokeWidth: mark.size * 0.13
            strokeColor: mark.color
            fillColor: mark.color
            joinStyle: ShapePath.RoundJoin
            startX: mark.size * 0.245
            startY: mark.size * 0.145
            PathLine { x: mark.size * 0.895; y: mark.size * 0.5 }
            PathLine { x: mark.size * 0.245; y: mark.size * 0.855 }
            PathLine { x: mark.size * 0.245; y: mark.size * 0.145 }
        }
    }
    Rectangle {
        visible: mark.kind === "stop"
        anchors.centerIn: parent
        width: Math.round(mark.size * 0.72)
        height: width
        radius: 1.5
        color: mark.color
    }
    Loader {
        anchors.centerIn: parent
        active: !mark.drawn && mark.kind.length > 0
        sourceComponent: Icon {
            name: mark.kind
            size: mark.size
            color: mark.color
        }
    }
}
