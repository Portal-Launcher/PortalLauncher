import QtQuick
import Portal

// One row of projects under a heading, as many as fit, and two arrows for the rest.
Item {
    id: row

    required property var section
    required property var front

    readonly property var items: section.items
    readonly property real gap: 16
    // Pictures stay about the same size on every window; a wider one shows more of them.
    readonly property int across: Math.max(2, Math.min(6, Math.floor((width + gap) / (268 + gap))))
    readonly property real cardWidth: Math.floor((width - (across - 1) * gap) / across)

    function heightFor(w) {
        const n = Math.max(2, Math.min(6, Math.floor((w + gap) / (268 + gap))))
        return 46 + 16 + Math.round(Math.floor((w - (n - 1) * gap) / n) * 9 / 16) + 74
    }

    StoreHeading {
        width: parent.width
        title: row.section.title
        reason: row.section.reason
        more: row.section.more === true
        paged: rail.contentWidth > rail.width + 1
        canBack: rail.contentX > 1
        canOn: rail.contentX < rail.contentWidth - rail.width - 1
        onMoreRequested: row.front.seeAll(row.section)
        onTurned: by => rail.turn(by)
    }
    StoreRail {
        id: rail
        y: 62 - bleed
        width: parent.width + 2 * bleed
        height: parent.height - y
        front: row.front
        items: row.items
        cardWidth: row.cardWidth
        across: row.across
        spacing: row.gap
    }
}
