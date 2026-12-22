import QtQuick
import Portal
import Portal.Backend

// Writes the instance out as a file: a zip of everything for another PC, or a
// pack for Modrinth or CurseForge. The place to save it is asked last, with
// the system's own file dialog.
Dialog {
    id: dialog

    property var instance: null
    property var transfer: null

    property string format: "zip"
    property string done: ""
    // What stayed on this PC, in a sentence. Empty when nothing did.
    property string stayed: ""
    // Where to save, once chosen, while something private still has to be looked at.
    property string chosenFile: ""
    readonly property bool working: transfer !== null && transfer.busy === "export"
    readonly property bool pack: format !== "zip"
    readonly property bool ready: !pack || (packName.text.trim().length > 0 && packVersion.text.trim().length > 0)

    function show(inst) {
        instance = inst
        done = ""
        stayed = ""
        chosenFile = ""
        problem.text = ""
        format = "zip"
        const d = transfer.exportDefaults
        packName.text = d.name || ""
        packVersion.text = d.version || ""
        packSummary.text = d.summary || ""
        packAuthor.text = d.author || ""
        transfer.forgetFiles()
        resetChoices()
        playtime.checked = true
        picker.startOver(false)
        open()
    }

    // A backup carries everything; a pack for other people leaves your worlds and settings at home.
    function resetChoices() {
        const state = pack ? Qt.Unchecked : Qt.Checked
        worlds.checkState = state
        screenshots.checkState = state
        settings.checkState = state
    }

    function lookAtFiles() {
        transfer.lookAtFiles(format)
        picker.setGroups(["worlds", "backups"], worlds.checkState !== Qt.Unchecked)
        picker.setGroups(["screenshots"], screenshots.checkState !== Qt.Unchecked)
        picker.setGroups(["settings"], settings.checkState !== Qt.Unchecked)
    }

    function choices() {
        return {
            name: packName.text,
            version: packVersion.text,
            summary: packSummary.text,
            author: packAuthor.text,
            // Partly ticked is a yes: the files that were unticked stay out by themselves.
            worlds: worlds.checkState !== Qt.Unchecked,
            screenshots: screenshots.checkState !== Qt.Unchecked,
            settings: settings.checkState !== Qt.Unchecked,
            playtime: playtime.checked
        }
    }

    // Scripted runs name the file themselves; a person is asked.
    function start(file) {
        problem.text = ""
        if (file || chosenFile)
            exportTo(file || chosenFile)
        else
            transfer.chooseFile(format)
    }

    function exportTo(file) {
        privacy.stop()
        chosenFile = file
        transfer.exportTo(format, file, choices())
    }

    // Looked at again a moment after what goes in has changed.
    Timer {
        id: privacy
        interval: 300
        onTriggered: if (dialog.visible && !dialog.working && dialog.done.length === 0) dialog.transfer.lookForSecrets(dialog.format, dialog.choices())
    }

    onFormatChanged: {
        chosenFile = ""
        if (transfer)
            transfer.forgetFiles()
        resetChoices()
        picker.startOver(true)
        privacy.restart()
    }
    // A big instance is a long list, and nobody needs it any more.
    onClosed: {
        privacy.stop()
        picker.startOver(false)
        transfer.forgetFiles()
    }

    Connections {
        target: dialog.transfer ? dialog.transfer.files : null
        function onChoiceChanged() {
            picker.follow(worlds, ["worlds", "backups"])
            picker.follow(screenshots, ["screenshots"])
            picker.follow(settings, ["settings"])
            privacy.restart()
        }
    }

    Connections {
        target: dialog.transfer
        enabled: dialog.visible
        function onFileChosen(format, file) {
            dialog.exportTo(file)
        }
        function onExported(file, stayed) {
            dialog.chosenFile = ""
            dialog.stayed = stayed
            dialog.done = file
        }
        function onFailed(reason) {
            dialog.chosenFile = ""
            problem.text = reason
        }
    }

    objectName: "exportDialog"
    width: Math.min(520, (parent ? parent.width : 520) - 48)
    // It grows downward from where it opened, so the link that opens the list of files stays under
    // the pointer. The top leaves room for that list, and holds once the dialog is in; it moves up
    // only when the window runs out below.
    property real openTop: -1
    y: parent ? Math.max(24, Math.min(openTop >= 0 ? openTop : Math.round((parent.height - height - picker.room) / 2), parent.height - 24 - height)) : 0
    onAboutToShow: openTop = -1
    onOpened: {
        openTop = y
        privacy.restart()
    }
    title: instance ? qsTr("Export %1").arg(instance.name) : ""
    subtitle: done.length > 0 ? "" : qsTr("Logs, crash reports and caches are always left out.")
    dismissable: !working

    Column {
        visible: dialog.done.length === 0
        width: parent.width
        spacing: 14

        Segmented {
            objectName: "exportFormat"
            enabled: !dialog.working
            value: dialog.format
            options: [
                { value: "zip", label: qsTr("Portal zip"), tip: qsTr("Everything, for moving to another PC or keeping a backup") },
                { value: "mrpack", label: qsTr("Modrinth pack"), tip: qsTr("A .mrpack that Modrinth and other launchers can open") },
                { value: "curseforge", label: qsTr("CurseForge pack"), tip: qsTr("A zip in CurseForge's pack format") }
            ].filter(o => o.value !== "curseforge" || (dialog.transfer !== null && dialog.transfer.curseForgeAllowed))
            onPicked: value => dialog.format = value
        }
        Label {
            width: parent.width
            text: dialog.format === "zip" ? qsTr("A copy of the whole instance in one file. Import it on another PC and it is the same instance.")
                : dialog.format === "mrpack" ? qsTr("Mods from Modrinth are listed by where they come from, everything else is packed in. Anyone can import it.")
                : qsTr("Mods from CurseForge are listed by where they come from, everything else is packed in.")
            role: "small"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }

        Column {
            visible: dialog.pack
            width: parent.width
            spacing: 10

            Row {
                width: parent.width
                spacing: 12

                Column {
                    width: (parent.width - 12) * 0.64
                    spacing: 6

                    Label {
                        text: qsTr("Pack name")
                        role: "caption"
                        color: Theme.textMuted
                    }
                    TextField {
                        id: packName
                        objectName: "exportName"
                        width: parent.width
                        enabled: !dialog.working
                        invalid: dialog.pack && text.trim().length === 0
                        Accessible.name: qsTr("Pack name")
                    }
                }
                Column {
                    width: (parent.width - 12) * 0.36
                    spacing: 6

                    Label {
                        text: qsTr("Version")
                        role: "caption"
                        color: Theme.textMuted
                    }
                    TextField {
                        id: packVersion
                        width: parent.width
                        enabled: !dialog.working
                        invalid: dialog.pack && text.trim().length === 0
                        Accessible.name: qsTr("Pack version")
                    }
                }
            }
            Column {
                visible: dialog.format === "mrpack"
                width: parent.width
                spacing: 6

                Label {
                    text: qsTr("Summary")
                    role: "caption"
                    color: Theme.textMuted
                }
                TextField {
                    id: packSummary
                    width: parent.width
                    enabled: !dialog.working
                    placeholderText: qsTr("One line about the pack, optional")
                    Accessible.name: qsTr("Summary")
                }
            }
            Column {
                visible: dialog.format === "curseforge"
                width: parent.width
                spacing: 6

                Label {
                    text: qsTr("Author")
                    role: "caption"
                    color: Theme.textMuted
                }
                TextField {
                    id: packAuthor
                    width: parent.width
                    enabled: !dialog.working
                    placeholderText: qsTr("Optional")
                    Accessible.name: qsTr("Author")
                }
            }
        }

        Column {
            width: parent.width
            spacing: 8

            Label {
                text: qsTr("Also include")
                role: "caption"
                color: Theme.textMuted
            }
            CheckBox {
                id: worlds
                objectName: "exportWorlds"
                enabled: !dialog.working
                tristate: true
                text: qsTr("Worlds and their backups")
                nextCheckState: () => worlds.checkState === Qt.Checked ? Qt.Unchecked : Qt.Checked
                onClicked: picker.setGroups(["worlds", "backups"], checkState === Qt.Checked)
                onCheckStateChanged: privacy.restart()
            }
            CheckBox {
                id: screenshots
                enabled: !dialog.working
                tristate: true
                text: qsTr("Screenshots")
                nextCheckState: () => screenshots.checkState === Qt.Checked ? Qt.Unchecked : Qt.Checked
                onClicked: picker.setGroups(["screenshots"], checkState === Qt.Checked)
                onCheckStateChanged: privacy.restart()
            }
            CheckBox {
                id: settings
                enabled: !dialog.working
                tristate: true
                text: qsTr("Your game settings and server list")
                nextCheckState: () => settings.checkState === Qt.Checked ? Qt.Unchecked : Qt.Checked
                onClicked: picker.setGroups(["settings"], checkState === Qt.Checked)
                onCheckStateChanged: privacy.restart()
            }
            Column {
                visible: !dialog.pack
                width: parent.width

                CheckBox {
                    id: playtime
                    objectName: "exportPlaytime"
                    enabled: !dialog.working
                    checked: true
                    text: qsTr("Play time")
                    Accessible.description: playtimeNote.text
                }
                Label {
                    id: playtimeNote
                    x: playtime.indicator.width + playtime.spacing
                    width: parent.width - x
                    text: qsTr("The hours Portal counted for this instance.")
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    Accessible.ignored: true
                }
            }
        }

        ExportFiles {
            id: picker
            width: parent.width
            enabled: !dialog.working
            files: dialog.transfer ? dialog.transfer.files : null
            onWanted: dialog.lookAtFiles()
        }

        ExportPrivate {
            objectName: "exportPrivate"
            width: parent.width
            enabled: !dialog.working
            secrets: dialog.transfer ? dialog.transfer.secrets : null
            asking: dialog.chosenFile.length > 0 && !dialog.working
        }

        Column {
            visible: dialog.working
            width: parent.width
            spacing: 7

            Label {
                width: parent.width
                text: dialog.transfer && dialog.transfer.stage.length > 0 ? dialog.transfer.stage : qsTr("Packing the files")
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
            objectName: "exportProblem"
            visible: text.length > 0 && !dialog.working
            width: parent.width
            color: Theme.danger
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
    }

    Row {
        visible: dialog.done.length > 0
        width: parent.width
        spacing: 12

        Icon {
            y: 2
            name: "circle-check"
            size: 20
            color: Theme.positive
        }
        Column {
            width: parent.width - 32
            spacing: 3

            Label {
                text: qsTr("Exported")
                role: "strong"
            }
            Label {
                width: parent.width
                text: dialog.done
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WrapAnywhere
                elide: Text.ElideNone
            }
            Label {
                objectName: "exportStayed"
                visible: dialog.stayed.length > 0
                width: parent.width
                text: dialog.stayed
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
        }
    }

    actions: [
        Button {
            visible: dialog.done.length === 0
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
            objectName: "exportConfirm"
            visible: dialog.done.length === 0
            variant: "primary"
            text: dialog.chosenFile.length > 0 ? qsTr("Export") : qsTr("Choose where to save")
            trailingIconName: "arrow-right"
            enabled: dialog.ready
            busy: dialog.working
            onClicked: dialog.start("")
        },
        Button {
            visible: dialog.done.length > 0
            variant: "ghost"
            iconName: "folder-open"
            text: qsTr("Show in folder")
            onClicked: dialog.transfer.reveal(dialog.done)
        },
        Button {
            visible: dialog.done.length > 0
            variant: "primary"
            text: qsTr("Done")
            onClicked: dialog.close()
        }
    ]
}
