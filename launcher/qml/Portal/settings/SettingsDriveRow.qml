import QtQuick
import Portal
import Portal.Backend
import "../friends/Social.js" as Social

// Google Drive under Connections: which account, what lies there from this PC, and taking it away again. Only there
// when this Portal has it to offer.
SettingRow {
    id: row

    readonly property var drive: SharedWorlds.drive
    readonly property bool linked: drive.state === "connected"

    present: drive.offered === true
    label: qsTr("Google Drive")
    description: drive.state === "connecting" ? qsTr("Waiting for you to finish in your browser.")
               : drive.state === "lost" ? qsTr("Google ended the connection to %1. Friends can play on only while your PC is on.").arg(drive.address)
               : linked && drive.worlds > 0 ? qsTr("Connected as %1. %2 there from this PC, %3.").arg(drive.address).arg(drive.worlds === 1 ? qsTr("1 world lies") : qsTr("%1 worlds lie").arg(drive.worlds)).arg(Social.bytes(drive.bytes))
               : linked ? qsTr("Connected as %1. Worlds you keep going with friends go there by themselves.").arg(drive.address)
               : qsTr("Optional. Lets friends carry on a world you keep going together while your PC is off.")
    keywords: "google drive connect cloud storage shared world offline host friends disconnect delete"
    answers: qsTr("play while the host is offline; disconnect google drive; where are shared worlds kept")
    leadWidth: 36
    iconName: "cloud"

    Button {
        objectName: "driveButton"
        visible: !row.linked && row.drive.state !== "connecting"
        text: row.drive.state === "lost" ? qsTr("Connect again") : qsTr("Connect")
        onClicked: ShareFlow.actOnWorld("", "drive")
    }
    Button {
        visible: row.drive.state === "connecting"
        text: qsTr("Cancel")
        onClicked: SharedWorlds.stopConnectingDrive()
    }
    Button {
        objectName: "driveDisconnect"
        visible: row.linked || row.drive.state === "lost"
        variant: "ghost"
        size: "sm"
        text: qsTr("Disconnect")
        onClicked: row.linked ? ShareFlow.actOnWorld("", "driveLeave") : SharedWorlds.leaveDrive(false)
    }
}
