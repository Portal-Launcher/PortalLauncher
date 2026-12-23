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
    // "", "online", "playing", "away", "offline". Someone who is there has their colours; someone who
    // is not fades. The words beside the face say the rest.
    property string presence: ""
    opacity: presence === "offline" ? 0.5 : presence === "away" ? 0.75 : 1

    // On a picture the plate is dark in either theme, so the letter is white.
    property bool onArt: false

    width: size
    height: size

    Rectangle {
        id: plate
        anchors.fill: parent
        radius: Math.round(avatar.size * 0.24)
        color: avatar.onArt ? Theme.artPlate : Theme.accentWash
        clip: true

        Label {
            anchors.centerIn: parent
            visible: face.status !== Image.Ready && picture.status !== Image.Ready
            text: avatar.name.length > 0 ? avatar.name.charAt(0).toUpperCase() : "?"
            font.pixelSize: Math.round(avatar.size * 0.44)
            font.weight: Font.DemiBold
            color: avatar.onArt ? Theme.onArt : Theme.accentText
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
}
