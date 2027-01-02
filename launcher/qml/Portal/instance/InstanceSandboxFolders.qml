import QtQuick
import Portal
import Portal.Backend

// The folders a sandboxed instance may use besides its own, with a button for one more.
Column {
    id: list

    property string instanceId: ""
    readonly property var folders: {
        GameSandbox.revision
        return instanceId.length > 0 ? GameSandbox.folders(instanceId) : []
    }

    spacing: 6

    Repeater {
        model: list.folders

        Rectangle {
            id: entry

            required property string modelData

            width: list.width
            height: 32
            radius: Theme.radius
            color: Theme.raised

            Label {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 50
                text: Qt.platform.os === "windows" ? entry.modelData.replace(/\//g, "\\") : entry.modelData
                font.family: Theme.fontMono
                font.pixelSize: 12
                elide: Text.ElideMiddle
            }
            IconButton {
                objectName: "sandboxForget"
                anchors.right: parent.right
                anchors.rightMargin: 2
                anchors.verticalCenter: parent.verticalCenter
                extent: 28
                iconSize: 14
                iconName: "x"
                tip: qsTr("Close it again")
                onClicked: {
                    // The line goes, and the keyboard with it.
                    if (activeFocus)
                        add.forceActiveFocus(Qt.TabFocusReason)
                    GameSandbox.forget(list.instanceId, entry.modelData)
                }
            }
        }
    }

    Button {
        id: add
        objectName: "sandboxAdd"
        size: "sm"
        iconName: "plus"
        text: qsTr("Add folder")
        onClicked: problem.text = GameSandbox.choose(list.instanceId)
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
