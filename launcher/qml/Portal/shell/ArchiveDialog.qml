import QtQuick
import Portal
import Portal.Backend
import "../settings/SettingsText.js" as SettingsText

// Before instances are put away: what the archive takes, what it really gives back, where it goes, and whether the
// original goes to the recycle bin or for good. Working that out reads the instances and asks the sites which mods
// they still have, so the numbers come a moment after the question.
Dialog {
    id: dialog

    property var ids: []
    property string name: ""
    // Empty: Portal's own folder.
    property string folder: ""
    // What it comes to, once known.
    property var plan: null

    readonly property bool windows: Qt.platform.os === "windows"
    readonly property bool several: ids.length > 1
    readonly property int count: plan ? plan.ids.length : 0
    // One after the other, each original gone before the next begins, needs less at a time.
    readonly property bool room: plan !== null && (freeNow.checked ? plan.roomOneByOne : plan.room)

    function ask(instanceIds) {
        ids = instanceIds
        const only = Library.byId(ids[0])
        name = only ? only.name : ""
        folder = ""
        freeNow.checked = false
        look()
        open()
    }

    function look() {
        plan = null
        Storage.planArchive(ids, folder)
    }

    function pickFolder() {
        const to = Storage.pickArchiveFolder(plan ? plan.folder : folder)
        if (to.length === 0)
            return
        folder = to
        look()
    }

    Connections {
        target: Storage
        enabled: dialog.visible
        function onArchivePlanned(plan) {
            dialog.plan = plan
        }
    }
    onClosed: Storage.dropPlan()

    objectName: "archiveDialog"
    width: Math.min(540, roomWide - 48)
    title: several ? qsTr("Archive %Ln instances?", "", ids.length) : qsTr("Archive \"%1\"?").arg(name)
    subtitle: several ? qsTr("Each goes into a file of its own, with its worlds, mods, screenshots and settings, and leaves your library. Restore brings it back.")
                      : qsTr("It goes into one file with its worlds, mods, screenshots and settings, and leaves your library. Restore brings it back.")
    onOpened: cancel.forceActiveFocus()

    // One fact with its name before it.
    component Fact: Item {
        id: fact
        property string label
        property string value
        property alias side: sideSlot.data

        width: parent ? parent.width : 0
        height: Math.max(valueText.height, sideSlot.height)
        Accessible.role: Accessible.StaticText
        Accessible.name: label + ": " + value

        Label {
            id: labelText
            width: 130
            text: fact.label
            role: "small"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        Label {
            id: valueText
            x: 142
            width: parent.width - x - (sideSlot.width > 0 ? sideSlot.width + 12 : 0)
            text: fact.value
            role: "small"
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
        Row {
            id: sideSlot
            anchors.right: parent.right
        }
    }

    Row {
        visible: dialog.plan === null
        spacing: 10

        Spinner {
            running: dialog.visible && dialog.plan === null
            anchors.verticalCenter: parent.verticalCenter
            size: 16
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Working out how much room it needs and frees")
            role: "small"
            color: Theme.textMuted
        }
    }

    Rectangle {
        visible: dialog.count > 0
        width: parent.width
        height: facts.height + 28
        radius: Theme.radius
        color: Theme.sunken
        border.width: 1
        border.color: Theme.line

        Column {
            id: facts
            x: 14
            y: 14
            width: parent.width - 28
            spacing: 12

            Fact {
                objectName: "archiveFrees"
                label: qsTr("Frees")
                value: {
                    if (dialog.count === 0)
                        return ""
                    if (dialog.plan.frees < 1e6)
                        return dialog.plan.sameDrive ? qsTr("Perhaps only a little. Worlds pack hardly any tighter, and mods that other instances use stay where they are.")
                                                     : qsTr("Hardly anything. The mods in it are used by other instances too and stay where they are.")
                    const much = SettingsText.bytes(dialog.plan.frees)
                    if (freeNow.checked)
                        return qsTr("At least %1, right away").arg(much)
                    return dialog.windows ? qsTr("At least %1, once you empty the recycle bin").arg(much) : qsTr("At least %1, once you empty the trash").arg(much)
                }
            }
            Fact {
                objectName: "archiveNeeds"
                label: qsTr("The archive needs")
                value: {
                    if (dialog.count === 0)
                        return ""
                    const most = SettingsText.bytes(dialog.plan.needs)
                    return dialog.plan.drive.length > 0 ? qsTr("Up to %1 on %2, where %3 is free").arg(most).arg(dialog.plan.drive).arg(dialog.plan.freeBytes > 0 ? SettingsText.bytes(dialog.plan.freeBytes) : qsTr("nothing"))
                                                        : qsTr("Up to %1").arg(most)
                }
            }
            Fact {
                objectName: "archiveFolder"
                label: qsTr("It is kept in")
                value: dialog.count > 0 ? dialog.plan.folder : ""
                side: Button {
                    objectName: "archiveChooseFolder"
                    variant: "ghost"
                    size: "sm"
                    iconName: "folder-open"
                    text: qsTr("Change")
                    tip: qsTr("Another folder, or another drive")
                    onClicked: dialog.pickFolder()
                }
            }
        }
    }

    SettingsNote {
        objectName: "archiveNoRoom"
        visible: dialog.count > 0 && !dialog.room
        tone: "warning"
        text: qsTr("There is not enough room for the archive on that drive. Choose a folder on another drive, or free some room there first.")
        actionText: qsTr("Choose a folder")
        onTriggered: dialog.pickFolder()
    }
    SettingsNote {
        objectName: "archiveLeftOut"
        visible: dialog.count > 0 && dialog.plan.leftOut > 0
        iconName: "download"
        text: dialog.count > 0 ? qsTr("%Ln mods and packs (%1) stay out of the archive: Modrinth or CurseForge has the very same files. Restoring downloads them again.", "", dialog.plan.leftOut).arg(SettingsText.bytes(dialog.plan.leftOutBytes)) : ""
    }
    SettingsNote {
        visible: dialog.count > 0 && !dialog.plan.asked
        iconName: "wifi-off"
        text: qsTr("Modrinth and CurseForge could not be asked right now, so every mod goes into the archive. With a connection it can be smaller.")
    }
    Repeater {
        model: dialog.plan ? dialog.plan.refused : []

        SettingsNote {
            required property var modelData
            tone: "warning"
            text: qsTr("%1 stays in your library. %2").arg(modelData.name).arg(modelData.why)
        }
    }

    Column {
        visible: dialog.count > 0
        width: parent.width
        spacing: 4

        CheckBox {
            id: freeNow
            objectName: "archiveFreeNow"
            width: parent.width
            text: qsTr("Free the room right away")
            Accessible.description: freeNowDetail.text
        }
        Label {
            id: freeNowDetail
            x: 27
            width: parent.width - x
            role: "small"
            color: freeNow.checked ? Theme.danger : Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
            text: dialog.windows ? qsTr("The original is deleted for good instead of going to the recycle bin, once Portal has read the whole archive back and nothing is wrong with it. After that the archive is the only copy.")
                                 : qsTr("The original is deleted for good instead of going to the trash, once Portal has read the whole archive back and nothing is wrong with it. After that the archive is the only copy.")
        }
    }

    actions: [
        Button {
            id: cancel
            objectName: "archiveCancel"
            variant: "ghost"
            text: dialog.plan !== null && dialog.count === 0 ? qsTr("Close") : qsTr("Cancel")
            onClicked: dialog.close()
        },
        Button {
            objectName: "archiveGo"
            visible: dialog.plan === null || dialog.count > 0
            enabled: dialog.count > 0 && dialog.room
            variant: freeNow.checked ? "danger" : "primary"
            iconName: "archive"
            text: freeNow.checked ? qsTr("Archive and delete the original") : dialog.count > 1 ? qsTr("Archive %1").arg(dialog.count) : qsTr("Archive")
            onClicked: {
                const go = dialog.plan
                const now = freeNow.checked
                dialog.close()
                Storage.archiveAll(go.ids, dialog.folder, now)
            }
        }
    ]
}
