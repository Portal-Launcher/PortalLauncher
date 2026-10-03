import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// What is waiting for you. For now that is pack updates: instances with
// something newer available, each with a way to open it.
Popover {
    id: pop

    // Instances with an update available
    property var updates: []

    signal openInstance(var instance)

    title: qsTr("Notifications")

    ListView {
        id: list
        visible: count > 0
        width: parent.width
        height: Math.min(contentHeight + topMargin + bottomMargin, 336)
        topMargin: 4
        bottomMargin: 4
        clip: true
        interactive: contentHeight + topMargin + bottomMargin > height
        model: pop.visible ? pop.updates : []

        ScrollBar.vertical: ScrollBar {}

        delegate: Item {
            id: row

            required property var modelData

            width: list.width
            height: 56

            Accessible.role: Accessible.ListItem
            Accessible.name: qsTr("%1, %2").arg(modelData.name).arg(Format.count(modelData.updateCount, qsTr("1 update"), qsTr("%1 updates")))

            HoverHandler {
                id: hover
            }

            Rectangle {
                x: 6
                width: parent.width - 12
                height: parent.height
                radius: Theme.radius
                color: hover.hovered ? Theme.hover : "transparent"
            }
            Rectangle {
                x: 16
                anchors.verticalCenter: parent.verticalCenter
                width: 32
                height: 32
                radius: 8
                color: Theme.sunken

                Image {
                    anchors.fill: parent
                    anchors.margins: 4
                    source: row.modelData.icon
                    sourceSize: Qt.size(64, 64)
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                }
            }
            Column {
                x: 60
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - 84
                spacing: 2

                Label {
                    width: parent.width
                    text: row.modelData.name
                    role: "strong"
                }
                Label {
                    width: parent.width
                    text: Format.count(row.modelData.updateCount, qsTr("1 update waiting"), qsTr("%1 updates waiting"))
                    role: "small"
                    color: Theme.textMuted
                }
            }
            Button {
                objectName: "notificationOpen"
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                size: "sm"
                text: qsTr("Open")
                onClicked: {
                    pop.close()
                    pop.openInstance(row.modelData)
                }
            }
        }
    }

    Item {
        visible: !list.visible
        width: parent.width
        height: 92

        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 28
            text: qsTr("You're all caught up")
            role: "strong"
        }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 50
            text: qsTr("Pack updates will show up here.")
            role: "small"
            color: Theme.textDim
        }
    }
}
