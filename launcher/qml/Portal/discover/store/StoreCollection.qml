import QtQuick
import Portal
import Portal.Backend
import ".."
import "../DiscoverUtil.js" as Util
import "StoreCovers.js" as Covers

// One collection as a poster: the picture somebody chose for it, its name and what it is about on the picture, and
// the first of what is in it by their own pictures.
Item {
    id: panel
    objectName: "collectionPoster"

    required property var entry
    // Says more, and larger, where there is room for it.
    property bool large: width >= 420
    // Off where it goes without saying: on its maker's own profile, and in a week that is all one person's.
    property bool named: true
    // A word on the picture, such as that it is one of this week's.
    property string mark: ""
    signal opened()

    readonly property bool hot: near.hovered || activeFocus
    readonly property bool storeStop: true
    readonly property bool lost: entry && entry.cover ? Storefront.looks >= 0 && Storefront.look(entry.cover).w < 0 : false
    readonly property var picture: Covers.pictureOf(entry, lost)
    readonly property string amount: Covers.countOf(entry)

    // How many of them are in an instance already. Of one in a list only the first are here, and the rest by key.
    readonly property int have: {
        const rest = entry && entry.rest ? entry.rest : []
        if (!entry || Discover.revision < 0 || entry.count !== entry.items.length + rest.length)
            return 0
        return entry.items.filter(i => Util.isHere(Discover.status(i.hit.id, ""))).length + (rest.length > 0 ? Discover.held(rest) : 0)
    }
    readonly property string inside: have > 0 ? qsTr("%1, you have %2").arg(amount).arg(have) : amount

    // Their pictures say more than their icons, as long as there are enough of them for a row.
    readonly property var shots: {
        const all = entry && Storefront.looks >= 0 ? entry.items.map(i => i.hit).filter(h => (h.cover || "") !== "" && worth(Storefront.look(h.cover))) : []
        // A dim one says little this small: those go last.
        const dim = h => Storefront.look(h.cover).l < 0.22
        return all.filter(h => !dim(h)).concat(all.filter(dim))
    }
    // At this size a black screenshot, a banner or a tall picture shows nothing. One that is not known yet counts.
    function worth(fact) {
        return fact.w === 0 || fact.w > 0 && fact.w >= fact.h * 1.2 && fact.w <= fact.h * 2.6 && !(fact.l < 0.13)
    }
    readonly property bool pictured: shots.length >= 3

    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: entry ? entry.title : ""
    Accessible.description: entry ? [mark, entry.text, maker.visible ? qsTr("Picked by %1").arg(entry.by) : "", inside].filter(t => t !== "").join(". ") : ""
    Accessible.onPressAction: opened()
    Keys.onReturnPressed: opened()
    Keys.onEnterPressed: opened()
    Keys.onSpacePressed: opened()

    scale: press.pressed ? Theme.pressScaleLarge : 1
    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    HoverHandler {
        id: near
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        id: press
        onTapped: point => {
            if (!maker.holds(point.scenePosition))
                panel.opened()
        }
    }
    StoreArt {
        anchors.fill: parent
        hit: panel.picture
        full: true
        chosen: panel.entry !== null && (panel.entry.cover || "") !== "" && !panel.lost
        hot: panel.hot
        decodeSize: Qt.size(1152, 648)
        // On a small one the words cover more of the picture, so its shade starts higher.
        scrim: 0.88
        scrimFrom: panel.large ? 0.25 : 0.12
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: "transparent"
        border.width: 1
        border.color: panel.hot ? Theme.onArtLineStrong : Theme.onArtRim
    }
    Rectangle {
        visible: panel.mark !== ""
        x: 14
        y: 14
        width: said.implicitWidth + 16
        height: 24
        radius: Theme.radiusSm
        color: Theme.artTag

        Label {
            id: said
            anchors.centerIn: parent
            text: panel.mark
            role: "caption"
            color: Theme.onArt
        }
    }
    Column {
        x: panel.large ? 24 : 18
        width: parent.width - x * 2
        anchors.bottom: parent.bottom
        anchors.bottomMargin: panel.large ? 20 : 16

        Label {
            width: parent.width
            text: panel.entry ? panel.entry.title : ""
            role: "display"
            font.pixelSize: panel.large ? 34 : 22
            color: Theme.onArt
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            lineHeightMode: Text.FixedHeight
            lineHeight: Math.round(font.pixelSize * 1.2)
        }
        Item { width: 1; height: 4 }
        Label {
            width: Math.min(parent.width, 460)
            text: panel.entry ? panel.entry.text : ""
            role: panel.large ? "body" : "small"
            color: Theme.onArtMuted
            wrapMode: Text.WordWrap
            maximumLineCount: 3
            lineHeight: 1.25
        }
        Item { width: 1; height: 12 }
        Row {
            id: shelf
            // What of it fits on one line. Icons stand in where too few have a picture.
            readonly property real wide: panel.pictured ? (panel.large ? 96 : 72) : 30
            readonly property int most: Math.min(panel.pictured ? (panel.large ? 4 : 3) : 8, Math.floor((parent.width + spacing) / (wide + spacing)))
            spacing: panel.large ? 8 : 6

            Repeater {
                model: panel.pictured ? panel.shots.slice(0, shelf.most) : []

                Cover {
                    required property var modelData
                    width: shelf.wide
                    height: Math.round(width * 9 / 16)
                    source: modelData.cover
                    radius: Theme.radiusSm
                    placeholder: Theme.artTag
                    decodeSize: Qt.size(192, 108)
                    // Where you have some of it, those stand out.
                    opacity: panel.have === 0 || Discover.revision >= 0 && Util.isHere(Discover.status(modelData.id, "")) ? 1 : 0.38

                    Rectangle {
                        anchors.fill: parent
                        radius: Theme.radiusSm
                        color: "transparent"
                        border.width: 1
                        border.color: Theme.onArtLine
                    }
                }
            }
            Repeater {
                model: panel.pictured || !panel.entry ? [] : panel.entry.items.slice(0, shelf.most).map(i => i.hit)

                DiscoverIcon {
                    required property var modelData
                    size: shelf.wide
                    corner: Theme.radiusSm
                    source: modelData.icon
                    name: modelData.title
                    opacity: panel.have === 0 || Discover.revision >= 0 && Util.isHere(Discover.status(modelData.id, "")) ? 1 : 0.38
                }
            }
        }
        Item { width: 1; height: 10 }
        // Side by side where both fit.
        Flow {
            width: parent.width
            spacing: 14

            StoreMaker {
                id: maker
                collection: panel.named ? panel.entry : null
                role: "small"
            }
            Label {
                text: panel.inside
                role: "small"
                color: Theme.onArtMuted
            }
        }
    }
    FocusRing {
        visible: panel.activeFocus
        ringRadius: Theme.radiusLg
    }
}
