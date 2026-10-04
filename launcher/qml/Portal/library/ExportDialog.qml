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
    property bool worlds: true
    property bool screenshots: false
    property bool backups: false
    property bool optionalFiles: true
    property string error: ""

    readonly property bool pack: format !== "zip"
    readonly property bool busy: LibraryJobs.exporting
    readonly property var formats: defaults.formats || []
    readonly property var chosenFormat: formats.find(f => f.key === format) || null
    readonly property bool canExport: !busy && instance !== null && (!pack || (nameField.text.trim().length > 0 && versionField.text.trim().length > 0))

    function show(target) {
        instance = target
        defaults = LibraryJobs.exportDefaults(target)
        open()
    }

    title: instance ? qsTr("Export %1").arg(instance.name) : qsTr("Export")
    subtitle: format === "zip" ? qsTr("Everything in one zip that Portal, Prism and MultiMC can import.")
            : format === "mrpack" ? qsTr("A Modrinth pack: mods are listed by where they come from, the rest is packed in.")
            : qsTr("A CurseForge pack: mods are listed by where they come from, the rest is packed in.")
    width: Math.min(560, parent.width - 48)
    dismissable: !busy

    onAboutToShow: {
        error = ""
        format = "zip"
        worlds = true
        screenshots = false
        backups = false
        optionalFiles = defaults.optionalFiles !== false
        nameField.text = defaults.name || ""
        versionField.text = defaults.version || ""
        summaryField.text = defaults.summary || ""
        authorField.text = defaults.author || ""
    }
    // A pack is for other people, so worlds stay home unless asked for.
    onFormatChanged: worlds = format === "zip"

    function submit() {
        if (!canExport)
            return
        error = ""
        const output = LibraryJobs.chooseExportFile(instance, format, nameField.text.trim())
        if (output.length === 0)
            return
        LibraryJobs.exportInstance(instance, {
            format: format,
            output: output,
            name: nameField.text.trim(),
            version: versionField.text.trim(),
            summary: summaryField.text.trim(),
            author: authorField.text.trim(),
            optionalFiles: optionalFiles,
            worlds: worlds,
            screenshots: screenshots,
            backups: backups
        })
    }

    Connections {
        target: LibraryJobs
        enabled: dialog.visible

        function onExported(name, path) {
            dialog.close()
        }
        function onExportFailed(name, reason) {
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
        Row {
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
            text: qsTr("What comes along")
            role: "caption"
            color: Theme.textMuted
        }
        CheckBox {
            objectName: "exportWorlds"
            text: qsTr("Worlds")
            enabled: !dialog.busy
            checked: dialog.worlds
            onToggled: dialog.worlds = checked
        }
        CheckBox {
            text: qsTr("Screenshots")
            enabled: !dialog.busy
            checked: dialog.screenshots
            onToggled: dialog.screenshots = checked
        }
        CheckBox {
            visible: !dialog.pack
            text: qsTr("World backups and the snapshots kept before mod updates")
            enabled: !dialog.busy
            checked: dialog.backups
            onToggled: dialog.backups = checked
        }
        CheckBox {
            visible: dialog.pack
            text: qsTr("List switched-off mods as optional")
            enabled: !dialog.busy
            checked: dialog.optionalFiles
            onToggled: dialog.optionalFiles = checked
        }
        Label {
            width: parent.width
            text: qsTr("Mods, resource packs, shaders, configs and options always come along. Logs, crash reports and caches never do.")
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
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
            text: qsTr("Choose where to save")
            busy: dialog.busy
            enabled: dialog.canExport
            onClicked: dialog.submit()
        }
    ]
}
