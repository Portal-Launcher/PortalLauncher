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
        { how: "browse", icon: "compass", title: qsTr("Browse modpacks"), detail: qsTr("Pick a ready-made pack from Modrinth or CurseForge.") },
        { how: "import", icon: "download", title: qsTr("Import a file or link"), detail: qsTr("Open a pack file, or paste a link or share code.") },
        { how: "join", icon: "users", title: qsTr("Join a friend's pack"), detail: qsTr("Play the same mods as your friends, kept in step for you.") }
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

        HomeArt {
            anchors.fill: parent
            source: "welcome.png"
            scrim: 0.72
            side: 0.2
            focusY: 0.6

            readonly property bool follows: pointer.hovered && !Theme.reduceMotion
            panX: follows ? (pointer.point.position.x / Math.max(1, hero.width) - 0.5) * 2 : 0
            panY: follows ? (pointer.point.position.y / Math.max(1, hero.height) - 0.5) * 2 : 0

            Behavior on panX {
                enabled: !Theme.reduceMotion
                SmoothedAnimation { velocity: -1; duration: Theme.follow }
            }
            Behavior on panY {
                enabled: !Theme.reduceMotion
                SmoothedAnimation { velocity: -1; duration: Theme.follow }
            }
        }

        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusLg
            color: "transparent"
            border.width: 1
            border.color: Theme.onArtRim
        }

        Column {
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
                text: qsTr("An instance is one copy of Minecraft with its own version, mods and worlds. Make your first one, or bring over what you already play.")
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
                    text: qsTr("Bring in from another launcher")
                    tip: qsTr("Prism, MultiMC, CurseForge, Modrinth App and others")
                    onClicked: welcome.requested("launchers")
                }
            }
        }
    }

    Flow {
        id: tiles
        x: welcome.gutter
        y: hero.height + 20
        width: welcome.usable
        spacing: 16

        Repeater {
            model: welcome.ways

            Item {
                id: tile

                required property var modelData
                readonly property bool hot: tileHover.hovered || activeFocus

                width: welcome.narrow ? tiles.width : Math.floor((tiles.width - 32) / 3)
                height: welcome.narrow ? 68 : 124
                activeFocusOnTab: true

                Accessible.role: Accessible.Button
                Accessible.name: modelData.title
                Accessible.description: modelData.detail
                Accessible.onPressAction: welcome.requested(modelData.how)

                Keys.onReturnPressed: welcome.requested(modelData.how)
                Keys.onEnterPressed: welcome.requested(modelData.how)
                Keys.onSpacePressed: welcome.requested(modelData.how)

                HoverHandler {
                    id: tileHover
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    id: tileTap
                    onTapped: welcome.requested(tile.modelData.how)
                }

                Panel {
                    anchors.fill: parent
                    interactive: true
                    hovered: tile.hot
                    scale: tileTap.pressed ? Theme.pressScaleLarge : 1

                    FocusRing {
                        visible: tile.activeFocus
                        ringRadius: Theme.radiusLg
                    }
                }

                Icon {
                    id: tileIcon
                    x: 18
                    y: welcome.narrow ? Math.round((parent.height - height) / 2) : 18
                    name: tile.modelData.icon
                    size: 20
                    color: Theme.textMuted
                }
                Label {
                    x: welcome.narrow ? 54 : 18
                    y: welcome.narrow ? 14 : 50
                    width: parent.width - x - 40
                    text: tile.modelData.title
                    role: "title"
                }
                Label {
                    x: welcome.narrow ? 54 : 18
                    y: welcome.narrow ? 36 : 73
                    width: parent.width - x - (welcome.narrow ? 40 : 18)
                    text: tile.modelData.detail
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: welcome.narrow ? Text.NoWrap : Text.WordWrap
                    maximumLineCount: welcome.narrow ? 1 : 2
                    lineHeight: 1.25
                }
                Icon {
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    y: welcome.narrow ? Math.round((parent.height - height) / 2) : 20
                    name: "arrow-right"
                    size: 16
                    color: tile.hot ? Theme.text : Theme.textDim
                }
            }
        }
    }
}
