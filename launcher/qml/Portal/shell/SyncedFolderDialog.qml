import QtQuick
import Portal
import Portal.Backend
import "../settings/SettingsText.js" as SettingsText

// Instances in a folder that OneDrive, Dropbox or the like keeps in sync: why that is trouble, and the move
// to a folder on this PC. It stays up while files are copied, so nothing else changes them meanwhile; the
// old folder is only read until the person says it can go.
Dialog {
    id: dialog

    readonly property string stage: SyncedFolders.stage
    readonly property string service: SyncedFolders.service.length > 0 ? SyncedFolders.service : qsTr("a cloud service")
    readonly property bool busy: stage === "working" || stage === "removing" || SyncedFolders.undoing
    // What was on screen last, so the words do not go blank while the dialog fades out.
    property string shownStage: "ask"

    onStageChanged: {
        if (stage.length > 0)
            shownStage = stage
        else
            close()
    }
    Component.onCompleted: {
        if (stage.length > 0)
            shownStage = stage
    }

    objectName: "syncedFolderDialog"
    width: Math.min(540, roomWide - 48)
    // Only the question can be put off; a move under way is stopped with its own button.
    dismissable: shownStage === "ask"

    title: {
        switch (shownStage) {
        case "interrupted": return qsTr("The move was interrupted")
        case "working": return qsTr("Moving your instances")
        case "moved": return qsTr("Your instances have moved")
        case "removing": return qsTr("Removing the old copy")
        case "failed": return qsTr("The move did not finish")
        default: return qsTr("Your instances are in %1").arg(service)
        }
    }
    subtitle: {
        switch (shownStage) {
        case "interrupted": return qsTr("Portal closed while it was copying them. They are still in the old folder, and nothing was removed.")
        case "working": return SyncedFolders.undoing ? qsTr("Removing the copy. Your instances stay where they were.")
                                                     : qsTr("Portal copies every file, compares the copy with the original, and only then starts using it. Nothing is removed from the old folder.")
        case "moved": return qsTr("Portal uses the new folder from now on. The old copy is still there: remove it once you have seen that everything is in place.")
        case "removing": return qsTr("Only files that haven't changed since Portal copied them are removed.")
        case "failed": return qsTr("%1 Your instances are still in the old folder, and nothing was removed.").arg(SyncedFolders.error)
        default: return qsTr("%1 uploads files while the game is still writing them. That can damage worlds, bring back old versions of files, and slow the game down. A folder that stays on this PC is the safe place for them.").arg(service)
        }
    }

    onOpened: {
        dontAsk.checked = false
        const first = primary.visible ? primary : secondary
        first.forceActiveFocus()
    }
    // Closed with the X or Escape: the same as Not now.
    onClosed: {
        if (stage === "ask")
            SyncedFolders.dismiss(dontAsk.checked)
    }

    // Where they are and where they go.
    Rectangle {
        width: parent.width
        height: places.height + 20
        radius: Theme.radius
        color: Theme.sunken
        border.width: 1
        border.color: Theme.line

        Column {
            id: places
            x: 12
            y: 10
            width: parent.width - 24
            spacing: 8

            Column {
                width: parent.width
                spacing: 2

                Label {
                    text: dialog.shownStage === "moved" || dialog.shownStage === "removing" ? qsTr("Old copy") : qsTr("Now")
                    role: "small"
                    color: Theme.textDim
                }
                Label {
                    objectName: "syncedFrom"
                    width: parent.width
                    text: SyncedFolders.from
                    font.family: Theme.fontMono
                    font.pixelSize: 12
                    elide: Text.ElideMiddle
                }
            }
            Rectangle {
                width: parent.width
                height: 1
                color: Theme.line
            }
            Item {
                width: parent.width
                height: Math.max(target.height, change.visible ? change.height : 0)

                Column {
                    id: target
                    width: parent.width - (change.visible ? change.width + 10 : 0)
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Label {
                        text: dialog.shownStage === "moved" || dialog.shownStage === "removing" ? qsTr("In use") : qsTr("New folder")
                        role: "small"
                        color: Theme.textDim
                    }
                    Label {
                        objectName: "syncedTo"
                        width: parent.width
                        text: SyncedFolders.to.length > 0 ? SyncedFolders.to : SyncedFolders.looking ? qsTr("Looking for a place") : qsTr("None picked yet")
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                        color: SyncedFolders.to.length > 0 ? Theme.text : Theme.textMuted
                        elide: Text.ElideMiddle
                    }
                }
                Button {
                    id: change
                    objectName: "syncedChoose"
                    visible: dialog.shownStage === "ask"
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    variant: "ghost"
                    size: "sm"
                    iconName: "folder-open"
                    text: qsTr("Change")
                    tip: qsTr("Pick another folder on this PC")
                    onClicked: SyncedFolders.chooseTarget()
                }
            }
        }
    }

    SettingsNote {
        visible: dialog.shownStage === "ask" && SyncedFolders.problem.length > 0 && !SyncedFolders.looking
        tone: "warning"
        text: SyncedFolders.problem
    }

    // How far it is.
    Column {
        visible: dialog.shownStage === "working" || dialog.shownStage === "removing"
        width: parent.width
        spacing: 8

        ProgressBar {
            width: parent.width
            indeterminate: SyncedFolders.undoing || SyncedFolders.totalBytes <= 0
            value: SyncedFolders.progress
        }
        Label {
            objectName: "syncedProgress"
            width: parent.width
            role: "small"
            color: Theme.textMuted
            text: {
                if (SyncedFolders.undoing)
                    return qsTr("Removing what was copied so far")
                // Before the sizes are known there is nothing to say "of".
                if (SyncedFolders.totalBytes <= 0)
                    return qsTr("Counting files")
                const done = SettingsText.bytes(Math.max(0, SyncedFolders.doneBytes))
                const all = SettingsText.bytes(SyncedFolders.totalBytes)
                switch (SyncedFolders.step) {
                case "copying": return qsTr("Copying, %1 of %2").arg(done).arg(all)
                case "checking": return qsTr("Comparing the copy with the original, %1 of %2").arg(done).arg(all)
                case "removing": return qsTr("Removing, %1 of %2").arg(done).arg(all)
                default: return qsTr("Counting files")
                }
            }
        }
    }

    Label {
        visible: dialog.shownStage === "ask"
        width: parent.width
        role: "small"
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        lineHeight: 1.3
        text: qsTr("After the move %1 no longer keeps a copy of your worlds. Back up the ones you care about yourself.").arg(dialog.service)
    }

    CheckBox {
        id: dontAsk
        objectName: "syncedDontAsk"
        visible: dialog.shownStage === "ask"
        width: parent.width
        text: qsTr("Don't ask again for this folder")
    }

    actions: [
        Button {
            id: secondary
            objectName: "syncedSecondary"
            enabled: !SyncedFolders.undoing
            text: {
                switch (dialog.shownStage) {
                case "interrupted":
                case "failed": return qsTr("Undo the copy")
                case "working": return qsTr("Stop and undo")
                case "removing": return qsTr("Stop")
                case "moved": return qsTr("Keep the old copy")
                default: return qsTr("Not now")
                }
            }
            busy: SyncedFolders.undoing
            onClicked: {
                switch (dialog.stage) {
                case "interrupted":
                case "failed": SyncedFolders.undo(); break
                case "working":
                case "removing": SyncedFolders.cancel(); break
                case "moved": SyncedFolders.keepOld(); break
                case "ask": dialog.close(); break
                }
            }
        },
        Button {
            id: primary
            objectName: "syncedPrimary"
            visible: !dialog.busy
            variant: dialog.shownStage === "moved" ? "danger" : "primary"
            iconName: dialog.shownStage === "moved" ? "trash-2" : ""
            enabled: dialog.shownStage !== "ask" || (SyncedFolders.to.length > 0 && SyncedFolders.problem.length === 0 && !SyncedFolders.looking)
            text: {
                switch (dialog.shownStage) {
                case "interrupted": return qsTr("Continue")
                case "failed": return qsTr("Try again")
                case "moved": return qsTr("Remove the old copy")
                default: return qsTr("Move them")
                }
            }
            onClicked: {
                if (dialog.stage === "moved")
                    SyncedFolders.removeOld()
                else
                    SyncedFolders.start()
            }
        }
    ]
}
