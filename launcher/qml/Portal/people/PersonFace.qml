import QtQuick
import Portal
import Portal.Backend

// A player's head and shoulders from their skin, or the first letter of their name until that is here. Minecraft is
// asked for a skin only while this can be seen.
Item {
    id: face

    property string uuid
    property string name
    property real size: 36
    property string presence: ""
    property color ringColor: Theme.window

    property var skin: ({})
    Binding {
        target: face
        property: "skin"
        when: face.visible && face.uuid.length > 0
        // An account on this PC knows its own skin, also one put on a minute ago.
        value: {
            if (Busts.revision < 0)
                return ({})
            const own = Busts.account(face.uuid)
            return own.file ? own : Busts.player(face.uuid)
        }
        restoreMode: Binding.RestoreNone
    }
    // Somebody else in a reused row: not the face from before.
    onUuidChanged: if (!visible) skin = ({})

    width: size
    height: size

    Avatar {
        anchors.fill: parent
        visible: !figure.ready
        name: face.name
        size: face.size
    }
    Bust {
        id: figure
        anchors.fill: parent
        size: face.size
        file: face.skin.file ?? ""
        slim: face.skin.slim === true
    }
    Rectangle {
        visible: face.presence === "online" || face.presence === "playing"
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: -2
        width: Math.max(9, Math.round(face.size * 0.28))
        height: width
        radius: width / 2
        color: Theme.positive
        border.width: 2
        border.color: face.ringColor
    }
}
