import QtQuick
import Portal
import "SettingsText.js" as SettingsText

// Something that takes room and can be cleared: what it is, how much, and one button.
// Clearing goes to the recycle bin and can be undone, so it does not ask first.
FocusScope {
    id: line

    // A picture, or without one an icon.
    property url icon
    property string iconName: "folder"
    property string name
    property string meta
    property bool warn: false
    property real bytes: 0
    property bool first: false
    property bool busy: false
    property string actionName
    property string actionIcon: ""
    // Empty when there is nothing to do.
    property string actionText
    property string actionTip
    // Something else that can be done with it, beside the button.
    property string otherText: ""
    property string otherName: ""
    property string otherTip: ""
    // Wide enough for its buttons in every row of a list, so the sizes stand under each other.
    property int actionWidth: 116
    property string idleText: qsTr("Nothing to clear")

    signal acted()
    signal otherActed()

    implicitHeight: 58
    Accessible.role: Accessible.ListItem
    Accessible.name: name
    Accessible.description: qsTr("%1, %2").arg(SettingsText.bytes(bytes)).arg(meta)

    HoverHandler {
        id: hover
    }

    Rectangle {
        visible: !line.first
        x: 16
        width: parent.width - 32
        height: 1
        color: Theme.line
    }
    Rectangle {
        anchors.fill: parent
        anchors.margins: 4
        radius: Theme.radius
        color: Theme.raised
        opacity: hover.hovered || line.activeFocus ? 1 : 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.instant }
        }
    }

    PackIcon {
        visible: String(line.icon).length > 0
        x: 16
        anchors.verticalCenter: parent.verticalCenter
        width: 32
        height: 32
        source: line.icon
    }
    Icon {
        visible: String(line.icon).length === 0
        x: 23
        anchors.verticalCenter: parent.verticalCenter
        name: line.iconName
        size: 18
        color: Theme.textMuted
    }

    Column {
        x: 60
        anchors.verticalCenter: parent.verticalCenter
        width: sizeText.x - 14 - x
        spacing: 2

        Label {
            width: parent.width
            text: line.name
            role: "strong"
            elide: Text.ElideRight
        }
        Label {
            width: parent.width
            text: line.meta
            role: "small"
            color: line.warn ? Theme.warning : Theme.textMuted
            elide: Text.ElideRight
        }
    }

    Label {
        id: sizeText
        anchors.right: actionBox.left
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        text: SettingsText.bytes(line.bytes)
        role: "strong"
        tabular: true
    }

    Item {
        id: actionBox
        anchors.right: parent.right
        anchors.rightMargin: 16
        width: Math.max(line.actionWidth, (action.visible ? action.width : 0) + (other.visible ? other.width + (action.visible ? 8 : 0) : 0))
        height: parent.height

        Button {
            id: other
            objectName: line.otherName
            visible: line.otherText.length > 0
            anchors.right: action.visible ? action.left : parent.right
            anchors.rightMargin: action.visible ? 8 : 0
            anchors.verticalCenter: parent.verticalCenter
            size: "sm"
            text: line.otherText
            tip: line.otherTip
            onClicked: line.otherActed()
        }
        Button {
            id: action
            objectName: line.actionName
            visible: line.actionText.length > 0
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            size: "sm"
            busy: line.busy
            enabled: !line.busy
            iconName: line.actionIcon
            text: line.actionText
            tip: line.actionTip
            onClicked: line.acted()
        }
        Label {
            visible: !action.visible && !other.visible
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: line.idleText
            role: "small"
            color: Theme.textDim
        }
    }
}
