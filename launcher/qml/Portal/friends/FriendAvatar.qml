import QtQuick
import Portal
import Portal.Backend

// A friend's Modrinth picture with a presence dot. People without a picture
// get the head from their Minecraft skin. A friend linked to a Minecraft
// profile whose skin is known can stand as a bust instead (`bust: true`).
Item {
    id: root

    property string name
    property string image: ""
    property real size: 36
    property string presence: ""       // "", "online", "playing", "offline"
    // Portal is open and nobody is at it: the dot is a ring, told apart without its colour.
    property bool away: false
    property color ringColor: Theme.window
    property string minecraftUuid: ""
    property bool bust: false

    // Asked for only while it can be seen: a page built ahead in a quiet moment must not send
    // Portal to Mojang for faces nobody is looking at. Once known, the face stays while hidden.
    // Read through revision so a skin that arrives later is picked up.
    property var skin: ({})
    Binding {
        target: root
        property: "skin"
        when: root.visible && root.bust && root.minecraftUuid.length > 0
        value: Busts.revision >= 0 ? Busts.player(root.minecraftUuid) : ({})
        restoreMode: Binding.RestoreNone
    }
    // Someone else in a reused row, or nobody linked: no face from before.
    Binding {
        target: root
        property: "skin"
        when: !root.bust || root.minecraftUuid.length === 0
        value: ({})
        restoreMode: Binding.RestoreNone
    }
    readonly property bool standing: figure.ready

    width: size
    height: size

    // The letter stays under a picture until the picture is in, so a slow or
    // broken address shows who it is instead of an empty square.
    Loader {
        anchors.fill: parent
        active: !root.standing && (root.image.length === 0 || !(picture.item && picture.item.ready))
        sourceComponent: Avatar {
            name: root.name
            size: root.size
            skin: Friends.skinFor(root.name)
        }
    }
    Loader {
        id: picture
        anchors.fill: parent
        active: root.image.length > 0 && !root.standing
        sourceComponent: Cover {
            placeholder: "transparent"
            source: root.image
            radius: Math.round(root.size * 0.24)
            pixelated: true
            decodeSize: Qt.size(96, 96)
        }
    }
    Bust {
        id: figure
        anchors.fill: parent
        size: root.size
        file: root.skin.file ?? ""
        slim: root.skin.slim === true
    }

    Rectangle {
        visible: root.presence === "online" || root.presence === "playing"
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: -2
        width: Math.max(10, Math.round(root.size * 0.3))
        height: width
        radius: width / 2
        color: root.away ? Theme.textDim : Theme.positive
        border.width: 2
        border.color: root.ringColor

        Rectangle {
            visible: root.away
            anchors.centerIn: parent
            width: Math.round((parent.width - 4) * 0.45)
            height: width
            radius: width / 2
            color: root.ringColor
        }
    }
}
