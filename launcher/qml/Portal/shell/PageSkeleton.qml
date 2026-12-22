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
    readonly property real coverHeight: Math.round(cardWidth * 9 / 16)
    readonly property real cardHeight: coverHeight + 56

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

    // An instance's card: its picture, and its icon and two lines of words on the page below.
    component Card: Item {
        id: shape

        property int nth: 0

        Panel {
            width: parent.width
            height: Math.round(parent.width * 9 / 16)
        }
        Block {
            x: 2
            y: parent.height - 42
            width: 34
            height: 34
        }
        Block {
            x: 47
            y: parent.height - 42
            width: Math.min(parent.width - 60, 92 + (shape.nth * 47) % 70)
            height: 13
            radius: Theme.radiusSm
        }
        Block {
            x: 47
            y: parent.height - 22
            width: 74
            height: 11
            radius: Theme.radiusSm
        }
    }

    // The page title most pages start with. Home starts with its hero instead.
    Block {
        visible: skeleton.page !== "instance" && skeleton.page !== "home"
        x: skeleton.gutter
        y: skeleton.page === "library" || skeleton.page === "stats" ? 29 : 34
        width: skeleton.page === "library" ? 98 : 124
        height: 30
        radius: Theme.radiusSm
    }

    // Statistics: the picture it opens on, and the three figures under it.
    Panel {
        visible: skeleton.page === "stats"
        x: skeleton.gutter
        y: 86
        width: skeleton.width - skeleton.gutter * 2
        height: width >= 720 ? 260 : 220
    }
    Repeater {
        model: skeleton.page === "stats" && skeleton.width >= 616 ? 3 : 0

        Block {
            required property int index
            x: skeleton.gutter + index * ((skeleton.width - skeleton.gutter * 2 - 64) / 3 + 32)
            y: 86 + (skeleton.width - skeleton.gutter * 2 >= 720 ? 260 : 220) + 44 + 20
            width: 120
            height: 26
            radius: Theme.radiusSm
        }
    }

    // Library: the search field beside the title, the count and tools under them, and cards.
    Block {
        visible: skeleton.page === "library"
        x: skeleton.gutter + 120
        y: 22
        width: Math.max(120, skeleton.width - x - skeleton.gutter - 174)
        height: 44
        radius: 10
    }
    Block {
        visible: skeleton.page === "library"
        x: skeleton.width - skeleton.gutter - 160
        y: 23
        width: 160
        height: 42
    }
    Block {
        visible: skeleton.page === "library"
        x: skeleton.gutter
        y: 95
        width: 88
        height: 14
        radius: Theme.radiusSm
    }
    Repeater {
        model: skeleton.page === "library" ? skeleton.columns * 3 : 0

        Card {
            required property int index

            nth: index
            x: skeleton.gutter + (index % skeleton.columns) * (skeleton.cardWidth + skeleton.gap)
            y: 144 + Math.floor(index / skeleton.columns) * (skeleton.cardHeight + 22)
            width: skeleton.cardWidth
            height: skeleton.cardHeight
            visible: y < skeleton.height
        }
    }
    // Discover: the search field beside the title, the kinds under it, filters down
    // the side of a wide window, and the featured cards over a grid.
    readonly property bool discoverWide: width >= 980
    readonly property real discoverX: discoverWide ? gutter + 236 : gutter
    readonly property real discoverWidth: Math.max(240, width - discoverX - gutter)

    Block {
        visible: skeleton.page === "discover"
        x: skeleton.gutter + 136
        y: 22
        width: Math.max(120, skeleton.width - x - skeleton.gutter - 220)
        height: 44
        radius: Theme.radiusLg
    }
    Repeater {
        model: skeleton.page === "discover" ? 5 : 0

        Block {
            required property int index

            x: skeleton.gutter + 8 + index * 112
            y: 88
            width: 92
            height: 20
            radius: Theme.radiusSm
            visible: x + width < skeleton.width - skeleton.gutter
        }
    }
    Repeater {
        model: skeleton.page === "discover" && skeleton.discoverWide ? 9 : 0

        Block {
            required property int index

            x: skeleton.gutter
            y: 172 + index * 28
            width: 120 + (index * 37) % 60
            height: 16
            radius: Theme.radiusSm
            visible: y < skeleton.height
        }
    }
    Repeater {
        model: skeleton.page === "discover" ? 2 : 0

        Panel {
            required property int index

            x: skeleton.discoverX + index * 470
            y: 188
            width: 454
            height: 254
            visible: x < skeleton.width
        }
    }
    Repeater {
        model: skeleton.page === "discover" ? 4 : 0

        Panel {
            required property int index
            readonly property real cell: Math.floor((skeleton.discoverWidth - 12) / 2)

            x: skeleton.discoverX + (index % 2) * (cell + 12)
            y: 519 + Math.floor(index / 2) * 118
            width: cell
            height: 106
            visible: y < skeleton.height
        }
    }

    // Home: the hero, then the row of cards under its heading.
    readonly property real heroHeight: Math.round(Math.max(320, Math.min(500, height * 0.44, (width - gutter * 2) * 0.38)))
    // The shelf's own arithmetic, one card more than fits at the edge.
    readonly property real shelfWidth: Math.floor((width - gutter * 2 - (columns - 1) * gap - 36) / columns)

    Panel {
        visible: skeleton.page === "home"
        x: skeleton.gutter
        y: 24
        width: skeleton.width - skeleton.gutter * 2
        height: skeleton.heroHeight
    }
    Block {
        visible: skeleton.page === "home"
        x: skeleton.gutter
        y: 24 + skeleton.heroHeight + 35
        width: 132
        height: 22
        radius: Theme.radiusSm
    }
    Repeater {
        model: skeleton.page === "home" ? skeleton.columns + 1 : 0

        Card {
            required property int index

            nth: index
            x: skeleton.gutter + index * (skeleton.shelfWidth + skeleton.gap)
            y: 24 + skeleton.heroHeight + 74
            width: skeleton.shelfWidth
            height: Math.round(skeleton.shelfWidth * 9 / 16) + 56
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

    // Friends: the filter, who is playing as a wide picture, the people under it, packs on the right.
    readonly property real friendsBase: Math.round(Math.max(288, Math.min(400, (width - gutter * 2) * 0.36)))
    readonly property real friendsList: Math.min(width - gutter * 2 - friendsBase - 28, 940)
    readonly property real friendsRail: Math.min(600, width - gutter * 2 - friendsList - 28)
    readonly property bool friendsWide: friendsList >= 540
    readonly property real friendsTop: friendsWide && height >= 560 ? 140 + 48 + 212 + 48 : 188

    Block {
        visible: skeleton.page === "friends"
        x: skeleton.gutter + (skeleton.friendsWide ? 120 : 0)
        y: 80
        width: 260
        height: Theme.controlHeight
    }
    Panel {
        visible: skeleton.page === "friends" && skeleton.friendsTop > 200
        x: skeleton.gutter
        y: 192
        width: skeleton.friendsList
        height: 204
    }
    Repeater {
        model: skeleton.page === "friends" ? 8 : 0

        Item {
            required property int index

            x: skeleton.gutter
            y: skeleton.friendsTop + index * 62
            width: skeleton.friendsList
            height: 62
            visible: y < skeleton.height

            Block {
                y: 10
                width: 42
                height: 42
            }
            Block {
                x: 56
                y: 15
                width: 96 + (index * 53) % 70
                height: 13
                radius: Theme.radiusSm
            }
            Block {
                x: 56
                y: 36
                width: 150 + (index * 31) % 90
                height: 11
                radius: Theme.radiusSm
            }
        }
    }
    Repeater {
        model: skeleton.page === "friends" ? 2 : 0

        Panel {
            required property int index

            x: skeleton.gutter + skeleton.friendsList + 28
            y: 188 + index * 134
            width: skeleton.friendsRail
            height: 118
        }
    }

    // Settings: a column of sections and the first rows of one.
    Repeater {
        model: skeleton.page === "settings" ? 7 : 0

        Block {
            required property int index

            x: skeleton.gutter + 8
            y: 138 + index * 34
            width: 196
            height: 26
        }
    }
    Repeater {
        model: skeleton.page === "settings" ? 5 : 0

        Panel {
            required property int index

            x: skeleton.gutter + 256
            y: 88 + index * 96
            width: Math.max(200, skeleton.width - skeleton.gutter * 2 - 256)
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
