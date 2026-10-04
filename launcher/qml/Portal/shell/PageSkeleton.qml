import QtQuick
import Portal

// Flat blocks where a page's title, tools and first cards will be, shown while
// the page itself is still being built. Each page has its own shape, so what
// replaces it does not rearrange. Nothing here moves or is measured.
Item {
    id: skeleton

    // home, library, discover, wardrobe, friends, settings, instance
    property string page: "library"

    readonly property int gutter: 28
    readonly property int gap: 16
    readonly property int columns: Math.max(1, Math.floor((width - gutter * 2 + gap) / (232 + gap)))
    readonly property real cardWidth: Math.floor((width - gutter * 2 - (columns - 1) * gap) / columns)
    readonly property real cardHeight: Math.round(cardWidth * 9 / 16) + 64

    component Block: Rectangle {
        radius: Theme.radius
        color: Theme.raised
    }
    component Panel: Rectangle {
        radius: Theme.radiusLg
        color: Theme.surface
        border.width: 1
        border.color: Theme.line
    }

    // The page title every page starts with.
    Block {
        visible: skeleton.page !== "instance"
        x: skeleton.gutter
        y: 32
        width: skeleton.page === "home" ? 220 : 150
        height: 26
        radius: Theme.radiusSm
    }

    // Library and Discover: a search field, chips, and cards or rows.
    Block {
        visible: skeleton.page === "library" || skeleton.page === "discover"
        x: skeleton.gutter
        y: 86
        width: skeleton.page === "discover" ? Math.min(420, skeleton.width - skeleton.gutter * 2) : 250
        height: Theme.controlHeight
    }
    Repeater {
        model: skeleton.page === "library" || skeleton.page === "discover" ? 4 : 0

        Block {
            required property int index

            x: skeleton.gutter + (skeleton.page === "discover" ? 436 : 266) + index * 84
            y: 89
            width: 72
            height: 28
            radius: 14
            visible: x + width < skeleton.width - skeleton.gutter - 120
        }
    }
    Repeater {
        model: skeleton.page === "library" ? skeleton.columns * 2 : 0

        Panel {
            required property int index

            x: skeleton.gutter + (index % skeleton.columns) * (skeleton.cardWidth + skeleton.gap)
            y: 150 + Math.floor(index / skeleton.columns) * (skeleton.cardHeight + skeleton.gap)
            width: skeleton.cardWidth
            height: skeleton.cardHeight
            visible: y < skeleton.height
        }
    }
    Repeater {
        model: skeleton.page === "discover" ? 6 : 0

        Panel {
            required property int index

            x: skeleton.gutter
            y: 140 + index * 92
            width: skeleton.width - skeleton.gutter * 2
            height: 80
            visible: y < skeleton.height
        }
    }

    // Home: a wide hero, then a shelf of cards.
    Panel {
        visible: skeleton.page === "home"
        x: skeleton.gutter
        y: 84
        width: skeleton.width - skeleton.gutter * 2
        height: Math.min(300, Math.max(160, skeleton.height * 0.38))
        radius: Theme.radiusXl
    }
    Repeater {
        model: skeleton.page === "home" ? skeleton.columns : 0

        Panel {
            required property int index

            x: skeleton.gutter + index * (skeleton.cardWidth + skeleton.gap)
            y: Math.min(300, Math.max(160, skeleton.height * 0.38)) + 124
            width: skeleton.cardWidth
            height: skeleton.cardHeight
            visible: y < skeleton.height
        }
    }

    // Wardrobe: the figure on the left, skins on the right.
    Panel {
        visible: skeleton.page === "wardrobe"
        x: skeleton.gutter
        y: 84
        width: Math.min(360, skeleton.width * 0.3)
        height: Math.max(200, skeleton.height - 84 - skeleton.gutter)
        radius: Theme.radiusXl
    }
    Repeater {
        model: skeleton.page === "wardrobe" ? 8 : 0

        Panel {
            required property int index
            readonly property real startX: skeleton.gutter + Math.min(360, skeleton.width * 0.3) + skeleton.gap
            readonly property int perRow: Math.max(1, Math.floor((skeleton.width - startX - skeleton.gutter + skeleton.gap) / 156))

            x: startX + (index % perRow) * 156
            y: 84 + Math.floor(index / perRow) * 196
            width: 140
            height: 180
            visible: y < skeleton.height
        }
    }

    // Friends: a strip of faces, then rows.
    Repeater {
        model: skeleton.page === "friends" ? 6 : 0

        Block {
            required property int index

            x: skeleton.gutter + index * 64
            y: 86
            width: 48
            height: 48
            radius: 14
        }
    }
    Repeater {
        model: skeleton.page === "friends" ? 7 : 0

        Panel {
            required property int index

            x: skeleton.gutter
            y: 160 + index * 68
            width: skeleton.width - skeleton.gutter * 2
            height: 56
            visible: y < skeleton.height
        }
    }

    // Settings: a column of sections and the first rows of one.
    Repeater {
        model: skeleton.page === "settings" ? 7 : 0

        Block {
            required property int index

            x: skeleton.gutter
            y: 88 + index * 44
            width: 180
            height: 34
        }
    }
    Repeater {
        model: skeleton.page === "settings" ? 5 : 0

        Panel {
            required property int index

            x: skeleton.gutter + 204
            y: 88 + index * 96
            width: Math.min(640, skeleton.width - skeleton.gutter * 2 - 204)
            height: 84
            visible: y < skeleton.height
        }
    }

    // Instance: a banner across the top, a row of tabs, two columns.
    Panel {
        visible: skeleton.page === "instance"
        x: 0
        y: 0
        width: skeleton.width
        height: 210
        radius: 0
    }
    Repeater {
        model: skeleton.page === "instance" ? 5 : 0

        Block {
            required property int index

            x: skeleton.gutter + index * 96
            y: 232
            width: 84
            height: 30
            radius: 15
        }
    }
    Panel {
        visible: skeleton.page === "instance"
        x: skeleton.gutter
        y: 284
        width: Math.max(200, (skeleton.width - skeleton.gutter * 2 - skeleton.gap) * 0.62)
        height: Math.max(120, skeleton.height - 284 - skeleton.gutter)
    }
    Panel {
        visible: skeleton.page === "instance"
        x: skeleton.gutter + Math.max(200, (skeleton.width - skeleton.gutter * 2 - skeleton.gap) * 0.62) + skeleton.gap
        y: 284
        width: Math.max(120, (skeleton.width - skeleton.gutter * 2 - skeleton.gap) * 0.38)
        height: Math.max(120, skeleton.height - 284 - skeleton.gutter)
    }
}
