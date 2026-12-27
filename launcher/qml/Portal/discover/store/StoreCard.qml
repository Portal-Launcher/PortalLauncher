import QtQuick
import Portal
import Portal.Backend
import "../../friends"
import ".."
import "../DiscoverUtil.js" as Util

// A project in a row: its picture, and its name and the reason it is here in plain type below.
StoreItem {
    id: card

    // `why` is what a curator wrote about it: their own words are read, a site's summary is glanced at.
    property bool noted: false
    property int lines: 2
    // Said beside the name where different kinds stand side by side.
    property string kind: ""
    readonly property var kinds: ({ modpack: qsTr("Modpack"), mod: qsTr("Mod"), shader: qsTr("Shader"), resourcepack: qsTr("Resource pack"), datapack: qsTr("Data pack") })
    readonly property var people: entry && entry.people ? entry.people : []
    readonly property real artHeight: Math.round(width * 9 / 16)
    // What it is, in the site's words, and under it the reason it stands here. A curator's note says both.
    readonly property bool written: noted && why !== ""
    readonly property string about: written ? why : hit ? hit.summary : ""
    readonly property string reason: noted || about === "" && why === "" ? "" : why
    // Also asked before any card exists, so the row knows its height from the start.
    implicitHeight: artHeight + (noted ? 78 + (lines - 2) * 18 : 96)

    // On a scene of ours nothing says whose it is, so the icon stands beside the name.
    readonly property bool marked: picture.own && hit !== null && (hit.icon || "") !== ""
    readonly property real inset: marked ? 46 : 0

    actionItem: action
    flightTitle: title
    scale: down ? Theme.pressScaleLarge : 1
    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    StoreArt {
        id: picture
        width: parent.width
        height: card.artHeight
        hit: card.hit
        hot: card.hot
        decodeSize: Qt.size(768, 432)
    }
    Rectangle {
        anchors.fill: picture
        radius: Theme.radiusLg
        color: "transparent"
        border.width: 1
        border.color: card.hot ? Theme.lineStrong : Theme.line
    }
    Item {
        anchors.fill: picture

        StoreTag {
            hit: card.hit
            card: card.state_
            hot: card.hot
            inset: 10
            anywhere: card.noted
        }
        StoreAction {
            id: action
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 10
            visible: card.hot || busy || card.state_.kind === "failed"
            card: card.state_
            hot: card.hot
            size: "sm"
            onActed: card.act()
        }
    }
    Loader {
        active: card.marked
        y: card.artHeight + 13
        sourceComponent: DiscoverIcon {
            size: 36
            source: card.hit.icon
            name: card.hit.title
        }
    }
    Label {
        id: title
        x: card.inset
        y: card.artHeight + 11
        width: Math.min(implicitWidth, parent.width - x - (sort.visible ? sort.width + 8 : 0))
        text: card.hit ? card.hit.title : ""
        role: "title"
    }
    Label {
        id: sort
        visible: text !== ""
        anchors.left: title.right
        anchors.leftMargin: 8
        anchors.baseline: title.baseline
        text: card.kinds[card.kind] || ""
        role: "small"
        color: Theme.textMuted
    }
    Column {
        x: card.inset
        y: card.artHeight + 33
        width: parent.width - x
        spacing: 3

        Label {
            visible: text !== ""
            width: parent.width
            text: card.about
            role: "small"
            color: card.written ? Theme.text : Theme.textMuted
            wrapMode: Text.WordWrap
            maximumLineCount: card.written ? card.lines : Math.min(2, card.lines)
            lineHeight: 1.15
        }
        Row {
            visible: card.reason !== ""
            width: parent.width
            spacing: 8

            // Who loved it or plays it, when it is here because of them.
            Row {
                id: faces
                visible: card.people.length > 0
                spacing: -7

                Repeater {
                    model: card.people.slice(0, 3)

                    FriendAvatar {
                        required property var modelData

                        size: 20
                        name: modelData.name
                        minecraftUuid: modelData.id
                        bust: true
                    }
                }
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - (faces.visible ? faces.width + 8 : 0)
                text: card.reason
                role: "small"
                color: Theme.text
            }
        }
    }
    FocusRing {
        visible: card.activeFocus
        anchors.fill: picture
        ringRadius: Theme.radiusLg
    }
}
