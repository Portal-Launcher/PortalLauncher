import QtQuick
import Portal

// The cards of a row. It turns by whole screens and is walked with the arrows; the wheel over
// it scrolls the page, never the row.
ListView {
    id: rail

    required property var front
    required property var items
    required property real cardWidth
    required property int across

    // The focus ring stands a little outside a card.
    readonly property int bleed: 4

    orientation: ListView.Horizontal
    interactive: false
    clip: true
    cacheBuffer: 0
    model: items.length
    x: -bleed
    leftMargin: bleed
    rightMargin: bleed

    function turn(by) {
        const step = cardWidth + spacing
        const first = Math.round((contentX - originX) / step)
        const to = Math.max(0, Math.min(items.length - across, first + by * across))
        glide.to = originX + to * step - bleed
        glide.restart()
    }

    NumberAnimation {
        id: glide
        target: rail
        property: "contentX"
        duration: Theme.glide
        easing.type: Easing.BezierSpline
        easing.bezierCurve: Theme.emphasized
    }

    delegate: StoreCard {
        id: card
        required property int index
        width: rail.cardWidth
        height: rail.height
        entry: rail.items[index]
        onOpened: rail.front.opened(hit, card)
        onInstallRequested: anchor => rail.front.installRequested(hit, anchor)
        onInstanceRequested: id => rail.front.instanceRequested(id)
        onActiveFocusChanged: if (activeFocus) rail.positionViewAtIndex(index, ListView.Contain)
        // Along the row the cards past its edge come too; at its ends the page takes over.
        readonly property bool padArrows: true
        Keys.onRightPressed: event => walk(event, 1)
        Keys.onLeftPressed: event => walk(event, -1)
        function walk(event, by) {
            const to = index + by
            if (to < 0 || to >= rail.count) {
                event.accepted = false
                return
            }
            rail.positionViewAtIndex(to, ListView.Contain)
            const next = rail.itemAtIndex(to)
            if (next)
                next.forceActiveFocus(Qt.TabFocusReason)
        }
    }
}
