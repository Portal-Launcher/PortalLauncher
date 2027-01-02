import QtQuick
import Portal
import Portal.Backend

// What the sandbox kept the last game from, the worst first. A folder can be given from here.
Column {
    id: list

    property string instanceId: ""
    property var entries: []
    property bool whole: false
    readonly property int few: 4

    spacing: 6

    Repeater {
        model: list.whole ? list.entries : list.entries.slice(0, list.few)

        Rectangle {
            id: entry

            required property var modelData

            width: list.width
            height: 48
            radius: Theme.radius
            color: Theme.raised
            Accessible.role: Accessible.ListItem
            Accessible.name: entry.modelData.title
            Accessible.description: entry.modelData.detail

            Icon {
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                name: entry.modelData.danger === true ? "shield-alert" : "shield"
                size: 16
                color: entry.modelData.danger === true ? Theme.danger : Theme.textDim
            }
            Column {
                x: 40
                width: parent.width - x - (give.visible ? give.width + 20 : 12)
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1

                Label {
                    width: parent.width
                    text: entry.modelData.title
                    elide: Text.ElideRight
                }
                Label {
                    width: parent.width
                    text: entry.modelData.detail
                    role: "small"
                    color: Theme.textDim
                    elide: Text.ElideMiddle
                }
            }
            Button {
                id: give
                objectName: "sandboxGive"
                visible: (entry.modelData.folder || "").length > 0
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                size: "sm"
                text: qsTr("Allow folder")
                tip: visible ? entry.modelData.folder : ""
                onClicked: problem.text = GameSandbox.allow(list.instanceId, entry.modelData.folder)
            }
        }
    }

    Button {
        visible: !list.whole && list.entries.length > list.few
        variant: "ghost"
        size: "sm"
        text: qsTr("Show all %1").arg(list.entries.length)
        onClicked: list.whole = true
    }

    Label {
        id: problem
        visible: text.length > 0
        width: parent.width
        role: "small"
        color: Theme.danger
        wrapMode: Text.WordWrap
    }
}
