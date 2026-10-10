import QtQuick
import Portal
import Portal.Backend

// Makes a copy of the instance: a name, and what comes along.
Dialog {
    id: dialog

    property var instance: null
    property var transfer: null

    readonly property bool working: transfer !== null && transfer.busy === "copy"

    signal copied(var made)

    function show(inst) {
        instance = inst
        nameField.text = transfer.copyName()
        worlds.checked = true
        playtime.checked = false
        open()
    }

    function submit() {
        if (working || nameField.text.trim().length === 0)
            return
        transfer.duplicate(nameField.text, {
            worlds: worlds.checked,
            playtime: playtime.checked,
            screenshots: worlds.checked
        })
    }

    Connections {
        target: dialog.transfer
        enabled: dialog.visible
        function onCopied(made) {
            dialog.close()
            dialog.copied(made)
        }
        function onFailed(reason) {
            problem.text = reason
        }
    }

    objectName: "duplicateDialog"
    title: instance ? qsTr("Duplicate %1").arg(instance.name) : ""
    subtitle: qsTr("The copy gets the same mods, packs and settings, and is yours to change without touching this one.")
    dismissable: !working
    onOpened: {
        problem.text = ""
        nameField.forceActiveFocus()
        nameField.selectAll()
    }

    Column {
        width: parent.width
        spacing: 14

        Column {
            width: parent.width
            spacing: 6

            Label {
                text: qsTr("Name")
                role: "caption"
                color: Theme.textMuted
            }
            TextField {
                id: nameField
                objectName: "duplicateName"
                width: parent.width
                enabled: !dialog.working
                invalid: text.trim().length === 0
                onAccepted: dialog.submit()
                Accessible.name: qsTr("Name of the copy")
            }
        }
        Column {
            width: parent.width
            spacing: 8

            CheckBox {
                id: worlds
                objectName: "duplicateWorlds"
                enabled: !dialog.working
                text: qsTr("Copy the worlds and screenshots too")
            }
            CheckBox {
                id: playtime
                enabled: !dialog.working
                text: qsTr("Keep the playtime count")
            }
        }
        Column {
            visible: dialog.working
            width: parent.width
            spacing: 7

            Label {
                width: parent.width
                text: dialog.transfer && dialog.transfer.stage.length > 0 ? dialog.transfer.stage : qsTr("Copying the files")
                role: "small"
                color: Theme.textMuted
            }
            ProgressBar {
                width: parent.width
                value: dialog.transfer ? dialog.transfer.progress : 0
                indeterminate: dialog.transfer !== null && dialog.transfer.progress <= 0
            }
        }
        Label {
            id: problem
            visible: text.length > 0 && !dialog.working
            width: parent.width
            color: Theme.danger
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
    }

    actions: [
        Button {
            variant: "ghost"
            text: qsTr("Cancel")
            onClicked: {
                if (dialog.working)
                    dialog.transfer.cancel()
                else
                    dialog.close()
            }
        },
        Button {
            objectName: "duplicateConfirm"
            variant: "primary"
            text: qsTr("Duplicate")
            enabled: nameField.text.trim().length > 0
            busy: dialog.working
            onClicked: dialog.submit()
        }
    ]
}
