import QtQuick
import Portal
import Portal.Backend
import ".."

// The small plates at the top of a picture. What you already have of it is always said, on the right.
// The star is there once it is given, and comes up with the site's name when you are on the card:
// a mark on every picture would be the loudest thing on the page and say the least.
Item {
    id: tag

    required property var hit
    required property var card
    property bool hot: false
    property real inset: 12
    // False where the page has its own place for the star and the site.
    property bool starred: true
    // Something for an instance is marked when any instance has it, not only the one Discover was opened for.
    property bool anywhere: false
    readonly property bool held: anywhere && card.kind === "pick" && card.ownedCount > 0

    anchors.fill: parent

    // The star keeps its place when the site comes up beside it.
    Rectangle {
        id: kept
        visible: tag.starred && (star.on || tag.hot)
        x: tag.inset
        y: tag.inset
        width: 24
        height: 24
        radius: Theme.radiusSm
        color: Theme.artTag

        FavoriteStar {
            id: star
            anchors.centerIn: parent
            width: 24
            height: 24
            glyphSize: 14
            onArt: true
            // Seen only on what is pointed at or has the keyboard, where Ctrl+D does the same.
            focusPolicy: Qt.NoFocus
            hit: tag.hit
        }
    }
    Rectangle {
        visible: tag.starred && tag.hot
        x: kept.x + kept.width + 6
        y: tag.inset
        width: origin.width + 14
        height: 24
        radius: Theme.radiusSm
        color: Theme.artTag

        DiscoverSourceMark {
            id: origin
            anchors.centerIn: parent
            source: tag.hit ? tag.hit.source : ""
            alsoOn: tag.hit ? tag.hit.alsoOn : ""
            size: 13
            labelled: true
            labelColor: Theme.onArt
        }
    }
    Rectangle {
        visible: tag.card.kind === "installed" || tag.card.kind === "update" || tag.held
        anchors.right: parent.right
        anchors.rightMargin: tag.inset
        y: tag.inset
        width: owned.implicitWidth + 16
        height: 24
        radius: Theme.radiusSm
        color: Theme.artTag

        Label {
            id: owned
            anchors.centerIn: parent
            text: tag.card.kind === "update" ? qsTr("Update waiting") : tag.card.pack ? qsTr("In your library") : qsTr("Installed")
            role: "caption"
            color: tag.card.kind === "update" ? Theme.onArtWarning : Theme.onArtPositive
        }
    }
}
