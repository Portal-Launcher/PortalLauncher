import QtQuick
import Portal
import Portal.Backend

// Taking Google Drive away from this PC again, with or without what lies there.
Dialog {
    id: dialog

    readonly property var drive: SharedWorlds.drive
    property bool failed: false
    readonly property bool leaving: drive.leaving === true

    onOpened: failed = false

    Connections {
        target: SharedWorlds
        function onDriveLeft(gone) {
            if (!dialog.opened)
                return
            if (gone)
                dialog.close()
            else
                dialog.failed = true
        }
    }

    objectName: "driveLeaveDialog"
    title: qsTr("Disconnect Google Drive?")
    subtitle: drive.worlds > 0
              ? qsTr("Your worlds stay on this PC. What lies in Google Drive can stay too, so friends still get the last evening from there, or go with it.")
              : qsTr("Your worlds stay on this PC. Friends can only play on while it's on.")

    Label {
        width: parent ? parent.width : 0
        text: dialog.failed ? qsTr("Google didn't answer, so not everything there is deleted yet. Try again in a moment.")
                            : qsTr("Another PC of yours stays connected. To end it for all of them, take Portal's access back in your Google account.")
        role: "small"
        color: dialog.failed ? Theme.danger : Theme.textMuted
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }

    actions: [
        Button {
            text: qsTr("Cancel")
            enabled: !dialog.leaving
            onClicked: dialog.close()
        },
        Button {
            objectName: "driveLeaveAll"
            visible: dialog.drive.worlds > 0
            variant: "dangerQuiet"
            busy: dialog.leaving
            text: qsTr("Delete them and disconnect")
            onClicked: {
                dialog.failed = false
                SharedWorlds.leaveDrive(true)
            }
        },
        Button {
            objectName: "driveLeave"
            variant: "primary"
            enabled: !dialog.leaving
            text: qsTr("Disconnect")
            onClicked: SharedWorlds.leaveDrive(false)
        }
    ]
}
