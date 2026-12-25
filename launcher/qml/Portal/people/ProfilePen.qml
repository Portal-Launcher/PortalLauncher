import QtQuick
import Portal

// Lies over a line of your own profile. Point at it and it says that it can be changed; a click goes to writing it.
Item {
    id: pen

    property string what               // read out: what a click changes
    signal pressed()

    anchors.fill: parent
    anchors.margins: -6
    anchors.topMargin: -2
    anchors.bottomMargin: -4

    Accessible.role: Accessible.Button
    Accessible.name: what
    Accessible.onPressAction: pressed()

    Rectangle {
        anchors.fill: parent
        visible: over.hovered
        radius: Theme.radius
        color: Theme.onArtWash
        border.width: 1
        border.color: Theme.onArtLine
    }
    Rectangle {
        visible: over.hovered
        x: Math.min(pen.width - 12, pen.width)
        y: -10
        width: 24
        height: 24
        radius: Theme.radiusSm
        color: Theme.obsidian
        border.width: 1
        border.color: Theme.onArtLineStrong
        Icon { anchors.centerIn: parent; name: "pencil"; size: 13; color: Theme.onArt }
    }
    HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: pen.pressed() }
}
