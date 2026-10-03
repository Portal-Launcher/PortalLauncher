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

    signal created(var instance)

    readonly property var shownVersions: Catalog.versions.filter(v => v.kind === "release" || (snapshots.checked && v.kind !== "release"))
    readonly property string mcVersion: versionSelect.currentIndex >= 0 && shownVersions.length > 0 ? shownVersions[versionSelect.currentIndex].id : ""
    readonly property var loaderChoices: Catalog.loadersFor(mcVersion)
    readonly property var chosenLoader: loaderChoices.find(l => l.loader === loader) || loaderChoices[0]
    readonly property string suggestedName: loader === "Vanilla" ? qsTr("Minecraft %1").arg(mcVersion) : qsTr("%1 %2").arg(loader).arg(mcVersion)

    title: qsTr("New instance")
    subtitle: qsTr("One copy of Minecraft with its own version, mods and worlds.")
    width: Math.min(520, parent.width - 48)

    onAboutToShow: {
        nameEdited = false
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
        const groups = Library.groups.filter(g => g.name.length > 0)
        const instance = Library.create({
            name: nameField.text.trim().length > 0 ? nameField.text.trim() : suggestedName,
            mcVersion: mcVersion,
            loader: loader,
            loaderVersion: chosenLoader.version,
            icon: icon,
            group: groupSelect.currentIndex > 0 ? groups[groupSelect.currentIndex - 1].name : ""
        })
        close()
        created(instance)
    }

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
                width: parent.width
                model: dialog.shownVersions.map(v => v.kind === "release" ? v.id : qsTr("%1 (snapshot)").arg(v.id))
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

    actions: [
        Button {
            text: qsTr("Cancel")
            onClicked: dialog.close()
        },
        Button {
            objectName: "createConfirm"
            variant: "primary"
            iconName: "plus"
            text: qsTr("Create")
            onClicked: dialog.submit()
        }
    ]
}
