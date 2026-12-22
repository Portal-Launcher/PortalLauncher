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
        App.toast("success", qsTr("Google Drive is connected"), qsTr("Worlds you keep going with friends go there by themselves."))
        connected(worldId)
    }
    onClosed: if (waiting) SharedWorlds.stopConnectingDrive()

    objectName: "driveDialog"
    width: Math.min(520, roomWide - 48)
    title: again ? qsTr("Connect Google Drive again") : qsTr("Connect Google Drive")
    subtitle: again ? qsTr("Google ended the connection to %1. That happens when it was taken back there, or not used for half a year.").arg(drive.address)
                    : qsTr("Then friends can play on while your PC is off. The newest evening of every world you keep going together waits in your Google Drive, and Portal gets it from there.")

    Column {
        width: parent ? parent.width : 0
        spacing: 14

        Repeater {
            model: [
                { icon: "folder-lock", title: qsTr("Portal sees only its own files"), text: qsTr("It gets a folder of its own there. Everything else in your Drive stays closed to it.") },
                { icon: "hard-drive", title: qsTr("It uses your room"), text: qsTr("A world takes up its size once, after that only what an evening changed. Portal always leaves 2 GB free.") },
                { icon: "key-round", title: qsTr("The worlds are sealed"), text: qsTr("Only friends who may carry a world on can open it. Portal's servers can't. Google could, because the key lies in your Drive too.") },
                { icon: "eye", title: qsTr("What friends may see"), text: qsTr("They fetch it from your Drive, so they may see the name, the picture and perhaps the address of your Google account.") }
            ]

            Item {
                id: point
                required property var modelData
                width: parent.width
                height: Math.max(36, pointWords.height)

                Rectangle {
                    width: 36
                    height: 36
                    radius: 10
                    color: Theme.raised
                    Icon {
                        anchors.centerIn: parent
                        name: point.modelData.icon
                        size: 18
                        color: Theme.textMuted
                    }
                }
                Column {
                    id: pointWords
                    x: 48
                    width: parent.width - 48
                    spacing: 2
                    Label {
                        text: point.modelData.title
                        role: "strong"
                    }
                    Label {
                        width: parent.width
                        text: point.modelData.text
                        role: "small"
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                }
            }
        }
    }

    foot: [
        Label {
            objectName: "driveProblem"
            visible: text.length > 0
            width: parent ? parent.width : 0
            text: dialog.waiting ? qsTr("Finish it in your browser. This window goes on by itself.") : dialog.drive.problem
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
