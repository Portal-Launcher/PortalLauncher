import QtQuick
import Portal

// Small label that sits on top of artwork: Starting, 3 updates, Shared.
Rectangle {
    id: pill

    property string text
    property color tone: Theme.text
    property string iconName: ""

    implicitHeight: 24
    implicitWidth: text.length > 0 ? row.implicitWidth + 16 : 24
    radius: Theme.radiusSm
    color: Theme.artTag

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 5

        Icon {
            visible: pill.iconName.length > 0
            name: pill.iconName
            size: 12
            color: pill.tone
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            visible: pill.text.length > 0
            text: pill.text
            role: "caption"
            color: pill.tone
            anchors.verticalCenter: parent.verticalCenter
        }
    }
}
