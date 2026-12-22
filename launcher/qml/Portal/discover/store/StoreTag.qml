import QtQuick
import Portal
import Portal.Backend
import ".."

// The small plates at the top of a picture: which site it is from and the star on the left,
// what you already have of it on the right.
Item {
    id: tag

    required property var hit
    required property var card
    property bool hot: false
    property real inset: 12
    property bool labelled: false

    anchors.fill: parent

    Rectangle {
        id: site
        x: tag.inset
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
            labelled: tag.labelled
            labelColor: Theme.onArt
        }
    }
    Rectangle {
        visible: star.on || tag.hot
        x: site.x + site.width + 6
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
            hit: tag.hit
        }
    }
    Rectangle {
        visible: tag.card.kind === "installed" || tag.card.kind === "update"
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
            color: tag.card.kind === "update" ? Theme.warning : Theme.positive
        }
    }
}
