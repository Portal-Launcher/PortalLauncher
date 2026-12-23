import QtQuick
import Portal

// The week's highlights: one large and four beside it. On a narrow window, two columns.
Item {
    id: tiles

    required property var section
    required property var front

    readonly property var items: section.items
    readonly property bool wide: width >= 820
    readonly property real gap: 12
    readonly property real bigWidth: wide ? Math.round((width - gap) * 0.5) : width
    readonly property real smallWidth: wide ? (width - bigWidth - gap * 2) / 2 : (width - gap) / 2

    function heightFor(w) {
        return 46 + 16 + (w >= 820 ? Math.round(Math.max(340, Math.min(470, w * 0.33))) : Math.round(w * 0.5) + 2 * (190 + gap))
    }

    StoreHeading {
        id: heading
        width: parent.width
        title: tiles.section.title
        reason: tiles.section.reason
        more: tiles.section.more === true
        onMoreRequested: tiles.front.seeAll(tiles.section)
    }
    Item {
        id: field
        y: 62
        width: parent.width
        height: parent.height - y
        readonly property real bigHeight: tiles.wide ? height : Math.round(tiles.width * 0.5)
        readonly property real smallHeight: tiles.wide ? (height - tiles.gap) / 2 : 190

        Repeater {
            model: tiles.items.slice(0, 5)

            StoreTile {
                id: tile
                required property var modelData
                required property int index
                readonly property int slot: index - 1
                large: index === 0
                x: large ? 0 : (tiles.wide ? tiles.bigWidth + tiles.gap : 0) + (slot % 2) * (tiles.smallWidth + tiles.gap)
                y: large ? 0 : (tiles.wide ? 0 : field.bigHeight + tiles.gap) + Math.floor(slot / 2) * (field.smallHeight + tiles.gap)
                width: large ? tiles.bigWidth : tiles.smallWidth
                height: large ? field.bigHeight : field.smallHeight
                entry: modelData
                onOpened: tiles.front.opened(hit, tile)
                onInstallRequested: anchor => tiles.front.installRequested(hit, anchor)
                onInstanceRequested: id => tiles.front.instanceRequested(id)
            }
        }
    }
}
