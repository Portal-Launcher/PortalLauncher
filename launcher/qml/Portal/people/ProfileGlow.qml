import QtQuick
import QtQuick.Shapes
import Portal

// Two soft lights on the wall behind a player, in the colours of their skin. Drawn once: nothing here moves.
Item {
    id: glow

    property color keyLight: Theme.accent
    property color fillLight: Theme.accent
    readonly property real amount: Theme.dark ? 1 : 0.55
    // The two fill their frame, or (in a window of its own) end before its edges.
    property bool ends: false
    // Where the player stands in it. The light runs out well before the end of a room this wide, so it has no edge.
    property real stands: width / 2

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeWidth: -1
            fillGradient: RadialGradient {
                centerX: glow.stands
                centerY: glow.height * 0.42
                centerRadius: glow.ends ? glow.height * 0.58 : Math.min(glow.width - glow.stands, glow.height * 0.72)
                focalX: centerX
                focalY: centerY
                GradientStop { position: 0; color: Theme.alpha(glow.keyLight, 0.24 * glow.amount) }
                GradientStop { position: 0.35; color: Theme.alpha(glow.keyLight, 0.11 * glow.amount) }
                GradientStop { position: 0.7; color: Theme.alpha(glow.keyLight, 0.025 * glow.amount) }
                GradientStop { position: 1; color: Theme.alpha(glow.keyLight, 0) }
            }
            PathRectangle { width: glow.width; height: glow.height }
        }
        ShapePath {
            strokeWidth: -1
            fillColor: "transparent"
            fillGradient: glow.ends ? null : second
            readonly property RadialGradient second: RadialGradient {
                centerX: glow.stands * 0.4
                centerY: glow.height * 0.86
                centerRadius: Math.min(glow.width - centerX, glow.height * 0.55)
                focalX: centerX
                focalY: centerY
                GradientStop { position: 0; color: Theme.alpha(glow.fillLight, 0.15 * glow.amount) }
                GradientStop { position: 0.5; color: Theme.alpha(glow.fillLight, 0.045 * glow.amount) }
                GradientStop { position: 1; color: Theme.alpha(glow.fillLight, 0) }
            }
            PathRectangle { width: glow.width; height: glow.height }
        }
    }
    // A light this soft has fewer shades than it is wide, and shows them as rings. This breaks them up; it is too fine to see.
    ShaderEffect {
        anchors.fill: parent
        property real amount: 0.014
        property vector2d size: Qt.vector2d(width, height)
        fragmentShader: "../shaders/grain.frag.qsb"
    }
}
