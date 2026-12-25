import QtQuick
import Portal
import Portal.Backend

// Connecting this player's Google Drive: what it is for, what Portal and others get to see of it, and the wait while
// the browser is open. Nothing opens before all of that was on screen.
Dialog {
    id: dialog

    // The world it was asked for, if there was one.
    property string worldId: ""
    readonly property var drive: SharedWorlds.drive
    readonly property bool waiting: drive.state === "connecting"
    readonly property bool again: drive.state === "lost"

    signal connected(string id)

    function show(id) {
        worldId = id
        open()
    }

    readonly property string step: drive.state
    onStepChanged: {
        if (step !== "connected" || !opened)
            return
        close()
        App.toast("success", qsTr("Google Drive is connected"), qsTr("Your shared worlds are saved there automatically."))
        connected(worldId)
    }
    onClosed: if (waiting) SharedWorlds.stopConnectingDrive()

    objectName: "driveDialog"
    width: Math.min(520, roomWide - 48)
    title: again ? qsTr("Connect Google Drive again") : qsTr("Connect Google Drive")
    subtitle: again ? qsTr("Google ended the connection to %1. This happens when Portal's access is removed there or not used for six months.").arg(drive.address)
                    : qsTr("Friends can play your shared worlds while your PC is off. The latest save of each world is kept in your Google Drive, and Portal gets it from there.")

    Column {
        width: parent ? parent.width : 0
        spacing: 20

        Repeater {
            model: [
                { icon: "folder-lock", title: qsTr("Portal sees only its own files"), text: qsTr("It uses its own folder and can't open anything else in your Drive.") },
                { icon: "hard-drive", title: qsTr("It uses your storage"), text: qsTr("A world takes up its full size once, then only what changes each session. Portal always leaves 2 GB free.") },
                { icon: "key-round", title: qsTr("The worlds are encrypted"), text: qsTr("Only friends who are allowed to continue a world can open it. Portal's servers can't. Google could, because the key is in your Drive too.") },
                { icon: "eye", title: qsTr("What friends may see"), text: qsTr("They fetch it from your Drive, so they may see the name, the picture and perhaps the address of your Google account.") }
            ]

            IconPoint {
                required property var modelData
                iconName: modelData.icon
                title: modelData.title
                text: modelData.text
            }
        }
    }

    foot: [
        Label {
            objectName: "driveProblem"
            visible: text.length > 0
            width: parent ? parent.width : 0
            text: dialog.waiting ? qsTr("Finish in your browser. This window continues automatically.") : dialog.drive.problem
            role: "small"
            color: dialog.waiting ? Theme.textMuted : Theme.danger
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
    ]

    actions: [
        Button {
            text: dialog.waiting ? qsTr("Cancel") : qsTr("Not now")
            onClicked: dialog.close()
        },
        Button {
            objectName: "driveConnect"
            variant: "primary"
            busy: dialog.waiting
            text: dialog.waiting ? qsTr("Waiting for Google") : qsTr("Connect")
            trailingIconName: dialog.waiting ? "" : "arrow-up-right"
            onClicked: if (!dialog.waiting) SharedWorlds.connectDrive()
        }
    ]
}
