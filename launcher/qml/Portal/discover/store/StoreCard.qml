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
    // Also asked before any card exists, so the row knows its height from the start.
    implicitHeight: artHeight + 78 + (lines - 2) * 18

    // On a scene of ours nothing says whose it is, so the icon stands beside the name.
    readonly property bool marked: picture.own && hit !== null && (hit.icon || "") !== ""
    readonly property real inset: marked ? 46 : 0

    actionItem: action
    flightTitle: title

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
    // Who loved it or plays it, when it is here because of them.
    Row {
        id: faces
        x: card.inset
        y: card.artHeight + 33
        spacing: -7

        Repeater {
            model: card.people.slice(0, 3)

            FriendAvatar {
                required property var modelData

                size: 22
                name: modelData.name
                minecraftUuid: modelData.id
                bust: true
            }
        }
    }
    Label {
        readonly property real beside: card.people.length > 0 ? faces.width + 8 : 0

        x: card.inset + beside
        y: card.artHeight + 33 + (beside > 0 && lineCount < 2 ? 2 : 0)
        width: parent.width - x
        text: card.why !== "" ? card.why : card.hit ? card.hit.summary : ""
        role: "small"
        color: card.noted && card.why !== "" ? Theme.text : Theme.textMuted
        wrapMode: Text.WordWrap
        maximumLineCount: card.noted && card.why !== "" ? card.lines : Math.min(2, card.lines)
        lineHeight: 1.15
    }
    FocusRing {
        visible: card.activeFocus
        anchors.fill: picture
        ringRadius: Theme.radiusLg
    }
}
