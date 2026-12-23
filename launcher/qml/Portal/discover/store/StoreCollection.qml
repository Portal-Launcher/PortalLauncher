import QtQuick
import Portal
import Portal.Backend
import ".."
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
        if (kinds.length === 1)
            return amountOf(kinds[0], one.count)
        return kinds.length === 2 && one.count === one.items.length ? kinds.map(k => amountOf(k, of[k])).join(", ") : amountOf("", one.count)
    }

    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: entry ? entry.title : ""
    Accessible.description: entry ? [entry.text, named && entry.by ? qsTr("Picked by %1").arg(entry.by) : "", countOf(entry)].filter(t => t !== "").join(". ") : ""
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
        scrim: 0.96
        scrimFrom: 0.12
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
            id: inside
            width: parent.width
            spacing: 6
            // As many icons as leave room for the count.
            readonly property int most: Math.min(6, Math.max(1, Math.floor((width - count.implicitWidth) / 32)))

            Repeater {
                model: panel.entry ? panel.entry.items.slice(0, inside.most).map(i => i.hit) : []

                DiscoverIcon {
                    required property var modelData
                    size: 26
                    corner: 6
                    source: modelData.icon
                    name: modelData.title
                }
            }
            Label {
                id: count
                leftPadding: 6
                height: 26
                verticalAlignment: Text.AlignVCenter
                text: panel.countOf(panel.entry)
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
