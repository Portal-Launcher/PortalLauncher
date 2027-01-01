import QtQuick
import Portal
import Portal.Backend

// The place somebody picked on the map, with its position to take along.
Rectangle {
    id: chip

    property var seed: null
    property var spot: null

    visible: spot !== null
    width: words.implicitWidth + 16 + copy.width
    height: 32
    radius: Theme.radius
    color: Theme.artTag

    Label {
        id: words
        x: 12
        anchors.verticalCenter: parent.verticalCenter
        role: "small"
        tabular: true
        color: Theme.onArt
        text: chip.spot ? qsTr("%1 at %2, %3").arg(chip.spot.name).arg(chip.spot.x).arg(chip.spot.z) : ""
    }
    IconButton {
        id: copy
        objectName: "seedCopyPlace"
        anchors.right: parent.right
        width: 32
        height: 32
        onImage: true
        iconName: "copy"
        tip: qsTr("Copy the position")
        // With the ~ it also works behind /tp.
        onClicked: chip.seed.copy(chip.spot.x + " ~ " + chip.spot.z, qsTr("Position copied"))
    }
}
