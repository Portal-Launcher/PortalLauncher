import QtQuick
import Portal

// The picture of an instance. When it has one that can fill the box (a cover
// the person chose, its newest screenshot, the artwork of the pack it was made
// from) that is shown, cropped. When it has none, the box is composed: obsidian,
// the game version set large in a colour of the instance's icon, and in front
// of it a small land of blocks that is this instance's alone. A picture too
// small to fill the box (a pack's logo) is placed on that.
Item {
    id: art

    property var instance: null
    property real radius: Theme.radiusLg
    property real topLeftRadius: radius
    property real topRightRadius: radius
    property real bottomRadius: radius
    property real zoom: 1.0
    property real scrim: 0.0
    property real scrimFrom: 0.3
    property real scrimTo: 1.0
    property color scrimTone: "black"
    property real dim: 0.0
    property size decodeSize: Qt.size(384, 216)
    // "card" is the whole composition. "banner" is for a wide strip that has the name
    // and buttons on it already: the version top right, low land. "hero" is the same
    // with room to spare: taller type, higher land.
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
            scrimFrom: art.scrimFrom
            scrimTo: art.scrimTo
            scrimTone: art.scrimTone
            dim: art.dim
            decodeSize: art.decodeSize
            // A card waits in the picture's own colour. A banner is too large for that: it waits close to the page.
            placeholder: !art.instance || art.instance.coverColor.a === 0 ? Theme.raised : art.layout === "card" ? art.instance.coverColor : Theme.mix(Theme.window, art.instance.coverColor, 0.22)
        }
    }

    Loader {
        anchors.fill: parent
        active: art.instance !== null && !art.pictured
        sourceComponent: art.layout === "card" ? card : banner
    }

    // The colour the type and the land are set in: the hue of the instance's own
    // icon, brought to about the same brightness whatever the hue, so a blue reads
    // as strongly as a yellow. A grey icon gets the theme's pale violet grey.
    function inkFrom(base) {
        if (base.hslSaturation < 0.08)
            return Theme.inkPale
        const hue = base.hslHue < 0 ? 0 : base.hslHue
        const warm = Math.cos((hue - 0.17) * 2 * Math.PI)
        return Qt.hsla(hue, Math.min(0.7, Math.max(0.46, base.hslSaturation * 1.7)), 0.63 - 0.09 * warm, 1)
    }

    readonly property color ink: instance ? inkFrom(instance.posterAccent) : Theme.textDim
    // Obsidian with a breath of the ink in it. Dark in both looks, like every cover.
    readonly property color ground: Theme.mix(Theme.obsidian, ink, 0.06)
    readonly property real seed: instance ? (Theme.hash(instance.instanceId) % 4096) / 13.0 : 0

    // The land of this picture: seeded from the instance, in its ink.
    component OwnLand: Land {
        seed: art.seed
        radii: Qt.vector4d(art.topLeftRadius, art.topRightRadius, art.bottomRadius, art.bottomRadius)
        ground: art.ground
        ink: art.ink
    }

    Component {
        id: card

        Item {
            id: face

            readonly property var inst: art.instance
            readonly property bool placed: inst !== null && String(inst.posterMark).length > 0
            readonly property int side: Math.round(Math.min(height * 0.44, width * 0.26))
            readonly property real block: Math.max(3, Math.round(height / 22))
            // The land slides a little when the card is pointed at.
            readonly property real drift: (art.zoom - 1) * 220

            Rectangle {
                anchors.fill: parent
                topLeftRadius: art.topLeftRadius
                topRightRadius: art.topRightRadius
                bottomLeftRadius: art.bottomRadius
                bottomRightRadius: art.bottomRadius
                color: art.ground
            }

            OwnLand {
                anchors.fill: parent
                block: face.block
                drift: face.drift
            }

            // The game version stands in the land, the far ridge behind it.
            Text {
                anchors.right: parent.right
                anchors.rightMargin: Math.round(parent.width * 0.06)
                anchors.baseline: parent.top
                anchors.baselineOffset: Math.round(parent.height * 0.71)
                width: Math.round(parent.width * (face.placed ? 0.52 : 0.84))
                horizontalAlignment: Text.AlignRight
                text: face.inst && face.inst.versionKnown ? face.inst.mcVersion : ""
                color: art.ink
                font.family: Theme.fontDisplay
                font.pixelSize: Math.round(parent.height * 0.6)
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 14
                renderType: Text.CurveRendering
                textFormat: Text.PlainText
                maximumLineCount: 1
            }

            OwnLand {
                anchors.fill: parent
                part: 1
                block: face.block
                drift: face.drift
            }

            // A picture too small to fill the card (a pack's logo) is set on the land.
            Loader {
                active: face.placed
                x: Math.round(parent.width * 0.08)
                y: Math.round(parent.height * 0.42 - height / 2)
                width: face.side
                height: face.side
                sourceComponent: Cover {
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
            readonly property bool roomy: art.layout === "hero"
            readonly property real block: Math.max(4, Math.round(height / 26))
            readonly property real drift: (art.zoom - 1) * 400
            readonly property real horizon: roomy ? 0.5 : 0.4
            readonly property real big: Math.round(roomy ? Math.min(230, height * 0.56) : Math.min(136, height * 0.58))
            // Room above the numerals, about what they keep from the right edge.
            readonly property int headroom: 26

            Rectangle {
                anchors.fill: parent
                topLeftRadius: art.topLeftRadius
                topRightRadius: art.topRightRadius
                bottomLeftRadius: art.bottomRadius
                bottomRightRadius: art.bottomRadius
                color: art.ground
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

            OwnLand {
                visible: strip.show > 0
                opacity: strip.show
                anchors.fill: parent
                block: strip.block
                drift: strip.drift
                horizon: strip.horizon
                strength: 0.62
            }

            Text {
                id: wide
                visible: strip.show > 0
                opacity: strip.show
                anchors.right: mark.active ? mark.left : parent.right
                anchors.rightMargin: mark.active ? 24 : 30
                anchors.baseline: parent.top
                // The numerals of the display face stand 0.86 of the size tall.
                anchors.baselineOffset: strip.headroom + Math.round(strip.big * 0.86)
                text: strip.inst && strip.inst.versionKnown ? strip.inst.mcVersion : ""
                // The name is written across this, so it steps back to a tone of the ground.
                color: Theme.mix(art.ground, art.ink, 0.3)
                font.family: Theme.fontDisplay
                font.pixelSize: strip.big
                renderType: Text.CurveRendering
                textFormat: Text.PlainText
            }

            // Kept quiet: the name and the buttons are set on this.
            OwnLand {
                visible: strip.show > 0
                opacity: strip.show
                anchors.fill: parent
                part: 1
                block: strip.block
                drift: strip.drift
                horizon: strip.horizon
                strength: 0.62
            }
        }
    }
}