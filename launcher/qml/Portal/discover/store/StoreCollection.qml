import QtQuick
import Portal
import Portal.Backend
import ".."
import "../DiscoverUtil.js" as Util
import "StoreCovers.js" as Covers

// One collection as a poster: the picture somebody chose for it, its name and what it is about on the picture, and
// the first of what is in it by their icons.
Item {
    id: panel
    objectName: "collectionPoster"

    required property var entry
    // The one that leads a row says more, and larger.
    property bool large: false
    // Off on its maker's own profile, where it goes without saying.
    property bool named: true
    signal opened()

    readonly property bool hot: near.hovered || activeFocus
    readonly property bool storeStop: true
    readonly property bool lost: entry && entry.cover ? Storefront.looks >= 0 && Storefront.look(entry.cover).w < 0 : false
    readonly property var picture: Covers.pictureOf(entry, lost)

    function amountOf(kind, n) {
        return kind === "modpack" ? qsTr("%Ln modpacks", "", n) : kind === "mod" ? qsTr("%Ln mods", "", n) : kind === "shader" ? qsTr("%Ln shaders", "", n)
            : kind === "resourcepack" ? qsTr("%Ln resource packs", "", n) : kind === "datapack" ? qsTr("%Ln data packs", "", n) : qsTr("%Ln projects", "", n)
    }
    // "4 mods, 1 shader": two kinds are said, more are only counted.
    function countOf(one) {
        if (!one)
            return ""
        const of = ({})
        for (const item of one.items)
            of[item.hit.type] = (of[item.hit.type] || 0) + 1
        const kinds = Object.keys(of).sort((a, b) => of[b] - of[a])
        // Of one in a list only the first are here, and the rest may be something else.
        if (kinds.length === 1 && one.mixed !== true)
            return amountOf(kinds[0], one.count)
        return kinds.length === 2 && one.count === one.items.length ? kinds.map(k => amountOf(k, of[k])).join(", ") : amountOf("", one.count)
    }

    // How many of them are in an instance already. Of one in a list only the first are here, and the rest by key.
    readonly property int have: {
        const rest = entry && entry.rest ? entry.rest : []
        if (!entry || Discover.revision < 0 || entry.count !== entry.items.length + rest.length)
            return 0
        return entry.items.filter(i => Util.isHere(Discover.status(i.hit.id, ""))).length + (rest.length > 0 ? Discover.held(rest) : 0)
    }
    readonly property string inside: have > 0 ? qsTr("%1, you have %2").arg(countOf(entry)).arg(have) : countOf(entry)

    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: entry ? entry.title : ""
    Accessible.description: entry ? [entry.text, named && entry.by ? qsTr("Picked by %1").arg(entry.by) : "", inside].filter(t => t !== "").join(". ") : ""
    Accessible.onPressAction: opened()
    Keys.onReturnPressed: opened()
    Keys.onEnterPressed: opened()
    Keys.onSpacePressed: opened()

    HoverHandler {
        id: near
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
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
        // On a small one the words cover more of the picture, so its shade starts at the top.
        scrim: 0.98
        scrimFrom: panel.large ? 0.12 : 0
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: "transparent"
        border.width: 1
        border.color: panel.hot ? Theme.lineStrong : Theme.onArtRim
    }
    Column {
        x: panel.large ? 24 : 18
        width: parent.width - x * 2
        anchors.bottom: parent.bottom
        anchors.bottomMargin: panel.large ? 22 : 16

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
        Item { width: 1; height: 6 }
        Label {
            width: Math.min(parent.width, 460)
            text: panel.entry ? panel.entry.text : ""
            role: panel.large ? "body" : "small"
            color: Theme.onArtMuted
            wrapMode: Text.WordWrap
            maximumLineCount: 3
            lineHeight: 1.25
        }
        Item { visible: maker.visible; width: 1; height: 6 }
        StoreMaker {
            id: maker
            collection: panel.named ? panel.entry : null
            role: panel.large ? "body" : "small"
        }
        Item { width: 1; height: 14 }
        Row {
            id: icons
            width: parent.width
            spacing: 6
            // As many icons as leave room for the count.
            readonly property int most: Math.min(6, Math.max(0, Math.floor((width - count.implicitWidth - 6) / 32)))

            Repeater {
                model: panel.entry ? panel.entry.items.slice(0, icons.most).map(i => i.hit) : []

                DiscoverIcon {
                    required property var modelData
                    size: 26
                    corner: 6
                    source: modelData.icon
                    name: modelData.title
                    // Where you have some of it, those stand out.
                    opacity: panel.have === 0 || Discover.revision >= 0 && Util.isHere(Discover.status(modelData.id, "")) ? 1 : 0.38
                }
            }
            Item { visible: icons.most > 0; width: 0; height: 1 }
            Label {
                id: count
                width: Math.min(implicitWidth, icons.width - (icons.most > 0 ? icons.most * 32 + 6 : 0))
                height: 26
                verticalAlignment: Text.AlignVCenter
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
