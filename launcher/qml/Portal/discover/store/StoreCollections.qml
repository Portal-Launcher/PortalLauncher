import QtQuick
import Portal
import Portal.Backend

// Collections: the first as a wide picture, the next two beside it as posters. The rest are behind "See all".
Item {
    id: collections

    required property var section
    required property var front

    readonly property var items: section.items
    readonly property real gap: 14
    readonly property int across: Math.min(items.length, width >= 900 ? 3 : width >= 560 ? 2 : 1)
    // Two are equals. Of three, the first gets more.
    readonly property bool led: across === 3
    // A week with a name is one person's from end to end, and "See all" holds that week alone.
    readonly property bool special: section.special === true
    readonly property real room: width - (across - 1) * gap
    readonly property real firstWidth: led ? Math.round(room * 0.42) : Math.floor(room / across)
    readonly property real otherWidth: led ? Math.floor((room - firstWidth) / 2) : firstWidth

    function heightFor(w) {
        return 62 + 340
    }

    StoreHeading {
        width: parent.width
        title: collections.section.title
        reason: collections.section.reason
        // Every other collection of this kind is behind it.
        more: collections.items.length > collections.across || !collections.special
        onMoreRequested: collections.front.seeAll(collections.section)
    }
    Repeater {
        model: collections.items.slice(0, collections.across)

        StoreCollection {
            required property var modelData
            required property int index

            x: index === 0 ? 0 : collections.firstWidth + collections.gap + (index - 1) * (collections.otherWidth + collections.gap)
            y: 62
            width: index === 0 ? collections.firstWidth : collections.otherWidth
            height: 340
            entry: modelData
            named: !collections.special
            onOpened: collections.front.collectionOpened(modelData)
        }
    }
}
