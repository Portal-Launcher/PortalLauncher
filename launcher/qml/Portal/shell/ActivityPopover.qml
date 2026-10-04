import QtQuick
import Portal
import Portal.Backend

// What is running or starting right now, with a way to stop each.
Popover {
    id: pop

    signal openInstance(var instance)

    title: qsTr("Activity")

    ListView {
        id: list
        visible: count > 0
        width: parent.width
        height: Math.min(contentHeight + topMargin + bottomMargin, 336)
        topMargin: 4
        bottomMargin: 4
        clip: true
        interactive: contentHeight + topMargin + bottomMargin > height
        // Only read while the popover is open.
        model: pop.visible ? Library.running : []

        ScrollBar.vertical: ScrollBar {}

        delegate: Item {
            id: row

            required property var modelData

            readonly property bool starting: modelData.launching && !modelData.running

            width: list.width
            height: 60

            activeFocusOnTab: true

            Accessible.role: Accessible.ListItem
            Accessible.name: qsTr("%1, %2").arg(modelData.name).arg(starting ? modelData.stage : qsTr("Playing"))
            Accessible.onPressAction: row.open()

            function open() {
                pop.close()
                pop.openInstance(row.modelData)
            }
            Keys.onReturnPressed: row.open()
            Keys.onEnterPressed: row.open()
            Keys.onSpacePressed: row.open()

            HoverHandler {
                id: hover
                cursorShape: Qt.PointingHandCursor
            }
            TapHandler {
                onTapped: row.open()
            }
            FocusRing {
                visible: row.activeFocus
                ringRadius: Theme.radius
            }

            Rectangle {
                x: 6
                width: parent.width - 12
                height: parent.height
                radius: Theme.radius
                color: hover.hovered ? Theme.hover : "transparent"
            }
            Rectangle {
                id: tile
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
                width: parent.width - x - 60
                spacing: 3

                Label {
                    width: parent.width
                    text: row.modelData.name
                    role: "strong"
                }
                Row {
                    spacing: 6
                    Rectangle {
                        visible: !row.starting
                        anchors.verticalCenter: parent.verticalCenter
                        width: 6
                        height: 6
                        radius: 3
                        color: Theme.positive
                    }
                    Label {
                        text: row.starting ? row.modelData.stage : qsTr("Playing")
                        role: "small"
                        color: Theme.textMuted
                    }
                }
                ProgressBar {
                    visible: row.starting
                    width: parent.width
                    implicitHeight: 3
                    height: 3
                    value: row.modelData.progress
                }
            }
            IconButton {
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                extent: 30
                iconName: "square"
                iconSize: 14
                tip: qsTr("Stop")
                onClicked: Library.stop(row.modelData)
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
            text: qsTr("Nothing running")
            role: "strong"
        }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 50
            text: qsTr("Games and launches show up here.")
            role: "small"
            color: Theme.textDim
        }
    }
}
