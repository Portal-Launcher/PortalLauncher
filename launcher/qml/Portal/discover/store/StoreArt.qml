import QtQuick
import Portal
import Portal.Backend
import ".."

// A project's picture, whatever its maker gave us. One that is large enough and of a shape
// that fits fills the frame. A small, square or tall one is shown whole on a ground of its own
// colour. A project with none gets the same small world an instance without a cover gets.
Item {
    id: art

    property var hit: null
    property real radius: Theme.radiusLg
    property bool hot: false
    property real scrim: 0
    property real scrimFrom: 0.3
    // Darkens from the left as well, for a wide picture with its words down the left side.
    property bool sideScrim: false
    property size decodeSize: Qt.size(640, 360)
    // "card", "banner" or "hero": how the small world stands (see InstanceArt).
    property string layout: "card"

    // Chosen by hand to stand here: it fills the frame, and what sticks out is cut.
    property bool chosen: false
    // Only what is shown large asks for the full-size picture, which can be several megabytes.
    property bool full: false

    readonly property string source: hit ? (full && hit.picture ? hit.picture : hit.cover || "") : ""
    // { w, h }: the picture's own size, once it is here. Nothing is guessed before that.
    readonly property var fact: Storefront.looks >= 0 && source !== "" ? Storefront.look(source) : ({ w: 0, h: 0 })
    readonly property bool known: source === "" || fact.w !== 0
    readonly property real shape: fact.h > 0 ? fact.w / fact.h : 0
    // Filling the frame may enlarge a picture a little and may cut a little off it; more than
    // that and it reads as a mistake.
    readonly property bool fills: fact.w > 0 && (chosen ? fact.w >= width * 0.5 : fact.w >= width * 0.72 && shape >= 1.25 && shape <= 2.9)
    readonly property bool framed: fact.w > 0 && !fills
    // -1 is a picture that could not be had.
    readonly property bool own: source === "" || fact.w < 0

    readonly property color ink: hit && hit.ink ? hit.ink : Theme.inkPale
    readonly property color ground: Theme.mix(Theme.obsidian, inkOf(ink), 0.2)
    // Words stand along the foot, where the small world would put the icon: it goes to the top right instead.
    readonly property bool wordsBelow: scrim > 0 && !sideScrim

    function inkOf(base) {
        if (base.hslSaturation < 0.08)
            return Theme.inkPale
        const hue = base.hslHue < 0 ? 0 : base.hslHue
        return Qt.hsla(hue, Math.min(0.7, Math.max(0.42, base.hslSaturation * 1.4)), 0.6, 1)
    }

    Rectangle {
        anchors.fill: parent
        radius: art.radius
        color: art.ground
    }

    Loader {
        anchors.fill: parent
        active: art.fills
        sourceComponent: Cover {
            source: art.source
            radius: art.radius
            placeholder: art.ground
            decodeSize: art.decodeSize
            zoom: art.hot ? Theme.artZoom : 1

            Behavior on zoom {
                NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }
        }
    }

    // Whole and sharp, on its own colour: to the right where there are words on the left,
    // else in the middle. Never larger than it is.
    Loader {
        active: art.framed
        readonly property real room: art.sideScrim ? art.width * 0.44 : art.width - 32
        readonly property real most: art.wordsBelow ? art.height * 0.52 : art.height - (art.sideScrim ? 56 : 24)
        readonly property real fit: art.fact.w > 0 ? Math.min(1, room / art.fact.w, most / art.fact.h) : 0
        width: Math.round(art.fact.w * fit)
        height: Math.round(art.fact.h * fit)
        x: Math.round(art.sideScrim ? art.width - width - 40 : (art.width - width) / 2)
        y: Math.round(art.wordsBelow ? 18 : (art.height - height) / 2)
        sourceComponent: Cover {
            source: art.source
            radius: Theme.radius
            placeholder: art.ground
            decodeSize: art.decodeSize
        }
    }

    Loader {
        anchors.fill: parent
        active: art.own && art.hit !== null
        sourceComponent: InstanceArt {
            radius: art.radius
            layout: art.layout
            zoom: art.hot ? Theme.artZoom : 1
            decodeSize: art.decodeSize
            instance: ({ instanceId: art.hit.id, cover: "", posterMark: art.wordsBelow ? "" : art.hit.icon, posterMarkSize: Qt.size(96, 96), posterGround: art.ground, posterAccent: art.ink, posterPlate: Theme.plate })
        }
    }

    Rectangle {
        anchors.fill: parent
        visible: art.scrim > 0
        radius: art.radius
        gradient: Gradient {
            GradientStop { position: art.scrimFrom; color: Theme.alpha(Theme.obsidian, 0) }
            GradientStop { position: Math.min(0.98, art.scrimFrom + (1 - art.scrimFrom) * 0.6); color: Theme.alpha(Theme.obsidian, art.scrim * 0.82) }
            GradientStop { position: 1; color: Theme.alpha(Theme.obsidian, art.scrim) }
        }
    }
    Loader {
        active: art.own && art.wordsBelow && art.hit !== null && art.hit.icon !== ""
        x: art.width - width - 14
        y: 14
        width: Math.round(Math.max(44, Math.min(88, art.height * 0.26)))
        height: width
        sourceComponent: DiscoverIcon {
            size: parent ? parent.width : 44
            source: art.hit.icon
            name: art.hit.title
        }
    }
    Rectangle {
        anchors.fill: parent
        visible: art.sideScrim
        radius: art.radius
        gradient: Gradient {
            orientation: Gradient.Horizontal
            // Firm as far as the words go: many of these pictures carry a title of their own.
            GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, 0.94) }
            GradientStop { position: 0.4; color: Theme.alpha(Theme.obsidian, 0.8) }
            GradientStop { position: 0.6; color: Theme.alpha(Theme.obsidian, 0.42) }
            GradientStop { position: 0.86; color: Theme.alpha(Theme.obsidian, 0) }
        }
    }
}
