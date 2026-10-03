import QtQuick
import Portal
import Portal.Backend

// New instance, the short way: a name, a game version, a loader. Everything
// else has a sensible default and can be changed later.
Dialog {
    id: dialog

    property string loader: "Vanilla"
    property url icon: Catalog.icons[0].url
    property bool nameEdited: false
    // True from pressing Create until the library answers.
    property bool waiting: false
    property string error: ""

    signal created(var instance)

    readonly property bool haveVersions: Catalog.versions.length > 0
    readonly property var shownVersions: Catalog.versions.filter(v => v.kind === "release" || (snapshots.checked && v.kind !== "release"))
    readonly property string mcVersion: versionSelect.currentIndex >= 0 && shownVersions.length > 0 ? shownVersions[versionSelect.currentIndex].id : ""
    // While the lists are still loading only Vanilla is offered. Reading
    // Catalog.loading here also refreshes the choices once they arrive.
    readonly property var loaderChoices: Catalog.loading ? Catalog.loadersFor(mcVersion).slice(0, 1) : Catalog.loadersFor(mcVersion)
    readonly property var chosenLoader: loaderChoices.find(l => l.loader === loader) || loaderChoices[0]
    readonly property string suggestedName: loader === "Vanilla" ? qsTr("Minecraft %1").arg(mcVersion) : qsTr("%1 %2").arg(loader).arg(mcVersion)
    // What will be made, as the library will show it: the name, the icon, the version and the
    // cover that name would get. A plain object is enough for a card that cannot be pressed.
    readonly property string shownName: nameField.text.trim().length > 0 ? nameField.text.trim() : suggestedName
    readonly property var preview: ({
        instanceId: "preview",
        name: shownName,
        icon: icon,
        cover: Library.defaultCoverFor(shownName),
        coverColor: Library.defaultCoverColorFor(shownName),
        mcVersion: mcVersion.length > 0 ? mcVersion : qsTr("Loading"),
        loader: loader,
        versionKnown: true,
        needsAttention: false,
        running: false,
        launching: false,
        updateCount: 0,
        shareRole: "",
        pinned: false,
        lastPlayed: 0,
        stage: "",
        progress: 0,
        playtime: 0
    })

    title: qsTr("New instance")
    subtitle: qsTr("One copy of Minecraft with its own version, mods and worlds.")
    width: Math.min(780, parent.width - 48)
    dismissable: !waiting

    onAboutToShow: {
        nameEdited = false
        waiting = false
        error = ""
        loader = "Vanilla"
        versionSelect.currentIndex = 0
        nameField.text = ""
        groupSelect.currentIndex = 0
    }
    onOpened: nameField.forceActiveFocus()

    // A loader that does not exist for the chosen version falls back to Vanilla.
    onLoaderChoicesChanged: {
        if (!chosenLoader.available)
            loader = "Vanilla"
    }

    function submit() {
        if (waiting || !haveVersions || mcVersion.length === 0)
            return
        const groups = Library.groups.filter(g => g.name.length > 0)
        error = ""
        waiting = true
        Library.create({
            name: nameField.text.trim().length > 0 ? nameField.text.trim() : suggestedName,
            mcVersion: mcVersion,
            loader: loader,
            loaderVersion: chosenLoader.version,
            icon: icon,
            group: groupSelect.currentIndex > 0 ? groups[groupSelect.currentIndex - 1].name : ""
        })
    }

    Connections {
        target: Library
        enabled: dialog.waiting

        function onCreated(instance) {
            dialog.waiting = false
            dialog.close()
            dialog.created(instance)
        }
        function onCreateFailed(reason) {
            dialog.waiting = false
            dialog.error = reason
        }
    }

    Row {
        width: parent.width
        spacing: 24

        // The card that will appear in the library, drawn from what is chosen so far.
        Column {
            width: 232
            spacing: 10

            InstanceCard {
                objectName: "createPreview"
                width: parent.width
                instance: dialog.preview
                enabled: false
            }
            Label {
                width: parent.width
                text: qsTr("This is how it will look in your library. You can change the cover later.")
                role: "small"
                color: Theme.textDim
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
        }

        Column {
            width: parent.width - 256
            spacing: 12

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
                    objectName: "createName"
                    width: parent.width
                    placeholderText: dialog.suggestedName
                    onTextEdited: dialog.nameEdited = true
                    Keys.onReturnPressed: dialog.submit()
                }
            }

            Row {
                width: parent.width
                spacing: 12

                Column {
                    width: (parent.width - 12) / 2
                    spacing: 6

                    Label {
                        text: qsTr("Minecraft version")
                        role: "caption"
                        color: Theme.textMuted
                    }
                    Select {
                        id: versionSelect
                        objectName: "createVersion"
                        visible: dialog.haveVersions
                        width: parent.width
                        model: dialog.shownVersions.map(v => v.kind === "release" ? v.id : v.kind === "snapshot" ? qsTr("%1 (snapshot)").arg(v.id) : qsTr("%1 (old)").arg(v.id))
                    }
                    Row {
                        visible: !dialog.haveVersions
                        height: Theme.controlHeight
                        spacing: 8

                        Spinner {
                            visible: Catalog.loading
                            anchors.verticalCenter: parent.verticalCenter
                            size: 16
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: Catalog.loading ? qsTr("Loading versions") : qsTr("Could not load versions")
                            color: Catalog.loading ? Theme.textMuted : Theme.danger
                        }
                        Button {
                            visible: !Catalog.loading
                            anchors.verticalCenter: parent.verticalCenter
                            size: "sm"
                            variant: "ghost"
                            iconName: "refresh-cw"
                            text: qsTr("Try again")
                            onClicked: Catalog.reload()
                        }
                    }
                }
                Column {
                    width: (parent.width - 12) / 2
                    spacing: 6

                    Label {
                        text: qsTr("Group")
                        role: "caption"
                        color: Theme.textMuted
                    }
                    Select {
                        id: groupSelect
                        width: parent.width
                        model: [qsTr("No group")].concat(Library.groups.filter(g => g.name.length > 0).map(g => g.title))
                    }
                }
            }

            CheckBox {
                id: snapshots
                text: qsTr("Show snapshots and old versions")
            }

            Column {
                width: parent.width
                spacing: 6

                Label {
                    text: qsTr("Mod loader")
                    role: "caption"
                    color: Theme.textMuted
                }
                Row {
                    spacing: 6

                    Repeater {
                        model: dialog.loaderChoices

                        Chip {
                            required property var modelData
                            objectName: "loader-" + modelData.loader
                            quiet: true
                            text: modelData.loader
                            enabled: modelData.available
                            opacity: modelData.available ? 1 : 0.4
                            checked: dialog.loader === modelData.loader
                            onClicked: dialog.loader = modelData.loader
                        }
                    }
                }
                Label {
                    width: parent.width
                    role: "small"
                    color: Theme.textDim
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    text: {
                        const missing = dialog.loaderChoices.filter(l => !l.available)
                        const picked = dialog.loader === "Vanilla"
                            ? qsTr("No mods. You can add a loader later.")
                            : qsTr("%1 %2, the newest build for %3.").arg(dialog.loader).arg(dialog.chosenLoader.version).arg(dialog.mcVersion)
                        return missing.length > 0 ? picked + " " + missing[0].why + "." : picked
                    }
                }
            }

            Column {
                width: parent.width
                spacing: 6

                Label {
                    text: qsTr("Icon")
                    role: "caption"
                    color: Theme.textMuted
                }
                TilePicker {
                    width: parent.width
                    items: Catalog.icons.slice(0, 20)
                    current: dialog.icon
                    onPicked: url => dialog.icon = url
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
        }
    }

    actions: [
        Button {
            text: qsTr("Cancel")
            enabled: !dialog.waiting
            onClicked: dialog.close()
        },
        Button {
            objectName: "createConfirm"
            variant: "primary"
            iconName: "plus"
            text: qsTr("Create")
            busy: dialog.waiting
            enabled: dialog.haveVersions && !dialog.waiting
            onClicked: dialog.submit()
        }
    ]
}
