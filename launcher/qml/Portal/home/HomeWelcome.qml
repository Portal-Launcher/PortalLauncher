import QtQuick
import Portal

// What Home shows before there is anything to play: what an instance is, the
// two usual ways to get one, and the other ways in underneath.
FocusScope {
    id: welcome

    property int gutter: 28
    // Height of the page, so the art can take a good share of it.
    property real room: 600

    signal requested(string how)

    readonly property real usable: Math.max(240, width - gutter * 2)
    readonly property bool narrow: usable < 700
    readonly property int pad: narrow ? 20 : 32
    readonly property var ways: [
        { key: "browse", title: qsTr("Browse modpacks"), detail: qsTr("Ready-made packs from Modrinth and CurseForge") },
        { key: "import", title: qsTr("Import a file or link"), detail: qsTr("A .mrpack or .zip, a link to one, or a CurseForge share code") },
        { key: "join", title: qsTr("Join a friend's pack"), detail: qsTr("Paste the invite link they sent you") }
    ]

    implicitHeight: tiles.y + tiles.height

    Item {
        id: hero
        x: welcome.gutter
        width: welcome.usable
        height: Math.round(Math.max(300, Math.min(520, welcome.room - 24 - 28 - 20 - (welcome.narrow ? 0 : 144))))

        HoverHandler {
            id: pointer
        }

        // Dark in both looks, like a cover, so the words over it stay white.
        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusLg
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Theme.obsidian }
                GradientStop { position: 1; color: Theme.mix(Theme.obsidian, Theme.accent, 0.14) }
            }
        }

        // Inset by the corner radius, so nothing it draws reaches past the round corners.
        PortalArt {
            readonly property bool follows: pointer.hovered && !Theme.reduceMotion
            readonly property real inset: Theme.radiusLg

            anchors.fill: parent
            anchors.margins: inset
            darkGround: true
            hovered: pointer.hovered
            fill: welcome.narrow ? 0.5 : 0.76
            centerX: welcome.narrow ? width - frameWidth / 2 - 8 : Math.round(width * 0.75)
            centerY: welcome.narrow ? frameHeight / 2 + 8 : Math.round(height / 2)
            aimX: follows ? (pointer.point.position.x / Math.max(1, hero.width) - 0.5) * 2 : 0
            aimY: follows ? (pointer.point.position.y / Math.max(1, hero.height) - 0.5) * 2 : 0
            keepClear: [Qt.rect(words.x - inset, words.y - inset, words.width, words.height)]
        }

        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusLg
            color: "transparent"
            border.width: 1
            border.color: Theme.onArtRim
        }

        Column {
            id: words
            x: welcome.pad
            anchors.bottom: parent.bottom
            anchors.bottomMargin: welcome.pad
            width: Math.min(parent.width - welcome.pad * 2, 560)
            spacing: 0

            Label {
                width: parent.width
                text: qsTr("Welcome to Portal")
                role: "hero"
                font.pixelSize: welcome.narrow ? 40 : 56
                lineHeight: 0.9
                color: Theme.onArt
                wrapMode: Text.WordWrap
                maximumLineCount: 2
            }
            Item { width: 1; height: 10 }
            Label {
                width: Math.min(parent.width, 470)
                text: qsTr("An instance is one copy of Minecraft with its own version, mods and worlds.")
                color: Theme.onArtMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.4
            }
            Item { width: 1; height: 22 }
            Flow {
                width: welcome.usable - welcome.pad * 2
                spacing: 10

                Button {
                    objectName: "homeCreate"
                    variant: "primary"
                    size: "lg"
                    height: 48
                    iconName: "plus"
                    text: qsTr("Create an instance")
                    focus: true
                    onClicked: welcome.requested("create")
                    Keys.onReturnPressed: clicked()
                    Keys.onEnterPressed: clicked()
                    Accessible.onPressAction: clicked()
                }
                HomeArtButton {
                    objectName: "homeBringIn"
                    iconName: "arrow-right-left"
                    text: qsTr("Import from another launcher")
                    tip: qsTr("Prism, MultiMC, CurseForge, Modrinth App and others")
                    onClicked: welcome.requested("launchers")
                }
            }
        }
    }

    // The less usual ways, as one list under the picture rather than three cards that would
    // weigh as much as the two buttons in it.
    WayList {
        id: tiles
        x: welcome.gutter
        y: hero.height + 20
        width: welcome.usable
        namePrefix: "homeWay-"
        ways: welcome.ways
        onPicked: key => welcome.requested(key)
    }
}
