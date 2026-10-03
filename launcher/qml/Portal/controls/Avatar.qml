import QtQuick
import Portal

// A person. Shows the face from a Minecraft skin when there is one (the 8x8
// face plus the hat layer, kept blocky), otherwise the first letter of the name.
Item {
    id: avatar

    property string name
    property url skin
    property url image
    property real size: 34
    property string presence: ""   // "", "online", "playing", "away"
    property color ringColor: Theme.surface

    width: size
    height: size

    Rectangle {
        id: plate
        anchors.fill: parent
        radius: Math.round(avatar.size * 0.24)
        color: Theme.accentWash
        clip: true

        Label {
            anchors.centerIn: parent
            visible: face.status !== Image.Ready && picture.status !== Image.Ready
            text: avatar.name.length > 0 ? avatar.name.charAt(0).toUpperCase() : "?"
            font.pixelSize: Math.round(avatar.size * 0.44)
            font.weight: Font.DemiBold
            color: Theme.accentText
        }
        Image {
            id: picture
            anchors.fill: parent
            visible: status === Image.Ready
            source: avatar.image
            sourceSize: Qt.size(avatar.size * 2, avatar.size * 2)
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
        }
        Image {
            id: face
            anchors.fill: parent
            anchors.margins: Math.round(avatar.size * 0.09)
            visible: status === Image.Ready
            source: avatar.skin
            sourceClipRect: Qt.rect(8, 8, 8, 8)
            smooth: false
            asynchronous: true
        }
        Image {
            anchors.fill: parent
            visible: face.status === Image.Ready && status === Image.Ready
            source: avatar.skin
            sourceClipRect: Qt.rect(40, 8, 8, 8)
            smooth: false
            asynchronous: true
        }
    }

    Rectangle {
        visible: avatar.presence.length > 0
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: -2
        width: Math.max(10, Math.round(avatar.size * 0.32))
        height: width
        radius: width / 2
        color: avatar.presence === "away" ? Theme.warning : Theme.positive
        border.width: 2
        border.color: avatar.ringColor
    }
}
