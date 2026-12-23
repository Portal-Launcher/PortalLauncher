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
    signal opened()

    readonly property bool hot: near.hovered || activeFocus
    readonly property bool storeStop: true
    readonly property bool lost: entry && entry.cover ? Storefront.looks >= 0 && Storefront.look(entry.cover).w < 0 : false
    readonly property var picture: Covers.pictureOf(entry, lost)

    function countOf(one) {
        const words = { modpack: qsTr("%1 modpacks"), mod: qsTr("%1 mods"), shader: qsTr("%1 shaders"), resourcepack: qsTr("%1 resource packs"), datapack: qsTr("%1 data packs") }
        return one ? (words[one.type] || qsTr("%1 projects")).arg(one.items.length) : ""
    }

    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: entry ? entry.title : ""
    Accessible.description: entry ? [entry.text, entry.by ? qsTr("Picked by %1").arg(entry.by) : "", countOf(entry)].filter(t => t !== "").join(". ") : ""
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
            collection: panel.entry
            role: panel.large ? "body" : "small"
        }
        Item { width: 1; height: 14 }
        Row {
            spacing: 6

            Repeater {
                model: panel.entry ? panel.entry.items.slice(0, panel.large ? 6 : Math.max(2, Math.floor((panel.width - 140) / 32))).map(i => i.hit) : []

                DiscoverIcon {
                    required property var modelData
                    size: 26
                    corner: 6
                    source: modelData.icon
                    name: modelData.title
                }
            }
            Label {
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
