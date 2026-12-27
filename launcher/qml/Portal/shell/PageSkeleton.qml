import QtQuick
import Portal
import "../settings/SettingsLayout.js" as SettingsLayout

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

    // The page title most pages start with. Home starts with its hero instead, the Wardrobe with its stage.
    Block {
        visible: skeleton.page !== "instance" && skeleton.page !== "home" && skeleton.page !== "wardrobe"
        x: skeleton.gutter
        y: 29
        width: skeleton.page === "library" ? 98 : 124
        height: 30
        radius: Theme.radiusSm
    }

    // The tabs under the title, on their line.
    Repeater {
        model: skeleton.page === "library" ? 4 : skeleton.page === "stats" ? 3 : 0

        Block {
            required property int index
            x: skeleton.gutter + index * (skeleton.page === "stats" ? 108 : 92)
            y: skeleton.page === "stats" ? 97 : 87
            width: skeleton.page === "stats" ? 76 : 60
            height: 13
            radius: Theme.radiusSm
        }
    }
    Rectangle {
        visible: skeleton.page === "library" || skeleton.page === "stats"
        x: skeleton.gutter
        y: skeleton.page === "stats" ? 123 : 113
        width: skeleton.width - skeleton.gutter * 2
        height: 1
        color: Theme.line
    }

    // Statistics: the picture it opens on, and the three figures under it.
    Panel {
        visible: skeleton.page === "stats"
        x: skeleton.gutter
        y: 146
        width: skeleton.width - skeleton.gutter * 2
        height: width >= 720 ? 280 : 220
    }
    Repeater {
        model: skeleton.page === "stats" && skeleton.width >= 616 ? 3 : 0

        Panel {
            required property int index
            readonly property real cell: (skeleton.width - skeleton.gutter * 2 - 36) / 3
            x: skeleton.gutter + index * (cell + 18)
            y: 146 + (skeleton.width - skeleton.gutter * 2 >= 720 ? 280 : 220) + 18
            width: cell
            height: 132
        }
    }

    // Library: the field and the button beside the title, and cards under the tabs.
    Block {
        visible: skeleton.page === "library"
        x: skeleton.width - skeleton.gutter - 160 - 10 - width
        y: 25
        width: Math.max(150, Math.min(320, Math.round(skeleton.width * 0.26)))
        height: Theme.controlHeight
    }
    Block {
        visible: skeleton.page === "library"
        x: skeleton.width - skeleton.gutter - 160
        y: 25
        width: 160
        height: Theme.controlHeight
    }
    Repeater {
        model: skeleton.page === "library" ? skeleton.columns * 3 : 0

        Card {
            required property int index

            nth: index
            x: skeleton.gutter + (index % skeleton.columns) * (skeleton.cardWidth + skeleton.gap)
            y: 134 + Math.floor(index / skeleton.columns) * (skeleton.cardHeight + 22)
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

    // Home: the hero with its two panels, then the row of cards under its heading.
    // The page's own arithmetic (HomePage.qml): the panels stand beside the hero, side by side under it, or one under the other.
    readonly property real homeUsable: width - gutter * 2
    readonly property bool homeBeside: homeUsable >= 1100
    readonly property bool homePaired: !homeBeside && homeUsable >= 620
    readonly property real homeSide: homeBeside ? Math.round(Math.max(340, Math.min(400, homeUsable * 0.28))) : homePaired ? Math.floor((homeUsable - gap) / 2) : homeUsable
    readonly property real heroHeight: Math.round(homeBeside ? Math.max(408, Math.min(560, height - 24 - 166 - Math.round(shelfWidth * 9 / 16))) : Math.max(320, Math.min(460, height * 0.44)))
    readonly property real homePanel: homeBeside ? Math.floor((heroHeight - gap) / 2) : 196
    readonly property real homeTop: 24 + heroHeight + (homeBeside ? 0 : gap + homePanel + (homePaired ? 0 : gap + homePanel))
    // The shelf's own arithmetic, one card more than fits at the edge.
    readonly property real shelfWidth: Math.floor((width - gutter * 2 - (columns - 1) * gap - 36) / columns)

    Panel {
        visible: skeleton.page === "home"
        x: skeleton.gutter
        y: 24
        width: skeleton.homeUsable - (skeleton.homeBeside ? skeleton.gap + skeleton.homeSide : 0)
        height: skeleton.heroHeight
    }
    Repeater {
        model: skeleton.page === "home" ? 2 : 0

        Panel {
            required property int index
            x: skeleton.homeBeside ? skeleton.width - skeleton.gutter - width : skeleton.gutter + (skeleton.homePaired ? index * (width + skeleton.gap) : 0)
            y: 24 + (skeleton.homeBeside ? 0 : skeleton.heroHeight + skeleton.gap) + (skeleton.homePaired ? 0 : index * (height + skeleton.gap))
            width: skeleton.homeSide
            height: skeleton.homePanel
        }
    }
    Block {
        visible: skeleton.page === "home"
        x: skeleton.gutter
        y: skeleton.homeTop + 35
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
            y: skeleton.homeTop + 74
            width: skeleton.shelfWidth
            height: Math.round(skeleton.shelfWidth * 9 / 16) + 56
            visible: y < skeleton.height
        }
    }

    // Wardrobe: the stage on the left, the skin's name and choices beside it, and the shelf under them.
    readonly property bool tight: height < 660
    readonly property int stageGutter: tight ? 18 : gutter
    readonly property real sideWidth: Math.round(Math.max(316, Math.min(640, (width - stageGutter * 2 - (tight ? 20 : 32)) * 0.43)))
    readonly property real sideX: width - stageGutter - sideWidth
    readonly property int shelfColumns: Math.max(1, Math.floor((sideWidth + 12) / 140))
    readonly property real skinWidth: Math.floor((sideWidth - (shelfColumns - 1) * 12) / shelfColumns)
    readonly property real skinHeight: Math.round(skinWidth * 1.26) + 50

    Panel {
        visible: skeleton.page === "wardrobe"
        x: skeleton.stageGutter
        y: skeleton.stageGutter
        width: skeleton.sideX - x - (skeleton.tight ? 20 : 32)
        height: skeleton.height - skeleton.stageGutter * 2
    }
    Block {
        visible: skeleton.page === "wardrobe"
        x: skeleton.sideX
        y: skeleton.stageGutter + (skeleton.tight ? 3 : 7)
        width: skeleton.sideWidth * 0.56
        height: skeleton.tight ? 26 : 34
        radius: Theme.radiusSm
    }
    Repeater {
        model: skeleton.page === "wardrobe" ? 3 : 0

        Block {
            required property int index

            x: skeleton.sideX
            y: skeleton.stageGutter + (skeleton.tight ? 78 : 110) + index * 44
            width: 190 + (index * 67) % 100
            height: 14
            radius: Theme.radiusSm
        }
    }
    Block {
        visible: skeleton.page === "wardrobe"
        x: skeleton.sideX
        y: skeleton.stageGutter + (skeleton.tight ? 208 : 245)
        width: skeleton.sideWidth
        height: 44
    }
    Repeater {
        model: skeleton.page === "wardrobe" ? skeleton.shelfColumns * 3 : 0

        Panel {
            required property int index

            x: skeleton.sideX + (index % skeleton.shelfColumns) * (skeleton.skinWidth + 12)
            y: skeleton.stageGutter + (skeleton.tight ? 316 : 367) + Math.floor(index / skeleton.shelfColumns) * (skeleton.skinHeight + 12)
            width: skeleton.skinWidth
            height: skeleton.skinHeight
            visible: y < skeleton.height
        }
    }

    // Friends: the list with the search over it, and the picked one in their picture.
    readonly property bool friendsSnug: width - gutter * 2 < 860
    readonly property real friendsList: friendsSnug ? Math.max(248, Math.min(284, (width - gutter * 2) * 0.36)) : 324
    readonly property real friendsSide: gutter + friendsList + (friendsSnug ? 18 : 24)

    Block {
        visible: skeleton.page === "friends"
        x: skeleton.gutter
        y: 72
        width: skeleton.friendsList
        height: Theme.controlHeight
    }
    Panel {
        visible: skeleton.page === "friends"
        x: skeleton.friendsSide
        y: 24
        width: Math.min(1500, skeleton.width - skeleton.gutter - x)
        height: Math.round(Math.max(290, Math.min(460, Math.min(skeleton.height * 0.5, width * 0.56))))
    }
    Repeater {
        model: skeleton.page === "friends" ? 10 : 0

        Item {
            required property int index

            x: skeleton.gutter
            y: 156 + index * 50
            width: skeleton.friendsList
            height: 50
            visible: y < skeleton.height

            Block {
                y: 6
                width: 38
                height: 38
            }
            Block {
                x: 49
                y: 11
                width: 86 + (index * 53) % 70
                height: 11
                radius: Theme.radiusSm
            }
            Block {
                x: 49
                y: 30
                width: 110 + (index * 31) % 80
                height: 9
                radius: Theme.radiusSm
            }
        }
    }

    // Settings: the search field, the sections under it, and the section that opens.
    Block {
        visible: skeleton.page === "settings"
        x: SettingsLayout.gutter
        y: 86
        width: SettingsLayout.railWidth(skeleton.width)
        height: Theme.controlHeight
    }
    // Four groups of three or four, as the list has them.
    readonly property var railRows: SettingsLayout.railRows(height - 136 - (height >= 640 ? 150 : 112), 13, 3)
    Repeater {
        model: skeleton.page === "settings" ? 13 : 0

        Block {
            required property int index

            x: SettingsLayout.gutter + 35
            y: 136 + index * skeleton.railRows.height + [4, 7, 10].filter(first => index >= first).length * skeleton.railRows.gap + (skeleton.railRows.height - height) / 2
            width: 70 + (index * 29) % 60
            height: 12
            radius: Theme.radiusSm
            visible: y < skeleton.height
        }
    }
    Rectangle {
        visible: skeleton.page === "settings"
        x: SettingsLayout.columnX(skeleton.width)
        y: 96
        width: SettingsLayout.columnWidth(skeleton.width)
        height: Math.max(0, skeleton.height - y - skeleton.gutter)
        radius: Theme.radius
        color: Theme.surface
    }

    // Instance: the banner across the top with the name on it, the tabs, then the overview's two columns.
    readonly property real bannerHeight: height < 620 ? 148 : height < 760 ? 232 : 300
    readonly property bool twoColumns: width - gutter * 2 >= 780
    readonly property real mainWidth: twoColumns ? Math.round((width - gutter * 2 - 48) * 0.62) : width - gutter * 2

    Rectangle {
        visible: skeleton.page === "instance"
        width: skeleton.width
        height: skeleton.bannerHeight
        color: Theme.surface

        Block {
            x: skeleton.gutter
            y: parent.height - 84
            width: Math.min(420, parent.width * 0.4)
            height: 36
            radius: Theme.radiusSm
        }
        Block {
            x: skeleton.gutter
            y: parent.height - 38
            width: 210
            height: 12
            radius: Theme.radiusSm
        }
    }
    Repeater {
        model: skeleton.page === "instance" ? 6 : 0

        Block {
            required property int index

            x: skeleton.gutter + index * 92
            y: skeleton.bannerHeight + 16
            width: 60
            height: 13
            radius: Theme.radiusSm
            visible: x + width < skeleton.width - skeleton.gutter
        }
    }
    Block {
        visible: skeleton.page === "instance"
        x: skeleton.gutter
        y: skeleton.bannerHeight + 148
        width: 84
        height: 20
        radius: Theme.radiusSm
    }
    Block {
        visible: skeleton.page === "instance"
        x: skeleton.gutter
        y: skeleton.bannerHeight + 192
        width: 88
        height: 88
        radius: 14
    }
    Block {
        visible: skeleton.page === "instance"
        x: skeleton.gutter + 108
        y: skeleton.bannerHeight + 216
        width: Math.min(220, skeleton.mainWidth - 140)
        height: 16
        radius: Theme.radiusSm
    }
    Repeater {
        model: skeleton.page === "instance" && skeleton.twoColumns ? 5 : 0

        Block {
            required property int index

            x: skeleton.gutter + skeleton.mainWidth + 48
            y: skeleton.bannerHeight + 72 + index * 46
            width: 150 + (index * 59) % 110
            height: 13
            radius: Theme.radiusSm
        }
    }
}
