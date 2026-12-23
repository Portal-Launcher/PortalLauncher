import QtQuick
import QtQuick.Shapes
import Portal

// Play, pause and stop, filled in. The set Portal's icons come from only has them hollow, so Icon
// draws these in their place, in its own size and colour.
Item {
    id: mark

    property Text icon
    readonly property real size: icon ? icon.size : 16
    readonly property color ink: icon ? icon.color : Theme.text
    readonly property string kind: icon ? icon.name : ""

    width: size
    height: size

    Loader {
        anchors.fill: parent
        sourceComponent: mark.kind === "play" ? play : mark.kind === "stop" ? stop : mark.kind === "pause" ? pause : null
    }

    // The triangle's weight sits in its back, so it stands a little towards its point.
    Component {
        id: play

        Shape {
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                // A line of the same ink round the triangle eases its corners.
                strokeWidth: mark.size * 0.13
                strokeColor: mark.ink
                fillColor: mark.ink
                joinStyle: ShapePath.RoundJoin
                startX: mark.size * 0.27
                startY: mark.size * 0.18
                PathLine { x: mark.size * 0.85; y: mark.size * 0.5 }
                PathLine { x: mark.size * 0.27; y: mark.size * 0.82 }
                PathLine { x: mark.size * 0.27; y: mark.size * 0.18 }
            }
        }
    }
    Component {
        id: stop

        Item {
            Rectangle {
                anchors.centerIn: parent
                width: Math.round(mark.size * 0.36) * 2 + Math.round(mark.size) % 2
                height: width
                radius: mark.size * 0.14
                color: mark.ink
            }
        }
    }
    Component {
        id: pause

        Item {
            Row {
                anchors.centerIn: parent
                spacing: Math.max(2, Math.round(mark.size * 0.2))

                Repeater {
                    model: 2
                    Rectangle {
                        width: Math.max(3, Math.round(mark.size * 0.24))
                        height: Math.round(mark.size * 0.76)
                        radius: mark.size * 0.08
                        color: mark.ink
                    }
                }
            }
        }
    }
}
