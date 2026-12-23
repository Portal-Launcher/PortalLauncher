import QtQuick
import QtQuick.Shapes
import Portal
import "SiteMarks.js" as SiteMarks

// The mark of a site somebody has an account at, in one color like an Icon. The name of the site always stands beside it.
Item {
    id: mark

    property string site
    property real size: 18
    property color color: Theme.textMuted

    width: size
    height: size
    Accessible.ignored: true

    Shape {
        width: 24
        height: 24
        scale: mark.size / 24
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: "transparent"
            strokeWidth: -1
            fillColor: mark.color
            fillRule: ShapePath.OddEvenFill
            PathSvg { path: SiteMarks.path(mark.site) }
        }
    }
}
