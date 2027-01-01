import QtQuick
import Portal
import Portal.Backend

// Exporting an instance: as a whole, for this launcher and its relatives, or as
// a pack for Modrinth or CurseForge. Asks what to call it and which of the big
// folders come along, then where to save it.
Dialog {
    id: dialog

    property var instance: null
    property var defaults: ({})
    property string format: "zip"
    property bool optionalFiles: true
    property string error: ""
    // Where to save, once chosen, while something private still has to be looked at.
    property string chosenFile: ""

    readonly property bool pack: format !== "zip"
    readonly property bool busy: LibraryJobs.exporting
    readonly property var formats: defaults.formats || []
    readonly property var chosenFormat: formats.find(f => f.key === format) || null
    // For a server: what only players need stays out. A Modrinth pack says so of each mod in its own list instead.
    readonly property bool forServer: server.checked && format !== "mrpack"
    readonly property var serverMods: LibraryJobs.serverMods
    readonly property bool canExport: !busy && (!forServer || (serverMods.state !== "reading" && picker.ready)) && instance !== null && (!pack || (nameField.text.trim().length > 0 && versionField.text.trim().length > 0))

    function show(target) {
        instance = target
        defaults = LibraryJobs.exportDefaults(target)
        open()
    }

    title: instance ? qsTr("Export %1").arg(instance.name) : qsTr("Export")
    subtitle: format === "zip" ? qsTr("Everything in one zip that Portal, Prism and MultiMC can import.")
            : format === "mrpack" ? qsTr("A Modrinth pack. Mods are listed as links, everything else is included in the file.")
            : qsTr("A CurseForge pack. Mods are listed as links, everything else is included in the file.")
    width: Math.min(560, roomWide - 48)
    dismissable: !busy

    // It grows downward from where it opened, so the link that opens the list of files stays under
    // the pointer. The top leaves room for that list, and holds once the dialog is in; it moves up
    // only when the window runs out below.
    property real openTop: -1
    y: Math.max(24, Math.min(openTop >= 0 ? openTop : Math.round((roomHigh - height - picker.room) / 2), roomHigh - 24 - height))
    onOpened: {
        openTop = y
        privacy.restart()
    }

    onAboutToShow: {
        error = ""
        chosenFile = ""
        format = "zip"
        LibraryJobs.forgetFiles()
        resetChoices()
        playtime.checked = true
        picker.startOver(false)
        optionalFiles = defaults.optionalFiles !== false
        nameField.text = defaults.name || ""
        versionField.text = defaults.version || ""
        summaryField.text = defaults.summary || ""
        authorField.text = defaults.author || ""
        openTop = -1
    }
    // Looked at again a moment after what goes in has changed.
    Timer {
        id: privacy
        interval: 300
        onTriggered: if (dialog.visible && !dialog.busy) LibraryJobs.lookForSecrets(dialog.instance, dialog.spec(""))
    }
    onFormatChanged: {
        chosenFile = ""
        LibraryJobs.forgetFiles()
        resetChoices()
        picker.startOver(true)
        privacy.restart()
    }
    // A big instance is a long list, and nobody needs it any more.
    onClosed: {
        privacy.stop()
        picker.startOver(false)
        LibraryJobs.forgetFiles()
    }

    // The whole instance is everything; a pack is for other people, so what is yours stays home unless asked for.
    function resetChoices() {
        // Asked of the format itself: while the choice changes, `pack` can still say what was chosen before.
        const state = format === "zip" ? Qt.Checked : Qt.Unchecked
        worlds.checkState = state
        screenshots.checkState = state
        backups.checkState = state
        settings.checkState = state
        server.checked = false
    }

    // The worlds stay as they are ticked: a server can have one, and often that is the point.
    function sortForServer() {
        if (server.checked) {
            LibraryJobs.lookAtMods(instance)
            picker.take()
            screenshots.checkState = Qt.Unchecked
            settings.checkState = Qt.Unchecked
            backups.checkState = Qt.Unchecked
            playtime.checked = false
            picker.setGroups(["screenshots", "settings", "backups"], false)
        }
        picker.setGroups(["players", "looks"], !server.checked)
    }

    function named(mods) {
        const first = mods.slice(0, 6).join(", ")
        return mods.length > 6 ? qsTr("%1 and %2 more").arg(first).arg(mods.length - 6) : first
    }

    function lookAtFiles() {
        LibraryJobs.lookAtFiles(instance, format)
        picker.setGroups(["worlds"], worlds.checkState !== Qt.Unchecked)
        picker.setGroups(["screenshots"], screenshots.checkState !== Qt.Unchecked)
        picker.setGroups(["backups"], backups.checkState !== Qt.Unchecked)
        picker.setGroups(["settings"], settings.checkState !== Qt.Unchecked)
        picker.setGroups(["players", "looks"], !forServer)
    }

    Connections {
        target: LibraryJobs
        enabled: dialog.visible
        function onServerModsChanged() {
            if (dialog.forServer && dialog.serverMods.state === "done")
                picker.setGroups(["players"], false)
        }
    }

    Connections {
        target: LibraryJobs.files
        enabled: dialog.visible
        function onChoiceChanged() {
            picker.follow(worlds, ["worlds"])
            picker.follow(screenshots, ["screenshots"])
            picker.follow(backups, ["backups"])
            picker.follow(settings, ["settings"])
            privacy.restart()
        }
    }

    function submit() {
        if (!canExport)
            return
        error = ""
        const output = chosenFile.length > 0 ? chosenFile : LibraryJobs.chooseExportFile(instance, format, nameField.text.trim() + (pack ? " " + versionField.text.trim() : ""))
        if (output.length === 0)
            return
        privacy.stop()
        chosenFile = output
        LibraryJobs.exportInstance(instance, spec(output))
    }

    function spec(output) {
        return {
            format: format,
            output: output,
            name: nameField.text.trim(),
            version: versionField.text.trim(),
            summary: summaryField.text.trim(),
            author: authorField.text.trim(),
            optionalFiles: optionalFiles,
            // Partly ticked is a yes: the files that were unticked stay out by themselves.
            worlds: worlds.checkState !== Qt.Unchecked,
            screenshots: screenshots.checkState !== Qt.Unchecked,
            backups: backups.checkState !== Qt.Unchecked,
            settings: settings.checkState !== Qt.Unchecked,
            playtime: playtime.checked
        }
    }

    Connections {
        target: LibraryJobs
        enabled: dialog.visible

        function onExported(name, path) {
            dialog.close()
        }
        function onExportFailed(name, reason) {
            dialog.chosenFile = ""
            // Without a reason it was stopped by the person, who knows.
            dialog.error = reason
        }
    }

    Column {
        width: parent.width
        spacing: 6

        Label {
            text: qsTr("Export as")
            role: "caption"
            color: Theme.textMuted
        }
        Flow {
            width: parent.width
            spacing: 6

            Repeater {
                model: dialog.formats

                Chip {
                    required property var modelData
                    objectName: "exportFormat-" + modelData.key
                    quiet: true
                    text: modelData.label
                    enabled: modelData.available && !dialog.busy
                    opacity: modelData.available ? 1 : 0.4
                    checked: dialog.format === modelData.key
                    onClicked: dialog.format = modelData.key
                }
            }
        }
        Label {
            readonly property var blocked: dialog.formats.find(f => !f.available) || null
            visible: blocked !== null
            width: parent.width
            text: blocked ? blocked.why : ""
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
    }

    Row {
        visible: dialog.pack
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
                id: nameField
                objectName: "exportName"
                width: parent.width
                enabled: !dialog.busy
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
                id: versionField
                objectName: "exportVersion"
                width: parent.width
                enabled: !dialog.busy
                placeholderText: "1.0.0"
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
            id: summaryField
            width: parent.width
            enabled: !dialog.busy
            placeholderText: qsTr("One line about the pack (optional)")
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
            id: authorField
            width: parent.width
            enabled: !dialog.busy
            placeholderText: qsTr("Who made the pack (optional)")
        }
    }

    Column {
        width: parent.width
        spacing: 8

        Label {
            text: qsTr("What to include")
            role: "caption"
            color: Theme.textMuted
        }
        CheckBox {
            width: Math.min(implicitWidth, parent.width)
            id: worlds
            objectName: "exportWorlds"
            enabled: !dialog.busy
            tristate: true
            text: qsTr("Worlds")
            nextCheckState: () => worlds.checkState === Qt.Checked ? Qt.Unchecked : Qt.Checked
            onClicked: picker.setGroups(["worlds"], checkState === Qt.Checked)
            onCheckStateChanged: privacy.restart()
        }
        CheckBox {
            width: Math.min(implicitWidth, parent.width)
            id: screenshots
            enabled: !dialog.busy
            tristate: true
            text: qsTr("Screenshots")
            nextCheckState: () => screenshots.checkState === Qt.Checked ? Qt.Unchecked : Qt.Checked
            onClicked: picker.setGroups(["screenshots"], checkState === Qt.Checked)
            onCheckStateChanged: privacy.restart()
        }
        CheckBox {
            width: Math.min(implicitWidth, parent.width)
            id: backups
            enabled: !dialog.busy
            visible: !dialog.pack
            tristate: true
            text: qsTr("World backups")
            nextCheckState: () => backups.checkState === Qt.Checked ? Qt.Unchecked : Qt.Checked
            onClicked: picker.setGroups(["backups"], checkState === Qt.Checked)
            onCheckStateChanged: privacy.restart()
        }
        CheckBox {
            id: settings
            objectName: "exportSettings"
            enabled: !dialog.busy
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
                width: Math.min(implicitWidth, parent.width)
                id: playtime
                objectName: "exportPlaytime"
                text: qsTr("Play time")
                enabled: !dialog.busy
                checked: true
                Accessible.description: playtimeNote.text
            }
            Label {
                id: playtimeNote
                x: playtime.indicator.width + playtime.spacing
                width: parent.width - x
                text: qsTr("Include a record of this instance’s hours. Importing it won’t add hours to a profile.")
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                Accessible.ignored: true
            }
        }
        CheckBox {
            width: Math.min(implicitWidth, parent.width)
            visible: dialog.pack
            text: qsTr("List switched-off mods as optional")
            enabled: !dialog.busy
            checked: dialog.optionalFiles
            onToggled: dialog.optionalFiles = checked
        }
        Column {
            visible: dialog.instance !== null && dialog.instance.loader.length > 0 && dialog.instance.loader !== "Vanilla"
            width: parent.width
            spacing: 3

            CheckBox {
                id: server
                objectName: "exportServer"
                visible: dialog.format !== "mrpack"
                width: Math.min(implicitWidth, parent.width)
                enabled: !dialog.busy
                text: qsTr("For a server: leave out what only players need")
                onToggled: dialog.sortForServer()
            }
            Label {
                objectName: "exportServerNote"
                visible: text.length > 0
                x: server.visible ? server.indicator.width + server.spacing : 0
                width: parent.width - x
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.3
                text: {
                    if (dialog.format === "mrpack")
                        return qsTr("Mods that only players need are marked, so a server that installs this pack skips them.")
                    if (!server.checked)
                        return ""
                    if (dialog.serverMods.state === "reading")
                        return qsTr("Reading the mods")
                    const left = dialog.serverMods.left || []
                    const unsure = dialog.serverMods.unsure || []
                    const parts = [left.length > 0 ? qsTr("%Ln mods stay out: %1.", "", left.length).arg(dialog.named(left)) : qsTr("No mod says that only players need it."),
                                   qsTr("Resource packs and shaders stay out too.")]
                    if (unsure.length > 0)
                        parts.push(qsTr("Not certain, so they stay in: %1. If the server doesn't start, try it without them.").arg(dialog.named(unsure)))
                    return parts.join("\n")
                }
            }
        }
        Label {
            width: parent.width
            text: dialog.forServer ? qsTr("The other mods and the configs are included. Logs, crash reports and caches aren't.") : qsTr("Mods, resource packs, shaders and configs are included too. Logs, crash reports and caches aren't.")
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
    }

    ExportFiles {
        id: picker
        width: parent.width
        enabled: !dialog.busy
        files: LibraryJobs.files
        onWanted: dialog.lookAtFiles()
    }

    ExportPrivate {
        objectName: "exportPrivate"
        width: parent.width
        enabled: !dialog.busy
        secrets: LibraryJobs.secrets
        asking: dialog.chosenFile.length > 0 && !dialog.busy
    }

    Column {
        visible: dialog.busy
        width: parent.width
        spacing: 6

        ProgressBar {
            width: parent.width
            indeterminate: LibraryJobs.exportProgress < 0
            value: Math.max(0, LibraryJobs.exportProgress)
        }
        Label {
            width: parent.width
            text: LibraryJobs.exportStage
            role: "small"
            color: Theme.textMuted
        }
    }

    Label {
        visible: dialog.error.length > 0
        width: parent.width
        text: dialog.error
        role: "small"
        color: Theme.danger
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }

    actions: [
        Button {
            text: dialog.busy ? qsTr("Stop") : qsTr("Cancel")
            onClicked: dialog.busy ? LibraryJobs.cancelExport() : dialog.close()
        },
        Button {
            objectName: "exportConfirm"
            variant: "primary"
            iconName: "package"
            text: dialog.chosenFile.length > 0 ? qsTr("Export") : qsTr("Choose where to save")
            busy: dialog.busy
            enabled: dialog.canExport
            onClicked: dialog.submit()
        }
    ]
}
