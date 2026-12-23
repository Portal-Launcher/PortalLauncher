import QtQuick
import Portal

// What is cut into the page: the place a Play goes into while the game starts. The top edge throws a shade in, the bottom one
// catches the light. `fill` is how full it is, for work that counts.
Item {
    id: groove

    property color floor: Theme.groove
    property color shade: Theme.grooveShade
    property color lit: Theme.grooveLit
    property real radius: Theme.radiusPiece
    property real leftRadius: radius
    property real rightRadius: radius
    property real fill: 0
    property color fillColor: Theme.portal

    Rectangle {
        anchors.fill: parent
        topLeftRadius: groove.leftRadius
        bottomLeftRadius: groove.leftRadius
        topRightRadius: groove.rightRadius
        bottomRightRadius: groove.rightRadius
        color: groove.lit
    }
    Rectangle {
        width: parent.width
        height: parent.height - 1
        topLeftRadius: groove.leftRadius
        bottomLeftRadius: groove.leftRadius
        topRightRadius: groove.rightRadius
        bottomRightRadius: groove.rightRadius
        color: groove.shade
    }
    Rectangle {
        y: 2
        width: parent.width
        height: parent.height - 3
        topLeftRadius: groove.leftRadius
        bottomLeftRadius: groove.leftRadius
        topRightRadius: groove.rightRadius
        bottomRightRadius: groove.rightRadius
        color: groove.floor

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
    }
    // Filled from the left, as deep as the groove, with the front of it lit.
    Rectangle {
        id: filling
        visible: groove.fill > 0
        y: 2
        width: Math.max(groove.leftRadius * 2, parent.width * Math.min(1, groove.fill))
        height: parent.height - 3
        topLeftRadius: groove.leftRadius
        bottomLeftRadius: groove.leftRadius
        topRightRadius: groove.fill > 0.985 ? groove.rightRadius : 0
        bottomRightRadius: topRightRadius
        color: groove.fillColor

        Behavior on width {
            NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.standard }
        }
        Rectangle {
            visible: groove.fill < 0.985
            anchors.right: parent.right
            width: 2
            height: parent.height
            color: Theme.portalLit
        }
    }
}
