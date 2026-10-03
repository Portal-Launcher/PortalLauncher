import QtQuick
import Portal
import Portal.Backend

// A friend's Modrinth picture with a presence dot. People without a picture
// get the head from their Minecraft skin.
Item {
    id: root

    property string name
    property string image: ""
    property real size: 36
    property string presence: ""       // "", "online", "playing", "offline"
    property color ringColor: Theme.window

    width: size
    height: size

    Loader {
        anchors.fill: parent
        active: root.image.length === 0
        sourceComponent: Avatar {
            name: root.name
            size: root.size
            skin: Friends.skinFor(root.name)
        }
    }
    Loader {
        anchors.fill: parent
        active: root.image.length > 0
        sourceComponent: Cover {
            source: root.image
            radius: Math.round(root.size * 0.24)
            pixelated: true
            decodeSize: Qt.size(96, 96)
        }
    }

    Rectangle {
        visible: root.presence === "online" || root.presence === "playing"
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: -2
        width: Math.max(10, Math.round(root.size * 0.3))
        height: width
        radius: width / 2
        color: Theme.positive
        border.width: 2
        border.color: root.ringColor
    }
}
