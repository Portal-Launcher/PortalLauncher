import QtQuick
import Portal
import Portal.Backend

// Section header for a group of instances. Click to fold the group away.
Item {
    id: header

    property var group: null
    // Something dragged is over it: cards to move into the group, or another group to put here.
    property bool dropTarget: false
    // The header itself is being dragged to another place.
    property bool dragging: false
    // The keyboard is on this heading (the list walks headings as well as cards).
    property bool current: false

    signal editRequested()

    opacity: dragging ? 0.45 : 1

    implicitHeight: 44

    function toggle() {
        if (group)
            Library.setCollapsed(group.name, !group.collapsed)
    }

    Accessible.role: Accessible.Button
    Accessible.name: group ? qsTr("%1, %2 instances").arg(group.title).arg(group.count) : ""
    Accessible.description: group && group.collapsed ? qsTr("Collapsed") : qsTr("Open")
    Accessible.onPressAction: header.toggle()

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        onTapped: eventPoint => {
            if (edit.visible && eventPoint.position.x >= edit.x)
                return
            header.toggle()
        }
    }

    Row {
        id: row
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 10
        spacing: 8

        Icon {
            name: "chevron-down"
            size: 14
            color: hover.hovered || header.current ? Theme.text : Theme.textDim
            rotation: header.group && header.group.collapsed ? -90 : 0
            anchors.verticalCenter: parent.verticalCenter

            Behavior on rotation {
                NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }
        }
        Icon {
            name: header.group ? header.group.icon : "folder"
            size: 16
            color: header.group && header.group.color !== "" ? header.group.color : Theme.textMuted
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            text: header.group ? header.group.title : ""
            role: "heading"
            font.pixelSize: 17
            color: header.dropTarget ? Theme.accentText : Theme.text
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            text: header.group ? header.group.count : ""
            role: "small"
            tabular: true
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    // Around the name, where a click folds it.
    Item {
        x: row.x - 8
        y: row.y - 6
        width: row.width + 16
        height: row.height + 12

        FocusRing {
            visible: header.current
            ringRadius: Theme.radiusSm
        }
    }

    Rectangle {
        anchors.left: row.right
        anchors.leftMargin: 14
        anchors.right: edit.visible ? edit.left : parent.right
        anchors.rightMargin: edit.visible ? 8 : 0
        anchors.verticalCenter: row.verticalCenter
        height: header.dropTarget ? 2 : 1
        color: header.dropTarget ? Theme.accent : Theme.line
    }

    IconButton {
        id: edit
        visible: header.group !== null && header.group.name.length > 0 && (hover.hovered || hovered || visualFocus || header.current)
        anchors.right: parent.right
        anchors.verticalCenter: row.verticalCenter
        extent: 28
        iconName: "pencil"
        iconSize: 14
        tip: qsTr("Edit group")
        onClicked: header.editRequested()
    }
}
