import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social

// Taking Google Drive away from this PC again, with or without what lies there. Before anything is deleted, Portal looks
// whether every world is whole on this PC, and says which one isn't.
Dialog {
    id: dialog

    readonly property var drive: SharedWorlds.drive
    // What came of it: "", "failed" (Google didn't answer) or "only" (some are nowhere else).
    property string found: ""
    // Kept from the moment it was found, so the list doesn't change under the pointer.
    property var only: []
    // Deleting was asked for, and not only disconnecting.
    property bool files: false
    readonly property bool leaving: drive.leaving === true

    onOpened: {
        found = ""
        only = []
        files = false
    }

    function leave(files) {
        dialog.files = files
        found = ""
        SharedWorlds.leaveDrive(files)
    }

    Connections {
        target: SharedWorlds
        function onDriveLeft(gone) {
            if (!dialog.opened)
                return
            if (gone) {
                dialog.close()
                return
            }
            dialog.only = dialog.drive.only || []
            dialog.found = dialog.only.length > 0 ? "only" : "failed"
        }
    }

    objectName: "driveLeaveDialog"
    title: found === "only" ? qsTr("%Ln worlds aren't fully on this PC", "", only.length) : qsTr("Disconnect Google Drive?")
    subtitle: found === "only" ? qsTr("Portal hasn't deleted anything in Google Drive. Get these worlds first, or leave them there.")
            : drive.worlds > 0 ? qsTr("You can leave the copies in Google Drive so friends can still get the latest save, or delete them. Portal checks first that every world is on this PC.")
                               : qsTr("Your worlds stay on this PC. Friends can only get them while it's on.")

    Repeater {
        model: dialog.found === "only" ? dialog.only : []

        Item {
            id: one
            required property var modelData
            required property int index
            width: parent ? parent.width : 0
            height: 28

            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("%1, %2").arg(modelData.name).arg(size.text)

            Label {
                width: parent.width - size.width - 16
                anchors.verticalCenter: parent.verticalCenter
                text: one.modelData.name
                role: "strong"
            }
            Label {
                id: size
                objectName: "driveOnlySize-" + one.index
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                text: Social.bytes(one.modelData.bytes)
                role: "small"
                tabular: true
                color: Theme.textMuted
            }
        }
    }
    Label {
        visible: dialog.found !== "only"
        width: parent ? parent.width : 0
        text: dialog.found === "failed" ? qsTr("Google didn't answer, so not everything there is deleted yet. Try again in a moment.")
            : dialog.leaving && dialog.files ? qsTr("Checking your worlds, then deleting the copies. This can take a few minutes.")
            : qsTr("Another PC of yours stays connected. To disconnect all of them, remove Portal's access in your Google account.")
        role: "small"
        color: dialog.found === "failed" ? Theme.danger : Theme.textMuted
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }

    actions: [
        Button {
            // Two answers are enough there, and closing it is the third.
            visible: dialog.found !== "only"
            text: qsTr("Cancel")
            enabled: !dialog.leaving
            onClicked: dialog.close()
        },
        Button {
            objectName: "driveLeaveAll"
            visible: dialog.found !== "only" && dialog.drive.worlds > 0
            variant: "dangerQuiet"
            busy: dialog.leaving && dialog.files
            text: qsTr("Delete them and disconnect")
            onClicked: dialog.leave(true)
        },
        Button {
            objectName: "driveLeave"
            variant: dialog.found === "only" ? "secondary" : "primary"
            enabled: !dialog.leaving
            text: dialog.found === "only" ? qsTr("Leave them there and disconnect") : qsTr("Disconnect")
            onClicked: dialog.leave(false)
        },
        Button {
            objectName: "driveGetFirst"
            visible: dialog.found === "only"
            variant: "primary"
            text: qsTr("Get them first")
            onClicked: {
                dialog.close()
                SharedWorlds.getFirst()
            }
        }
    ]
}
