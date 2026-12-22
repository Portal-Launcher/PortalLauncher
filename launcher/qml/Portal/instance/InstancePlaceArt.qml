import QtQuick
import Portal

// The picture of a world or a server: a screenshot taken there, else the small picture the game
// keeps of it, else one of Portal's own scenes, one that suits the name when it says where it goes.
Cover {
    id: art

    property url picture
    property url icon
    property string name: ""

    readonly property bool small: String(picture).length === 0 && String(icon).length > 0

    source: String(picture).length > 0 ? picture : small ? icon : name.length > 0 ? Scenes.picture(Scenes.names.indexOf(Scenes.pick(name, {}))) : ""
    pixelated: small
    decodeSize: Qt.size(384, 216)

    Behavior on zoom {
        NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }
}
