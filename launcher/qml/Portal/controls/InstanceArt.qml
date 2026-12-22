import QtQuick
import Portal

// The picture of an instance, filling its box: a cover the person chose, its newest screenshot, or
// the picture from the page of the pack it was made from. One that has none of these yet gets one
// of Portal's own scenes until its first game leaves a picture behind. Nothing is drawn on top: the
// icon stands beside the name wherever this is shown.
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
    // "card" waits for its picture in the picture's own colour. A "banner" is too large for that: it
    // waits close to the page.
    property string layout: "card"

    readonly property bool pictured: instance !== null && String(instance.cover).length > 0
    readonly property bool ready: instance !== null && (small || (picture.item !== null && picture.item.ready))
    // A picture the person chose that is too small to fill the box is shown whole, on its own colour.
    readonly property string mark: instance && instance.posterMark !== undefined ? String(instance.posterMark) : ""
    readonly property bool small: !pictured && mark.startsWith("file:")

    // With more instances than scenes two neighbours will sometimes have the same one, so a view
    // names who stands `beside` every other card and that one steps aside. Only every other one:
    // the cards it steps away from then show their own scene, and never step onto it.
    property var beside: []
    readonly property int scene: {
        if (!instance || pictured || small)
            return -1
        const mine = Scenes.of(instance)
        const taken = []
        for (const other of beside) {
            if (other && other !== instance && String(other.cover).length === 0)
                taken.push(Scenes.of(other))
        }
        for (const step of [0, 5, 7, 2]) {
            const tried = (mine + step) % Scenes.count
            if (taken.indexOf(tried) < 0)
                return tried
        }
        return mine
    }

    Loader {
        id: picture
        anchors.fill: parent
        active: art.instance !== null && !art.small
        sourceComponent: Cover {
            source: art.pictured ? art.instance.cover : Scenes.picture(art.scene)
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
            placeholder: !art.pictured ? Theme.obsidian : art.instance.coverColor.a === 0 ? Theme.raised
                : art.layout === "card" ? art.instance.coverColor : Theme.mix(Theme.window, art.instance.coverColor, 0.22)
        }
    }

    Loader {
        anchors.fill: parent
        active: art.small
        sourceComponent: Rectangle {
            topLeftRadius: art.topLeftRadius
            topRightRadius: art.topRightRadius
            bottomLeftRadius: art.bottomRadius
            bottomRightRadius: art.bottomRadius
            color: art.instance && art.instance.posterGround !== undefined ? art.instance.posterGround : Theme.obsidian

            Image {
                anchors.centerIn: parent
                width: Math.round(parent.width * 0.86)
                height: Math.round(parent.height * 0.72)
                source: art.mark
                sourceSize: Qt.size(width * 2, height * 2)
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                scale: art.zoom
            }
            // The same two shades a picture gets, so text stands on this as it does on a cover.
            Rectangle {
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
        }
    }
}
