import QtQuick
import Portal

// The picture of an instance. When it has one that can fill the box (a cover
// the person chose, its newest screenshot, the artwork of the pack it was made
// from) that is shown, cropped. When it has none, the box is composed from
// what the instance does have: a flat ground in a colour of its icon, the icon
// at a size its pixels can bear, and the game version set large. A picture too
// small to fill the box (a pack's logo) is placed on the ground the same way.
Item {
    id: art

    property var instance: null
    property real radius: Theme.radiusLg
    property real topLeftRadius: radius
    property real topRightRadius: radius
    property real bottomRadius: radius
    property real zoom: 1.0
    property real scrim: 0.0
    property real dim: 0.0
    property size decodeSize: Qt.size(384, 216)
    // "card" sets the icon on the left and the version on the right. "banner" is for
    // a wide strip that has the name and icon on it already: only the version, top right.
    property string layout: "card"
    // 0 to 1: how far a banner has shrunk. The large type leaves as it does.
    property real quiet: 0

    readonly property bool pictured: instance !== null && String(instance.cover).length > 0
    // True once there is something to put text on: the picture, or the composed ground.
    readonly property bool ready: pictured ? (picture.item !== null && picture.item.ready) : instance !== null

    Loader {
        id: picture
        anchors.fill: parent
        active: art.pictured
        sourceComponent: Cover {
            source: art.instance ? art.instance.cover : ""
            topLeftRadius: art.topLeftRadius
            topRightRadius: art.topRightRadius
            bottomRadius: art.bottomRadius
            zoom: art.zoom
            scrim: art.scrim
            dim: art.dim
            decodeSize: art.decodeSize
            placeholder: art.instance && art.instance.coverColor.a > 0 ? art.instance.coverColor : Theme.raised
        }
    }

    Loader {
        anchors.fill: parent
        active: art.instance !== null && !art.pictured
        sourceComponent: art.layout === "banner" ? banner : card
    }

    Component {
        id: card

        Item {
            id: face

            readonly property var inst: art.instance
            readonly property bool placed: inst !== null && String(inst.posterMark).length > 0
            // Room for the icon: under half the height, and never so wide that it meets the version.
            // Both sit a little above the middle, clear of what a card writes along the bottom edge.
            readonly property int room: Math.round(Math.min(height * 0.46, width * 0.28))
            readonly property real middle: Math.round(height * 0.45)
            readonly property int steps: inst && !placed ? pixelSteps(inst.iconNative, room) : 0
            readonly property int side: steps > 0 ? inst.iconNative * steps : room

            function pixelSteps(own, space) {
                return own > 0 && own * 2 <= space ? Math.floor(space / own) : 0
            }

            Rectangle {
                anchors.fill: parent
                topLeftRadius: art.topLeftRadius
                topRightRadius: art.topRightRadius
                bottomLeftRadius: art.bottomRadius
                bottomRightRadius: art.bottomRadius
                color: face.inst ? face.inst.posterGround : Theme.raised
            }

            Text {
                id: version
                anchors.right: parent.right
                anchors.rightMargin: Math.round(parent.width * 0.06)
                y: Math.round(face.middle - height * 0.56)
                width: Math.round(parent.width * 0.56)
                horizontalAlignment: Text.AlignRight
                text: face.inst && face.inst.versionKnown ? face.inst.mcVersion : ""
                color: face.inst ? face.inst.posterAccent : Theme.textDim
                font.family: Theme.fontDisplay
                font.pixelSize: Math.round(parent.height * 0.4)
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 14
                renderType: Text.CurveRendering
                textFormat: Text.PlainText
                maximumLineCount: 1
            }
            Text {
                anchors.right: version.right
                anchors.top: version.bottom
                anchors.topMargin: -Math.round(version.font.pixelSize * 0.1)
                text: face.inst ? face.inst.loader : ""
                color: "#ffffff"
                opacity: 0.74
                font.family: Theme.fontMono
                font.pixelSize: 10
                font.weight: Font.Medium
                font.letterSpacing: 0.7
                font.capitalization: Font.AllUppercase
                textFormat: Text.PlainText
            }

            // The icon, or the small picture that stands in for a cover.
            Loader {
                x: Math.round(parent.width * 0.1)
                y: Math.round(face.middle - height / 2)
                width: face.side
                height: face.side
                sourceComponent: face.placed ? placedMark : iconMark
            }

            Component {
                id: iconMark

                Image {
                    source: face.inst ? face.inst.icon : ""
                    sourceSize: Qt.size(face.side, face.side)
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    smooth: face.steps === 0
                }
            }
            Component {
                id: placedMark

                Cover {
                    radius: Math.round(width * 0.16)
                    source: face.inst ? face.inst.posterMark : ""
                    decodeSize: Qt.size(192, 192)
                    placeholder: face.inst ? face.inst.posterPlate : Theme.raised
                }
            }
        }
    }

    Component {
        id: banner

        Item {
            id: strip

            readonly property var inst: art.instance
            readonly property bool placed: inst !== null && String(inst.posterMark).length > 0
            // The large type shrinks with the strip and is gone before the strip is half its height,
            // so it never ends up behind the name.
            readonly property real show: Math.max(0, 1 - art.quiet * 2.6)
            readonly property real big: Math.round(Math.min(132, height * 0.57))

            Rectangle {
                anchors.fill: parent
                topLeftRadius: art.topLeftRadius
                topRightRadius: art.topRightRadius
                bottomLeftRadius: art.bottomRadius
                bottomRightRadius: art.bottomRadius
                color: strip.inst ? strip.inst.posterGround : Theme.raised
            }

            Loader {
                id: mark
                active: strip.placed && strip.show > 0
                visible: active
                anchors.right: parent.right
                anchors.rightMargin: 28
                y: 22
                width: active ? Math.round(Math.min(strip.height * 0.48, strip.inst.posterMarkSize.height > 0 ? strip.inst.posterMarkSize.height : 112)) : 0
                height: width
                opacity: strip.show
                sourceComponent: Cover {
                    radius: 14
                    source: strip.inst ? strip.inst.posterMark : ""
                    decodeSize: Qt.size(256, 256)
                    placeholder: strip.inst ? strip.inst.posterPlate : Theme.raised
                }
            }

            Text {
                id: wide
                visible: strip.show > 0
                opacity: strip.show
                anchors.right: mark.active ? mark.left : parent.right
                anchors.rightMargin: mark.active ? 24 : 26
                y: -Math.round(strip.big * 0.045)
                text: strip.inst && strip.inst.versionKnown ? strip.inst.mcVersion : ""
                color: strip.inst ? strip.inst.posterAccent : Theme.textDim
                font.family: Theme.fontDisplay
                font.pixelSize: strip.big
                renderType: Text.CurveRendering
                textFormat: Text.PlainText
            }
            Text {
                visible: strip.show > 0 && wide.x - width - 22 > strip.width * 0.42
                opacity: strip.show
                anchors.right: wide.left
                anchors.rightMargin: 22
                anchors.baseline: wide.baseline
                text: strip.inst ? strip.inst.loader : ""
                color: strip.inst ? strip.inst.posterAccent : Theme.textDim
                font.family: Theme.fontDisplay
                font.pixelSize: Math.round(strip.big / 3)
                font.capitalization: Font.AllUppercase
                renderType: Text.CurveRendering
                textFormat: Text.PlainText
            }
        }
    }
}
