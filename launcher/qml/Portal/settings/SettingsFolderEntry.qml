import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "SettingsText.js" as SettingsText

// One folder instances live in, under the Instance folders row: its path, what it
// holds, how full its drive is, and what can be done with it.
Item {
    id: entry

    required property var folder
    required property int index
    // How many folders there are in all: the only one cannot be removed.
    property int count: 1

    readonly property real freeShare: folder.totalBytes > 0 ? folder.freeBytes / folder.totalBytes : 1
    readonly property bool nearlyFull: freeShare < 0.1
    // The drive answered nothing when it was counted: unplugged, or a share that is down.
    readonly property bool driveGone: folder.drive !== undefined && folder.totalBytes === 0 && folder.instanceCount === 0

    width: parent ? parent.width : 0
    implicitHeight: words.height + 20

    Accessible.role: Accessible.ListItem
    Accessible.name: folder.path

    Rectangle {
        visible: entry.index > 0
        width: parent.width
        height: 1
        color: Theme.line
    }

    Column {
        id: words
        y: 10
        width: parent.width - buttons.width - 16
        spacing: 4

        Row {
            width: parent.width
            spacing: 8

            Label {
                width: Math.min(implicitWidth, parent.width - (tag.visible ? tag.width + 8 : 0))
                anchors.verticalCenter: parent.verticalCenter
                text: entry.folder.path
                font.family: Theme.fontMono
                font.pixelSize: 12
                color: Theme.text
                elide: Text.ElideMiddle
            }
            SettingsTag {
                id: tag
                visible: entry.folder.primary && entry.count > 1
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Default")
                tone: Theme.accentText
                filled: true
            }
        }
        Label {
            width: parent.width
            text: (entry.folder.instanceCount === 0 ? qsTr("No instances yet")
                   : Format.count(entry.folder.instanceCount, qsTr("1 instance"), qsTr("%1 instances")) + (entry.folder.bytes > 0 ? ", " + SettingsText.bytes(entry.folder.bytes) : ""))
                  + (entry.folder.primary ? ". " + qsTr("New instances go here.") : "")
            role: "small"
            color: Theme.textMuted
        }
        SettingsNote {
            visible: entry.driveGone
            tone: "danger"
            text: qsTr("Portal cannot reach this folder. If it is on a drive that is unplugged, plug it in and its instances come back.")
        }
        SettingsNote {
            visible: !entry.driveGone && (entry.folder.syncedBy ?? "").length > 0
            tone: "warning"
            text: qsTr("%1 keeps this folder in sync. That can damage worlds and slows the game down.").arg(entry.folder.syncedBy ?? "")
            actionName: "moveSyncedFolder" + entry.index
            actionText: qsTr("Move it")
            onTriggered: SyncedFolders.offer(entry.folder.path, entry.folder.syncedBy)
        }
        Row {
            visible: !entry.driveGone && entry.folder.totalBytes > 0
            spacing: 10

            SettingsMeter {
                width: 96
                anchors.verticalCenter: parent.verticalCenter
                value: 1 - entry.freeShare
                tone: entry.nearlyFull ? Theme.warning : Theme.textDim
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: Qt.platform.os !== "windows" ? (entry.nearlyFull ? qsTr("Its drive is almost full: %1 free of %2") : qsTr("Its drive has %1 free of %2")).arg(SettingsText.bytes(entry.folder.freeBytes)).arg(SettingsText.bytes(entry.folder.totalBytes))
                    : entry.nearlyFull ? qsTr("Drive %1 is almost full: %2 free of %3").arg(entry.folder.drive).arg(SettingsText.bytes(entry.folder.freeBytes)).arg(SettingsText.bytes(entry.folder.totalBytes))
                                       : qsTr("Drive %1 has %2 free of %3").arg(entry.folder.drive).arg(SettingsText.bytes(entry.folder.freeBytes)).arg(SettingsText.bytes(entry.folder.totalBytes))
                role: "small"
                color: entry.nearlyFull ? Theme.warning : Theme.textDim
            }
        }
    }

    Row {
        id: buttons
        anchors.right: parent.right
        y: 10
        spacing: 6

        IconButton {
            objectName: "openFolder" + entry.index
            extent: 28
            iconName: "folder-open"
            iconSize: 14
            enabled: !entry.driveGone
            tip: Qt.platform.os === "windows" ? qsTr("Open in Explorer") : Qt.platform.os === "osx" ? qsTr("Open in Finder") : qsTr("Open this folder")
            onClicked: App.openFolder(entry.folder.path)
        }
        Button {
            visible: !entry.folder.primary
            variant: "ghost"
            size: "sm"
            text: qsTr("Make default")
            tip: qsTr("Put new instances in this folder")
            onClicked: Settings.setPrimaryFolder(entry.folder.path)
        }
        IconButton {
            objectName: "removeFolder" + entry.index
            visible: entry.count > 1
            enabled: !entry.folder.primary
            extent: 28
            iconName: "trash-2"
            iconSize: 14
            tip: entry.folder.primary ? qsTr("Pick another default folder before removing this one") : qsTr("Remove from Portal. The files stay on disk.")
            onClicked: {
                const folder = entry.folder
                const at = entry.index
                if (!Settings.removeInstanceFolder(folder.path))
                    return
                SettingsUi.offerUndo(folder.instanceCount > 0 ? qsTr("Folder removed. %1 left the library, their files are still on disk.").arg(Format.count(folder.instanceCount, qsTr("1 instance"), qsTr("%1 instances")))
                                                              : qsTr("Folder removed. Nothing was deleted."),
                                     () => Settings.restoreInstanceFolder(folder, at))
            }
        }
    }
}
