import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "../instance/InstanceWords.js" as InstanceWords
import "SettingsText.js" as SettingsText

// Every copy Portal keeps of the player's worlds, by world, the world with the most first. Each can go to the
// recycle bin from here, and the last one that went can be taken back.
Dialog {
    id: dlg

    property string note: ""

    // One line for the world and one for each of its copies, so a long list only draws what is seen.
    readonly property var lines: {
        const out = []
        for (const world of Storage.backups) {
            out.push({ head: true, world: world.world, instance: world.instance, bytes: world.bytes, count: world.copies.length })
            world.copies.forEach((copy, i) => out.push({ head: false, world: world.world, path: copy.path, bytes: copy.bytes, at: copy.at, reason: copy.reason, newest: i === 0 }))
        }
        return out
    }

    objectName: "backupsDialog"
    width: Math.min(700, roomWide - 48)
    title: qsTr("Backups of your worlds")
    subtitle: qsTr("Copies Portal made before a start, an update or a restore, and the ones you made yourself. The worlds themselves are not in this list.")

    onAboutToShow: {
        note = ""
        Storage.listBackups()
    }
    onOpened: list.count > 0 ? list.forceActiveFocus() : done.forceActiveFocus()
    // Taking one out shortens the list; it stays where it was read.
    onLinesChanged: {
        const keep = list.contentY
        const at = list.currentIndex
        Qt.callLater(() => {
            list.contentY = Math.max(list.originY, Math.min(keep, list.originY + list.contentHeight - list.height))
            list.currentIndex = Math.min(at, list.count - 1)
        })
    }

    Connections {
        target: Storage
        enabled: dlg.opened
        function onBackupBinned(world, bytes) {
            dlg.note = Qt.platform.os === "windows" ? qsTr("A backup of %1 went to the recycle bin. Emptying the bin frees %2.").arg(world).arg(SettingsText.bytes(bytes))
                                                    : qsTr("A backup of %1 went to the trash. Emptying the trash frees %2.").arg(world).arg(SettingsText.bytes(bytes))
        }
    }

    SettingsFocusFollow {}

    Rectangle {
        width: parent.width
        height: Math.max(200, Math.min(list.contentHeight + 2, dlg.roomHigh - 330))
        radius: Theme.radiusLg
        color: Theme.window
        border.width: 1
        border.color: Theme.line

        ListView {
            id: list
            objectName: "backupsList"
            anchors.fill: parent
            anchors.margins: 1
            clip: true
            model: dlg.lines
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: true
            keyNavigationEnabled: true
            highlightMoveDuration: 0
            Accessible.role: Accessible.List
            Accessible.name: dlg.title

            Keys.onDeletePressed: {
                const row = dlg.lines[currentIndex]
                if (row && !row.head)
                    Storage.binBackup(row.path)
            }
            // Right goes to the row's button, for a controller that has no Delete key.
            Keys.onRightPressed: {
                const row = itemAtIndex(currentIndex)
                if (row)
                    row.focusButton()
            }

            SmoothWheel {
                flickable: list
            }
            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: line

                required property var modelData
                required property int index
                readonly property bool head: modelData.head
                readonly property string what: head ? "" : InstanceWords.listed([Format.ago(modelData.at), InstanceWords.backupReason(modelData.reason)])

                function focusButton() {
                    if (!head)
                        bin.forceActiveFocus(Qt.TabFocusReason)
                }

                width: list.width
                height: head ? 52 : 42
                Accessible.role: Accessible.ListItem
                Accessible.name: head ? qsTr("%1 in %2").arg(modelData.world).arg(modelData.instance) : what
                Accessible.description: SettingsText.bytes(modelData.bytes)

                Rectangle {
                    visible: line.head && line.index > 0
                    x: 16
                    width: parent.width - 32
                    height: 1
                    color: Theme.line
                }
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 4
                    radius: Theme.radius
                    color: Theme.raised
                    visible: (line.ListView.isCurrentItem && list.activeFocus) || (!line.head && hover.hovered)
                }
                HoverHandler {
                    id: hover
                }

                Column {
                    x: line.head ? 16 : 32
                    anchors.verticalCenter: parent.verticalCenter
                    width: size.x - x - 12

                    Label {
                        width: parent.width
                        text: line.head ? line.modelData.world : line.what
                        role: line.head ? "strong" : "body"
                    }
                    Label {
                        visible: line.head
                        width: parent.width
                        text: line.head ? qsTr("%1, %2").arg(line.modelData.instance).arg(qsTr("%Ln backups", "", line.modelData.count)) : ""
                        role: "small"
                        color: Theme.textMuted
                    }
                }
                Label {
                    id: size
                    anchors.right: parent.right
                    anchors.rightMargin: 58
                    anchors.verticalCenter: parent.verticalCenter
                    text: SettingsText.bytes(line.modelData.bytes)
                    role: line.head ? "strong" : "small"
                    color: line.head ? Theme.text : Theme.textMuted
                    tabular: true
                }
                IconButton {
                    id: bin
                    objectName: "backupBin"
                    visible: !line.head
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    extent: 28
                    iconName: "trash-2"
                    iconSize: 15
                    tip: line.modelData.newest ? (Qt.platform.os === "windows" ? qsTr("Move the newest backup of this world to the recycle bin") : qsTr("Move the newest backup of this world to the trash"))
                                               : (Qt.platform.os === "windows" ? qsTr("Move this backup to the recycle bin") : qsTr("Move this backup to the trash"))
                    onClicked: Storage.binBackup(line.modelData.path)
                    Keys.onLeftPressed: list.forceActiveFocus(Qt.TabFocusReason)
                }
            }
        }

        EmptyState {
            anchors.fill: parent
            visible: Storage.backupsKnown && list.count === 0
            iconName: "archive"
            title: qsTr("No backups on disk right now")
            detail: qsTr("Every instance has a setting that zips its worlds before each start.")
        }
        Spinner {
            anchors.centerIn: parent
            visible: !Storage.backupsKnown
            running: visible
        }
    }

    Item {
        width: parent.width
        height: 24

        Label {
            visible: dlg.note.length > 0
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - undoLink.width - 12
            text: dlg.note
            role: "small"
            color: Theme.textMuted
        }
        SettingsLink {
            id: undoLink
            objectName: "backupUndo"
            visible: dlg.note.length > 0
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Undo")
            onClicked: {
                dlg.note = ""
                Storage.undoBackup()
            }
        }
    }

    actions: Button {
        id: done
        objectName: "backupsDone"
        text: qsTr("Done")
        onClicked: dlg.close()
    }
}
