import QtQuick
import Portal
import "../Format.js" as Format

// A picture from the game you play, with where and when it was taken. It opens the pack's screenshots, and
// says so: a world to go into looks much the same.
Item {
    id: tile

    property var shot: null
    property string place: ""
    readonly property bool hot: hover.hovered || activeFocus

    signal opened()

    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Screenshot")
    Accessible.description: where.text
    Accessible.onPressAction: tile.opened()
    Keys.onReturnPressed: tile.opened()
    Keys.onEnterPressed: tile.opened()
    Keys.onSpacePressed: tile.opened()

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        onTapped: tile.opened()
    }

    Cover {
        anchors.fill: parent
        source: tile.shot ? tile.shot.thumbnail : ""
        radius: Theme.radiusLg
        decodeSize: Qt.size(960, 540)
        zoom: tile.hot ? Theme.artZoom : 1

        Behavior on zoom {
            NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }
    // Dark only along the foot, where the words are. Nearly solid there: a picture of a game has words of its own.
    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        gradient: Gradient {
            GradientStop { position: Math.max(0, 1 - 130 / Math.max(1, tile.height)); color: Theme.alpha(Theme.obsidian, 0) }
            GradientStop { position: Math.max(0.02, 1 - 62 / Math.max(1, tile.height)); color: Theme.alpha(Theme.obsidian, 0.92) }
            GradientStop { position: 1; color: Theme.alpha(Theme.obsidian, 0.97) }
        }
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: "transparent"
        border.width: 1
        border.color: tile.hot ? Theme.onArtLineStrong : Theme.onArtRim
    }

    Label {
        x: 16
        width: parent.width - 32
        anchors.bottom: where.top
        anchors.bottomMargin: 2
        text: qsTr("Screenshot")
        role: "strong"
        color: Theme.onArt
    }
    Label {
        id: where
        x: 16
        width: parent.width - 32
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 14
        text: !tile.shot ? "" : tile.place.length > 0 ? qsTr("%1, %2").arg(tile.place).arg(Format.agoInside(tile.shot.taken)) : Format.ago(tile.shot.taken)
        role: "small"
        color: Theme.onArtMuted
    }
    FocusRing {
        visible: tile.activeFocus
        ringRadius: Theme.radiusLg
    }
}
