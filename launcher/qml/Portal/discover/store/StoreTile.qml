import QtQuick
import Portal
import Portal.Backend
import "../DiscoverUtil.js" as Util

// A project as a picture with its words on it, for the week's highlights: large, or one of
// the small ones beside it.
StoreItem {
    id: tile

    property bool large: false
    // On a scene of ours nothing says whose it is, so the icon stands beside the name.
    readonly property bool marked: picture.own && hit !== null && (hit.icon || "") !== ""

    actionItem: action
    flightTitle: title
    scale: down ? Theme.pressScaleLarge : 1
    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    StoreArt {
        id: picture
        anchors.fill: parent
        hit: tile.hit
        hot: tile.hot
        full: tile.large
        scrim: 0.95
        scrimFrom: tile.large ? 0.32 : 0.16
        wordsTop: title.y
        decodeSize: tile.large ? Qt.size(1280, 720) : Qt.size(768, 432)
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: "transparent"
        border.width: 1
        border.color: tile.hot ? Theme.onArtLine : Theme.onArtRim
    }
    StoreTag {
        hit: tile.hit
        card: tile.state_
        hot: tile.hot
    }

    Loader {
        active: tile.marked
        x: tile.large ? 22 : 16
        anchors.verticalCenter: title.verticalCenter
        sourceComponent: DiscoverIcon {
            size: tile.large ? 48 : 32
            source: tile.hit.icon
            name: tile.hit.title
        }
    }
    Label {
        id: title
        readonly property real side: tile.large ? 22 : 16

        x: side + (tile.marked ? (tile.large ? 62 : 42) : 0)
        width: parent.width - x - side
        anchors.bottom: words.top
        anchors.bottomMargin: tile.large ? 8 : 4
        text: tile.hit ? tile.hit.title : ""
        role: "display"
        font.pixelSize: tile.large ? 38 : 22
        color: Theme.onArt
        wrapMode: Text.WordWrap
        maximumLineCount: 2
        lineHeightMode: Text.FixedHeight
        lineHeight: Math.round(font.pixelSize * 1.14)
    }
    Label {
        id: words
        x: tile.large ? 22 : 16
        width: Math.min(560, parent.width - x * 2)
        anchors.bottom: foot.top
        anchors.bottomMargin: tile.large ? 14 : 6
        text: tile.hit ? tile.hit.summary : ""
        role: tile.large ? "body" : "small"
        color: Theme.onArtMuted
        wrapMode: Text.WordWrap
        maximumLineCount: tile.large ? 2 : 1
        lineHeight: 1.25
    }
    Item {
        id: foot
        x: tile.large ? 22 : 16
        width: parent.width - x * 2
        height: tile.large ? 40 : 28
        anchors.bottom: parent.bottom
        anchors.bottomMargin: tile.large ? 20 : 12

        StoreLine {
            id: days
            anchors.verticalCenter: parent.verticalCenter
            height: tile.large ? 34 : 22
            barWidth: tile.large ? 7 : 4
            days: tile.entry && tile.entry.line ? tile.entry.line : []
            ink: Theme.accentText
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            x: days.visible ? days.width + 12 : 0
            width: Math.max(0, parent.width - x - (action.visible ? action.width + 12 : 0))
            // The heading over them has said what it is compared with.
            text: tile.entry && tile.entry.short ? tile.entry.short : tile.why
            role: tile.large ? "strong" : "small"
            color: Theme.onArt
            wrapMode: Text.WordWrap
            maximumLineCount: 2
        }
        StoreAction {
            id: action
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            visible: tile.large || tile.hot || busy || tile.state_.kind === "failed"
            card: tile.state_
            hot: tile.hot
            size: tile.large ? "md" : "sm"
            onActed: tile.act()
        }
    }
    FocusRing {
        visible: tile.activeFocus
        ringRadius: Theme.radiusLg
    }
}
