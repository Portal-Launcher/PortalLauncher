import QtQuick
import Portal
import Portal.Backend
import Portal.Skin

// The page before there is a first friend: what friends are good for here, with you standing in the picture, and the
// way to add one.
Column {
    id: begin

    property int leadHeight: 400
    property bool portal: false

    signal addRequested()
    signal linkRequested()

    spacing: 16

    Item {
        width: parent.width
        height: begin.leadHeight

        Cover {
            anchors.fill: parent
            radius: Theme.radiusLg
            placeholder: Theme.obsidian
            source: Scenes.picture(Scenes.names.indexOf("meadow-noon"))
            decodeSize: Qt.size(1600, 900)
        }
        Rectangle {
            id: shade
            readonly property real reach: Math.min(0.7, (28 + words.width) / Math.max(1, width))
            anchors.fill: parent
            radius: Theme.radiusLg
            border.width: 1
            border.color: Theme.onArtRim
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, 0.86) }
                GradientStop { position: shade.reach * 0.8; color: Theme.alpha(Theme.obsidian, 0.62) }
                GradientStop { position: Math.min(1, shade.reach + 0.2); color: Theme.alpha(Theme.obsidian, 0) }
            }
        }
        SkinView {
            readonly property real tall: Math.round(begin.leadHeight * 0.82)
            visible: Wardrobe.current.file.toString().length > 0
            width: Math.round(tall * 0.86)
            height: tall
            x: Math.round(parent.width - tall * 0.44 - width / 2)
            y: parent.height - height - Math.round(parent.height * 0.02)
            source: Wardrobe.current.file
            slim: Wardrobe.current.slim === true
            pose: "idle"
            interactive: false
            turntable: false
            lookEnabled: false
            restAfter: 2500
            paused: Theme.reduceMotion || !begin.visible || !Window.active
            floor: false
            shadow: true
            yaw: -20
            pitch: 4
            homeYaw: -20
            homePitch: 4
            fadeDuration: Theme.reduceMotion ? 0 : 260
        }
        Column {
            id: words
            x: 28
            y: parent.height - 26 - height
            width: Math.min(430, parent.width * 0.56)
            spacing: 6

            Label {
                width: parent.width
                text: qsTr("Play with friends")
                role: "display"
                font.pixelSize: begin.leadHeight < 360 ? 32 : 42
                color: Theme.onArt
                wrapMode: Text.WordWrap
                maximumLineCount: 2
            }
            Label {
                width: parent.width
                text: begin.portal ? qsTr("Add someone by their Minecraft name. If they don't use Portal yet, your request waits for them.")
                                   : qsTr("Add someone by their Modrinth username. You will see when they are online and what they are playing.")
                color: Theme.onArtMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.3
            }
            Item {
                width: 1
                height: 8
            }
            Flow {
                width: parent.width
                spacing: 8

                Button {
                    objectName: "beginAdd"
                    variant: "primary"
                    size: "lg"
                    iconName: "user-plus"
                    text: qsTr("Add friend")
                    onClicked: begin.addRequested()
                }
                Button {
                    objectName: "beginLink"
                    visible: begin.portal
                    size: "lg"
                    onArt: true
                    iconName: "link"
                    text: qsTr("Copy link to your profile")
                    onClicked: begin.linkRequested()
                }
            }
        }
    }

    Grid {
        id: reasons
        readonly property var all: begin.portal ? [
            { icon: "play", title: qsTr("Join their world"), detail: qsTr("One click, no server needed.") },
            { icon: "package", title: qsTr("Play the same pack"), detail: qsTr("When you change something, they get the update.") },
            { icon: "user-round", title: qsTr("See their profile"), detail: qsTr("Their skins, favorite packs and statistics.") }
        ] : []
        visible: all.length > 0
        width: parent.width
        columns: width >= 560 ? 3 : 1
        columnSpacing: 28
        rowSpacing: 14

        Repeater {
            model: reasons.all

            Item {
                id: reason
                required property var modelData
                width: Math.floor((reasons.width - (reasons.columns - 1) * reasons.columnSpacing) / reasons.columns)
                height: text.height

                Icon {
                    y: 1
                    name: reason.modelData.icon
                    size: 18
                    color: Theme.accentText
                }
                Column {
                    id: text
                    x: 30
                    width: parent.width - x
                    spacing: 3
                    Label {
                        width: parent.width
                        text: reason.modelData.title
                        role: "title"
                        wrapMode: Text.WordWrap
                    }
                    Label {
                        width: parent.width
                        text: reason.modelData.detail
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        lineHeight: 1.3
                    }
                }
            }
        }
    }
}
