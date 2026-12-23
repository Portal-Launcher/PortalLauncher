import QtQuick
import Portal
import Portal.Backend
import "PeopleWords.js" as PeopleWords

// A pack somebody plays: its picture and name as its site gives them, and their hours in it where they show hours.
Item {
    id: row

    property var pack: ({})            // { key, seconds? }
    property bool pinned: false
    property bool pinning: false

    signal opened()
    signal pinToggled()

    readonly property var about: People.revision >= 0 ? People.pack(pack.key) : ({})
    readonly property bool known: about.state === "ready"

    height: 60
    activeFocusOnTab: known

    Accessible.role: Accessible.Button
    Accessible.name: title.text
    Accessible.description: hours.text
    Accessible.onPressAction: row.opened()
    Keys.onReturnPressed: row.opened()
    Keys.onEnterPressed: row.opened()
    Keys.onSpacePressed: row.opened()

    HoverHandler {
        id: hover
        enabled: row.known
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        enabled: row.known
        onTapped: row.opened()
    }
    Rectangle {
        anchors.fill: parent
        anchors.leftMargin: -8
        radius: Theme.radius
        color: hover.hovered ? Theme.raised : "transparent"

        FocusRing { visible: row.activeFocus }
    }
    Rectangle {
        id: tile
        anchors.verticalCenter: parent.verticalCenter
        width: 44
        height: 44
        radius: Theme.radius
        color: Theme.raised

        Cover {
            anchors.fill: parent
            visible: row.known && String(row.about.icon || "").length > 0
            source: row.about.icon || ""
            radius: Theme.radius
            placeholder: "transparent"
            decodeSize: Qt.size(96, 96)
        }
        Icon {
            anchors.centerIn: parent
            visible: !row.known || String(row.about.icon || "").length === 0
            name: "package"
            size: 18
            color: Theme.textMuted
        }
    }
    Column {
        anchors.left: tile.right
        anchors.leftMargin: 12
        anchors.right: pin.active ? pin.left : parent.right
        anchors.rightMargin: 6
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2

        Label {
            id: title
            width: parent.width
            text: row.known ? row.about.title : row.about.state === "loading" ? " " : qsTr("A pack no longer listed")
            role: "strong"
            color: row.known ? Theme.text : Theme.textMuted
        }
        Label {
            id: hours
            width: parent.width
            visible: text.length > 0
            text: row.pack.seconds > 0 ? PeopleWords.hoursLong(row.pack.seconds) : ""
            role: "small"
            tabular: true
            color: Theme.textMuted
        }
    }
    Loader {
        id: pin
        active: row.pinning
        anchors.right: parent.right
        anchors.rightMargin: 6
        anchors.verticalCenter: parent.verticalCenter
        sourceComponent: IconButton {
            extent: 28
            iconSize: 14
            iconName: "pin"
            active: row.pinned
            tip: row.pinned ? qsTr("No longer first") : qsTr("Show it first")
            onClicked: row.pinToggled()
        }
    }
}
