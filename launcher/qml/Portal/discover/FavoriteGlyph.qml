import QtQuick
import QtQuick.Shapes
import Portal

// The star of Favorites, drawn at the stroke weight of the app's icons (two units
// in twenty-four) with rounded corners, so it sits among them as one of theirs.
// The icon font has an outline star but no filled one, hence a shape.
Item {
    id: glyph

    property real size: 16
    property bool filled: false
    property color color: Theme.textMuted
    property color fillColor: color

    width: size
    height: size

    // Five points out, five in, the top one straight up. Worked out on a 24 grid and scaled.
    readonly property var points: {
        const out = []
        const unit = size / 24
        const cx = 12 * unit
        const cy = 12.9 * unit
        const outer = 10 * unit
        const inner = 4.3 * unit
        for (let i = 0; i < 10; i++) {
            const r = i % 2 === 0 ? outer : inner
            const a = -Math.PI / 2 + i * Math.PI / 5
            out.push(Qt.point(cx + r * Math.cos(a), cy + r * Math.sin(a)))
        }
        out.push(out[0])
        return out
    }

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeWidth: Math.max(1.2, glyph.size / 12)
            strokeColor: glyph.color
            fillColor: glyph.filled ? glyph.fillColor : "transparent"
            joinStyle: ShapePath.RoundJoin
            capStyle: ShapePath.RoundCap

            PathPolyline {
                path: glyph.points
            }
        }
    }
}
