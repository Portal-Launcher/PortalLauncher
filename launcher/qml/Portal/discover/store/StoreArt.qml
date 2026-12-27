import QtQuick
import Portal
import Portal.Backend
import ".."

// A project's picture, whatever its maker gave us. One that is large enough and of a shape
// that fits fills the frame. A small, square or tall one is shown whole on a ground of its own
// colour. A project with none gets one of the scenes an instance without a cover gets, sunk into the
// project's own colour so that nobody takes it for a picture of the project; whoever shows it puts the
// project's icon beside its name.
Item {
    id: art

    property var hit: null
    property real radius: Theme.radiusLg
    property bool hot: false
    property real scrim: 0
    property real scrimFrom: 0.3
    // Darkens from the left as well, for a wide picture with its words down the left side.
    property bool sideScrim: false
    // How far across the words go, 0 to 1: many of these pictures carry a title of their own, and the shade holds
    // for as long as there is something to read on it.
    property real wordsTo: 0.5
    // Kept free below a picture shown whole, for buttons that stand there.
    property real footRoom: 0
    property size decodeSize: Qt.size(640, 360)

    // Chosen by hand to stand here: it fills the frame, and what sticks out is cut.
    property bool chosen: false
    // Only what is shown large asks for the full-size picture, which can be several megabytes.
    property bool full: false

    readonly property string cover: hit ? hit.cover || "" : ""
    readonly property string large: full && hit && hit.picture ? hit.picture : ""
    // The large one could not be had: the small one is better than none.
    readonly property string source: large !== "" && (cover === "" || Storefront.looks < 0 || Storefront.look(large).w >= 0) ? large : cover
    // { w, h }: the picture's own size, once it is here. Nothing is guessed before that.
    readonly property var fact: Storefront.looks >= 0 && source !== "" ? Storefront.look(source) : ({ w: 0, h: 0 })
    readonly property bool known: source === "" || fact.w !== 0
    readonly property real shape: fact.h > 0 ? fact.w / fact.h : 0
    // How much of it the frame would leave: many have a name written across them, and half of that is no name.
    // In a very small frame nobody reads one, and a wide picture shown whole would be no more than a strip.
    function staysOf(shape) {
        return shape > 0 && width >= 200 && height > 0 ? Math.min(shape * height / width, width / height / shape) : 1
    }
    // Filling the frame may enlarge a picture a little and may cut a little off it; more than
    // that and it reads as a mistake.
    readonly property bool fills: fact.w > 0 && (chosen ? fact.w >= width * 0.5 : fact.w >= width * 0.72 && shape >= 1.25 && shape <= 2.9 && staysOf(shape) >= 0.6)
    readonly property bool framed: fact.w > 0 && !fills
    // -1 is a picture that could not be had.
    readonly property bool own: source === "" || fact.w < 0

    // Where one shown whole starts, for words that stand left of it.
    readonly property real framedFrom: framed ? frame.x : width
    // Where in it what matters stands, when somebody said so.
    readonly property real focusAt: hit && hit.focus ? hit.focus : 0.5

    readonly property color ink: hit && hit.ink ? hit.ink : Theme.inkPale
    readonly property color ground: Theme.mix(Theme.obsidian, inkOf(ink), 0.2)
    // Words stand along the foot, so a picture shown whole stands above them.
    readonly property bool wordsBelow: scrim > 0 && !sideScrim
    // Where those words begin, where they are said to: the picture ends before them.
    property real wordsTop: 0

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

    // The small picture, which is there long before the large one, until that has faded in over it.
    Loader {
        readonly property var small: art.large !== "" && art.source === art.large && art.cover !== "" && Storefront.looks >= 0 ? Storefront.look(art.cover) : ({ w: 0, h: 0 })
        readonly property real shape: small.h > 0 ? small.w / small.h : 0

        anchors.fill: parent
        active: small.w > 0 && (art.chosen || shape >= 1.25 && shape <= 2.9 && art.staysOf(shape) >= 0.6) && !art.framed && !(filled.item !== null && filled.item.ready && !filled.item.fade)
        sourceComponent: Cover {
            source: art.cover
            focusAt: art.focusAt
            radius: art.radius
            placeholder: art.ground
            decodeSize: Qt.size(384, 216)
            zoom: art.hot ? Theme.artZoom : 1
        }
    }

    Loader {
        id: filled
        anchors.fill: parent
        active: art.fills
        sourceComponent: Cover {
            source: art.source
            focusAt: art.focusAt
            radius: art.radius
            placeholder: art.ground
            decodeSize: art.decodeSize
            zoom: art.hot ? Theme.artZoom : 1

            Behavior on zoom {
                NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }
        }
    }

    // Behind one shown whole, the same picture so small that only its colours are left of it.
    Loader {
        anchors.fill: parent
        active: art.framed
        sourceComponent: Cover {
            source: art.source
            radius: art.radius
            placeholder: art.ground
            decodeSize: Qt.size(48, 27)

            Rectangle {
                anchors.fill: parent
                radius: art.radius
                color: Theme.alpha(Theme.obsidian, 0.55)
            }
        }
    }

    Loader {
        anchors.fill: parent
        active: art.own && art.hit !== null
        sourceComponent: Cover {
            source: Scenes.picture(Scenes.dealtFor(art.hit.id, art.hit.title))
            radius: art.radius
            placeholder: art.ground
            decodeSize: art.decodeSize
            zoom: art.hot ? Theme.artZoom : 1

            Rectangle {
                anchors.fill: parent
                radius: art.radius
                color: Theme.alpha(Theme.mix(Theme.obsidian, art.inkOf(art.ink), 0.34), 0.68)
            }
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
    Rectangle {
        anchors.fill: parent
        visible: art.sideScrim
        radius: art.radius
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, 0.94) }
            GradientStop { position: art.wordsTo * 0.72; color: Theme.alpha(Theme.obsidian, 0.86) }
            GradientStop { position: Math.min(0.98, art.wordsTo); color: Theme.alpha(Theme.obsidian, 0.66) }
            // Where the picture ends before the shade has, it ends part of the way down.
            GradientStop { position: Math.min(1, art.wordsTo + 0.32); color: Theme.alpha(Theme.obsidian, 0.66 * Math.max(0, art.wordsTo - 0.68) / 0.32) }
        }
    }

    // Whole and sharp, and over the shade, which is for words: to the right where there are words on the left,
    // else in the middle. Never larger than it is.
    Loader {
        id: frame
        active: art.framed
        readonly property real room: art.sideScrim ? art.width * 0.44 : art.width - 32
        readonly property real most: art.wordsBelow ? (art.wordsTop > 0 ? Math.max(32, art.wordsTop - 28) : art.height * 0.52) : art.height - art.footRoom - (art.sideScrim ? 56 : 24)
        readonly property real fit: art.fact.w > 0 ? Math.min(1, room / art.fact.w, most / art.fact.h) : 0
        width: Math.round(art.fact.w * fit)
        height: Math.round(art.fact.h * fit)
        x: Math.round(art.sideScrim ? art.width - width - 32 : (art.width - width) / 2)
        y: Math.round(art.wordsBelow ? Math.max(18, (art.wordsTop - height) / 2) : (art.height - art.footRoom - height) / 2)
        sourceComponent: Cover {
            source: art.source
            radius: Theme.radius
            placeholder: art.ground
            decodeSize: art.decodeSize
        }
    }
}
