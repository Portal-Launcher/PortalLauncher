import QtQuick
import Portal

// The picture of a world or a server: a screenshot taken there, else the small picture the game
// keeps of it, else a land of its own, made from its name.
Item {
    id: art

    property url picture
    property url icon
    property string name: ""
    property real radius: Theme.radiusLg
    property real zoom: 1

    readonly property bool small: String(picture).length === 0
    readonly property bool bare: small && String(icon).length === 0

    Loader {
        anchors.fill: parent
        active: art.bare
        sourceComponent: Item {
            id: land
            readonly property real hue: (Theme.hash(art.name) % 360) / 360
            readonly property real seed: Theme.hash(art.name) % 997
            readonly property color ground: Qt.hsla(hue, 0.36, 0.17, 1)
            readonly property color ink: Qt.hsla(hue, 0.48, 0.58, 1)

            Repeater {
                model: 2

                Land {
                    required property int index
                    anchors.fill: parent
                    part: index
                    seed: land.seed
                    horizon: 0.6
                    radius: art.radius
                    ground: land.ground
                    ink: land.ink
                }
            }
        }
    }
    Loader {
        anchors.fill: parent
        active: !art.bare
        sourceComponent: Cover {
            radius: art.radius
            source: art.small ? art.icon : art.picture
            pixelated: art.small
            zoom: art.zoom
            decodeSize: Qt.size(384, 216)

            Behavior on zoom {
                NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }
        }
    }
}
