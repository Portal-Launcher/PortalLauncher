import QtQuick
import Portal
import Portal.Backend
import "../../friends"

// Who made a collection. A curator's name and face open their profile; Portal's own is only said.
Row {
    id: maker

    required property var collection
    property string role: "small"
    // Where there is room for it, their face comes first.
    property bool face: false

    readonly property string by: collection ? collection.by || "" : ""
    readonly property bool open: collection !== null && (collection.byId || "") !== "" && People.available
    readonly property bool lit: open && (near.hovered || nearFace.hovered)
    // What the sentence says before and after the name differs from one language to another.
    readonly property var parts: qsTr("Picked by %1").split("%1")

    visible: by !== ""

    FriendAvatar {
        id: head
        visible: maker.face && maker.open
        anchors.verticalCenter: parent.verticalCenter
        size: 28
        bust: true
        onArt: true
        name: maker.by
        minecraftUuid: maker.open ? maker.collection.byId : ""

        // The letter needs a ground of its own on a dark picture.
        Rectangle {
            visible: !head.standing
            z: -1
            anchors.fill: parent
            radius: Math.round(width * 0.24)
            color: Qt.rgba(1, 1, 1, 0.18)
        }
        HoverHandler {
            id: nearFace
            enabled: maker.open
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler {
            enabled: maker.open
            onTapped: maker.go()
        }
    }
    Item { visible: head.visible; width: 9; height: 1 }
    Label {
        visible: text !== ""
        anchors.verticalCenter: parent.verticalCenter
        text: maker.parts[0]
        role: maker.role
        color: Theme.onArtMuted
        textFormat: Text.PlainText
    }
    Label {
        id: name
        objectName: "collectionMaker"
        anchors.verticalCenter: parent.verticalCenter
        width: Math.min(implicitWidth, 320)
        text: maker.by
        role: maker.role
        // Only a name that opens something stands out.
        font.weight: maker.open ? Font.DemiBold : Font.Normal
        font.underline: maker.lit
        color: maker.open ? Theme.onArt : Theme.onArtMuted
        textFormat: Text.PlainText

        activeFocusOnTab: maker.open
        Accessible.role: maker.open ? Accessible.Link : Accessible.StaticText
        Accessible.name: maker.by
        Accessible.onPressAction: maker.go()
        Keys.onReturnPressed: maker.go()
        Keys.onSpacePressed: maker.go()

        HoverHandler {
            id: near
            enabled: maker.open
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler {
            enabled: maker.open
            onTapped: maker.go()
        }
        FocusRing {
            visible: name.activeFocus
            ringRadius: Theme.radiusSm
        }
    }
    Label {
        visible: text !== ""
        anchors.verticalCenter: parent.verticalCenter
        text: maker.parts[1] || ""
        role: maker.role
        color: Theme.onArtMuted
        textFormat: Text.PlainText
    }

    // Whether a press there is one on the name, for a poster that opens wherever else it is pressed.
    function holds(at) {
        return open && name.contains(name.mapFromItem(null, at.x, at.y))
    }
    function go() {
        if (open)
            People.open(collection.byId, by)
    }
}
