import QtQuick
import Portal
import Portal.Backend
import ".."

// Somebody followed, in the list of them: who, what they put out last, and the way to stop.
Item {
    id: person

    property var who: null
    readonly property bool hot: near.hovered || activeFocus
    signal opened()

    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: who ? who.name : ""
    Accessible.description: who && who.last ? who.last : ""
    Accessible.onPressAction: opened()
    Keys.onReturnPressed: opened()
    Keys.onEnterPressed: opened()
    Keys.onSpacePressed: opened()

    HoverHandler {
        id: near
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        onTapped: person.opened()
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: person.hot ? Theme.raised : Theme.surface
        border.width: 1
        border.color: person.hot ? Theme.lineStrong : Theme.line
    }
    DiscoverIcon {
        id: face
        x: 14
        anchors.verticalCenter: parent.verticalCenter
        size: 44
        corner: 22
        source: person.who && person.who.face ? person.who.face : ""
        name: person.who ? person.who.name : ""
    }
    Column {
        anchors.verticalCenter: parent.verticalCenter
        x: 72
        width: parent.width - x - follow.width - 24
        spacing: 3

        Label {
            width: parent.width
            text: person.who ? person.who.name : ""
            role: "title"
        }
        Label {
            width: parent.width
            text: person.who && person.who.last ? person.who.last : qsTr("Nothing new lately")
            role: "small"
            color: Theme.textMuted
        }
    }
    StoreFollow {
        id: follow
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        size: "sm"
        creator: person.who
    }
    FocusRing {
        visible: person.activeFocus
        ringRadius: Theme.radiusLg
    }
}
