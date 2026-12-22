import QtQuick
import Portal

// The picture of an instance. When it has one that can fill the box (a cover
// the person chose, its newest screenshot, the artwork of the pack it was made
// from) that is shown, cropped. When it has none it gets a small world of its
// own: one of twelve lands, set on a ground the colour of the instance's icon.
// A picture too small to fill the box (a pack's logo) is placed beside the land.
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
    // "card" fills the box with the world. "banner" is for a wide strip that has the
    // name and buttons on it already: the world stands to the right, clear of them.
    // "hero" is the same with room to spare.
    property string layout: "card"
    // 0 to 1: how far a banner has shrunk. The world steps back as it does.
    property real quiet: 0

    readonly property bool pictured: instance !== null && String(instance.cover).length > 0
    // True once there is something to put text on: the picture, or the ground of the world.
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
        sourceComponent: own
    }

    // The colour the ground is tinted with: the hue of the instance's own icon,
    // brought to about the same brightness whatever the hue, so a blue reads as
    // strongly as a yellow. A grey icon gets the theme's pale violet grey.
    function inkFrom(base) {
        // An instance deleted out from under a card answers nothing for a moment before the card goes.
        if (base === undefined || base === null || base.hslSaturation === undefined || base.hslSaturation < 0.08)
            return Theme.inkPale
        const hue = base.hslHue < 0 ? 0 : base.hslHue
        const warm = Math.cos((hue - 0.17) * 2 * Math.PI)
        return Qt.hsla(hue, Math.min(0.7, Math.max(0.46, base.hslSaturation * 1.7)), 0.63 - 0.09 * warm, 1)
    }

    readonly property color ink: instance ? inkFrom(instance.posterAccent) : Theme.textDim
    // Obsidian with the ink let into it: a night sky in the instance's own colour.
    // Dark in both looks, like every cover.
    readonly property color ground: Theme.mix(Theme.obsidian, ink, 0.16)
    // The sky over it: night above, and the light low down where the land meets it. A land with one
    // flat colour behind it looked cut out; under a sky it stands somewhere.
    readonly property color skyHigh: Theme.mix(Theme.obsidian, ink, 0.1)
    readonly property color skyLow: Theme.mix(Theme.obsidian, ink, 0.36)
    // False where the icon stands beside the picture already: a pack's logo there would say it twice.
    // A picture the player chose themselves shows either way.
    property bool marked: true

    // Which land is this instance's comes from its id, so it keeps it. The ground
    // comes from its icon. Twelve lands among many instances means two neighbours
    // will sometimes draw the same one, so a view says who stands `beside` this one
    // (to its left, above it) and the land steps aside when a neighbour has it.
    property var beside: []
    readonly property var worlds: ["meadow", "grove", "taiga", "mesa", "lagoon", "mushrooms", "ember", "end", "gloom", "village", "swamp", "peaks"]

    function drawn(inst) {
        return inst ? Math.abs(Theme.hash(inst.instanceId)) % worlds.length : -1
    }

    readonly property int worldIndex: {
        if (!instance)
            return -1
        const mine = drawn(instance)
        const taken = []
        for (const other of beside) {
            if (other && other !== instance && String(other.cover).length === 0)
                taken.push(drawn(other))
        }
        for (const step of [0, 5, 7, 2]) {
            const tried = (mine + step) % worlds.length
            if (taken.indexOf(tried) < 0)
                return tried
        }
        return mine
    }
    readonly property string world: worldIndex >= 0 ? worlds[worldIndex] : ""
    // Half of them are seen from the other corner, which makes twelve lands into twenty-four views.
    readonly property bool turned: instance ? Math.abs(Theme.hash(instance.instanceId + "/corner")) % 2 === 1 : false

    Component {
        id: own

        Item {
            id: face

            readonly property var inst: art.instance
            readonly property string markSource: inst !== null && inst.posterMark !== undefined ? String(inst.posterMark) : ""
            readonly property bool placed: markSource.length > 0 && (art.marked || markSource.startsWith("file:"))
            readonly property bool wide: art.layout !== "card"
            readonly property bool roomy: art.layout === "hero"
            // How much of a banner's world is still there as the banner shrinks.
            readonly property real show: wide ? Math.max(0, 1 - art.quiet * 1.6) : 1

            Rectangle {
                anchors.fill: parent
                topLeftRadius: art.topLeftRadius
                topRightRadius: art.topRightRadius
                bottomLeftRadius: art.bottomRadius
                bottomRightRadius: art.bottomRadius
                gradient: Gradient {
                    GradientStop { position: 0; color: art.skyHigh }
                    GradientStop { position: 0.78; color: art.skyLow }
                    GradientStop { position: 1; color: art.ground }
                }
            }

            Item {
                anchors.fill: parent
                clip: true

                Image {
                    id: land

                    // On a card the land fills the box and runs off its foot. On a strip it stands
                    // at the right and the name has the left to itself: whole where there is room
                    // to spare, and on a low banner taller than the strip, cut by its edges.
                    readonly property real tall: face.wide ? face.height * (face.roomy ? 1.1 : 1.5) : Math.max(face.height, face.width * 9 / 16)

                    width: Math.round(tall * 16 / 9)
                    height: Math.round(tall)
                    x: face.wide ? Math.round(face.width - width * (face.roomy ? 0.97 : 0.9))
                        : Math.round((face.width - width) / 2 + (face.placed ? face.width * 0.16 : 0))
                    y: face.wide ? (face.roomy ? Math.round(face.height * 0.04) : Math.round((face.height - height) * 0.42)) : 0
                    scale: art.zoom
                    mirror: art.turned
                    opacity: face.show
                    source: art.world.length > 0 ? Qt.resolvedUrl("worlds/" + art.world + ".png") : ""
                    sourceSize: face.wide || art.decodeSize.width > 768 ? Qt.size(1152, 648)
                        : art.decodeSize.width > 384 ? Qt.size(768, 432) : Qt.size(384, 216)
                    asynchronous: true
                    smooth: true
                    mipmap: true
                }
            }

            // The same two shades a picture gets, so text stands on this as it does on a cover.
            Rectangle {
                visible: art.dim > 0
                anchors.fill: parent
                topLeftRadius: art.topLeftRadius
                topRightRadius: art.topRightRadius
                bottomLeftRadius: art.bottomRadius
                bottomRightRadius: art.bottomRadius
                color: Theme.alpha(Theme.obsidian, art.dim)
            }
            Rectangle {
                visible: art.scrim > 0
                anchors.fill: parent
                topLeftRadius: art.topLeftRadius
                topRightRadius: art.topRightRadius
                bottomLeftRadius: art.bottomRadius
                bottomRightRadius: art.bottomRadius
                gradient: Gradient {
                    GradientStop { position: Math.min(0.98, art.scrimFrom); color: Theme.alpha(art.scrimTone, 0) }
                    GradientStop { position: Math.max(art.scrimFrom + 0.01, Math.min(1, art.scrimTo)); color: Theme.alpha(art.scrimTone, art.scrim) }
                    GradientStop { position: 1; color: Theme.alpha(art.scrimTone, art.scrim) }
                }
            }

            // A picture too small to fill the box (a pack's logo): on a card it stands at the
            // left of the land, on a strip at the top right.
            Loader {
                id: mark

                readonly property int side: face.wide
                    ? Math.round(Math.min(face.height * 0.48, face.inst && face.inst.posterMarkSize && face.inst.posterMarkSize.height > 0 ? face.inst.posterMarkSize.height : 112))
                    : Math.round(Math.min(face.height * 0.44, face.width * 0.26))

                active: face.placed && face.show > 0
                visible: active
                x: face.wide ? face.width - 28 - side : Math.round(face.width * 0.08)
                y: face.wide ? 22 : Math.round(face.height * 0.42 - side / 2)
                width: side
                height: side
                opacity: face.show
                sourceComponent: Cover {
                    radius: face.wide ? 14 : Math.round(width * 0.16)
                    source: face.inst && face.inst.posterMark !== undefined ? face.inst.posterMark : ""
                    decodeSize: face.wide ? Qt.size(256, 256) : Qt.size(192, 192)
                    placeholder: face.inst && face.inst.posterPlate !== undefined ? face.inst.posterPlate : Theme.raised
                }
            }
        }
    }
}
