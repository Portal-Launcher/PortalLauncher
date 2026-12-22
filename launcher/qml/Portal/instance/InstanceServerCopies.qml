import QtQuick
import Portal

// Asked after a server has been set to be kept private and other instances have it in their lists too.
Dialog {
    id: dialog

    property var servers: null
    property string address: ""
    property var instances: []
    readonly property bool waits: instances.some(one => one.running)

    function show(address, instances) {
        dialog.address = address
        dialog.instances = instances
        open()
    }

    objectName: "serverCopies"
    title: qsTr("%n other instance(s) have this server", "", instances.length)
    subtitle: qsTr("Take %1 out of their server lists too? A copy of each list is kept in the backups folder of its instance.").arg(address)
    onOpened: leave.forceActiveFocus()

    ListView {
        id: list
        width: parent.width
        height: Math.min(contentHeight, 220)
        clip: true
        model: dialog.instances
        boundsBehavior: Flickable.StopAtBounds

        Accessible.role: Accessible.List
        Accessible.name: dialog.title

        SmoothWheel {
            flickable: list
        }
        ScrollBar.vertical: ScrollBar {}

        delegate: Item {
            id: line

            required property var modelData

            width: list.width
            height: 32

            Accessible.role: Accessible.ListItem
            Accessible.name: line.modelData.name
            Accessible.description: line.modelData.running ? running.text : ""

            Label {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - (running.visible ? running.width + 24 : 12)
                text: line.modelData.name
                elide: Text.ElideRight
            }
            Label {
                id: running
                visible: line.modelData.running
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Running")
                role: "small"
                color: Theme.textMuted
            }
        }
    }
    SettingsNote {
        visible: dialog.waits
        text: qsTr("The list of an instance that is running is changed when its game has closed.")
    }

    actions: [
        Button {
            id: leave
            variant: "ghost"
            text: qsTr("Leave them")
            onClicked: dialog.close()
        },
        Button {
            objectName: "serverCopiesTakeOut"
            variant: "primary"
            text: qsTr("Take it out")
            onClicked: {
                dialog.close()
                dialog.servers.takeOutCopies(dialog.address, dialog.instances.map(one => one.id))
            }
        }
    ]
}
