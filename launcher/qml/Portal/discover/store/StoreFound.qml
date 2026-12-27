import QtQuick
import Portal
import Portal.Backend
import ".."
import "StoreCovers.js" as Covers

// A collection a search came upon, on one line above the projects.
Item {
    id: found

    required property Item host
    readonly property var entry: host.found
    readonly property bool hot: near.hovered || activeFocus

    objectName: "foundCollection"
    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Collection: %1").arg(entry.title || "")
    Accessible.description: entry.text || ""
    Accessible.onPressAction: open()
    Keys.onReturnPressed: open()
    Keys.onEnterPressed: open()
    Keys.onSpacePressed: open()
    Keys.onUpPressed: host.focusSearch()
    Keys.onDownPressed: event => event.accepted = host.focusList() !== false

    function open() {
        host.openFound(entry)
    }

    scale: press.pressed ? Theme.pressScaleLarge : 1
    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    HoverHandler {
        id: near
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        id: press
        onTapped: found.open()
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: found.hot ? Theme.raised : Theme.surface
        border.width: 1
        border.color: found.hot ? Theme.lineStrong : Theme.line
    }
    Cover {
        id: picture
        x: 9
        y: 9
        width: 117
        height: parent.height - 18
        source: found.entry.coverSmall || found.entry.cover || ""
        radius: Theme.radius
        decodeSize: Qt.size(384, 216)
    }
    Column {
        x: picture.x + picture.width + 14
        width: go.x - x - 14
        anchors.verticalCenter: parent.verticalCenter
        spacing: 3

        Label {
            width: parent.width
            text: qsTr("Collection")
            role: "small"
            color: Theme.textMuted
        }
        Label {
            width: parent.width
            text: found.entry.title || ""
            role: "title"
        }
        Label {
            width: parent.width
            text: found.entry.text || ""
            role: "small"
            color: Theme.textMuted
        }
    }
    Row {
        id: go
        anchors.right: parent.right
        anchors.rightMargin: 18
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10

        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: found.entry.count > 0 ? Covers.amountOf(found.host.type, found.entry.count) : ""
            role: "small"
            color: Theme.textMuted
        }
        Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: "arrow-right"
            size: 16
            color: found.hot ? Theme.text : Theme.textMuted
        }
    }
    FocusRing {
        visible: found.activeFocus
        ringRadius: Theme.radiusLg
    }
}
