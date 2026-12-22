import QtQuick
import Portal

// The picture of a world or a server: a screenshot taken there, else one of Portal's own scenes. The list it stands
// in says which one, so that two beside each other are not the same.
Cover {
    id: art

    property url picture
    property int scene: -1

    source: String(picture).length > 0 ? picture : Scenes.picture(scene)
    decodeSize: Qt.size(384, 216)

    Behavior on zoom {
        NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }
}
