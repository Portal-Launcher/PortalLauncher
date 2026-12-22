import QtQuick
import Portal
import Portal.Backend
import ".."
import "../DiscoverUtil.js" as Util

// A project in a row: its picture, and its name and the reason it is here in plain type below.
StoreItem {
    id: card

    readonly property real artHeight: Math.round(width * 9 / 16)
    // Also asked before any card exists, so the row knows its height from the start.
    implicitHeight: artHeight + 78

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
    Label {
        id: title
        y: card.artHeight + 11
        width: parent.width
        text: card.hit ? card.hit.title : ""
        role: "title"
    }
    Label {
        y: card.artHeight + 33
        width: parent.width
        text: card.why !== "" ? card.why : card.hit ? card.hit.summary : ""
        role: "small"
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        maximumLineCount: 2
        lineHeight: 1.15
    }
    FocusRing {
        visible: card.activeFocus
        anchors.fill: picture
        ringRadius: Theme.radiusLg
    }
}
