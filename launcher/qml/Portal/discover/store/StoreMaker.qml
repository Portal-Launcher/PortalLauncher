import QtQuick
import Portal
import Portal.Backend

// Who made a collection. A curator's name opens their profile; Portal's own is only said.
Row {
    id: maker

    required property var collection
    property string role: "small"

    readonly property string by: collection ? collection.by || "" : ""
    readonly property bool open: collection !== null && (collection.byId || "") !== "" && People.available
    // What the sentence says before and after the name differs from one language to another.
    readonly property var parts: qsTr("Picked by %1").split("%1")

    visible: by !== ""

    Label {
        visible: text !== ""
        text: maker.parts[0]
        role: maker.role
        color: Theme.onArtMuted
        textFormat: Text.PlainText
    }
    Label {
        id: name
        objectName: "collectionMaker"
        width: Math.min(implicitWidth, 320)
        text: maker.by
        role: maker.role
        font.weight: Font.DemiBold
        font.underline: near.hovered && maker.open
        color: Theme.onArt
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
