import QtQuick
import Portal
import Portal.Backend

// Changes what the instance runs: its Minecraft version, its mod loader and
// the build of that loader. Also where a loader is installed for the first time.
Dialog {
    id: dialog

    property var instance: null
    property var game: null

    property string mcVersion: ""
    property string loader: "Vanilla"
    property string build: ""

    readonly property bool haveVersions: Catalog.versions.length > 0
    // The version the instance is on stays in the list even when it is a snapshot.
    readonly property var shownVersions: Catalog.versions.filter(v => v.kind === "release" || snapshots.checked || (instance !== null && v.id === instance.mcVersion))
    // Catalog.loading here also refreshes the choices once the lists arrive.
    readonly property var loaderChoices: Catalog.loading ? Catalog.loadersFor(mcVersion).slice(0, 1) : Catalog.loadersFor(mcVersion)
    readonly property var chosenLoader: loaderChoices.find(l => l.loader === loader) || loaderChoices[0]
    readonly property var builds: game && loader !== "Vanilla" && !Catalog.loading ? game.loaderBuilds(loader, mcVersion) : []
    readonly property string currentLoader: instance && instance.loader.length > 0 ? instance.loader : "Vanilla"
    readonly property bool gameChanges: instance !== null && mcVersion.length > 0 && mcVersion !== instance.mcVersion
    readonly property bool changes: instance !== null && (gameChanges || loader !== currentLoader || (loader !== "Vanilla" && build !== detailVersion))
    property string detailVersion: ""

    // focus: "loader" opens it for adding a loader to a vanilla instance.
    function show(inst, loaderVersion, focus) {
        instance = inst
        detailVersion = loaderVersion || ""
        mcVersion = inst.versionKnown ? inst.mcVersion : ""
        loader = inst.loader.length > 0 ? inst.loader : "Vanilla"
        build = detailVersion
        if (focus === "loader" && loader === "Vanilla") {
            const first = loaderChoices.find(l => l.loader !== "Vanilla" && l.available)
            if (first)
                loader = first.loader
        }
        syncVersion()
        fixBuild()
        open()
    }

    function syncVersion() {
        if (mcVersion.length === 0 && shownVersions.length > 0)
            mcVersion = shownVersions[0].id
        versionSelect.currentIndex = Math.max(0, shownVersions.findIndex(v => v.id === mcVersion))
    }

    // The build follows the loader and the game version: the one installed while it still fits, else the recommended one.
    function fixBuild() {
        if (loader === "Vanilla") {
            build = ""
            return
        }
        if (!chosenLoader || chosenLoader.loader !== loader || !chosenLoader.available) {
            loader = "Vanilla"
            build = ""
            return
        }
        if (builds.some(b => b.version === build))
            return
        build = chosenLoader.version
    }

    function submit() {
        if (!changes || game.busy)
            return
        game.change(mcVersion, loader, build)
    }

    onShownVersionsChanged: if (visible) syncVersion()
    // A turn later: fixing the build can change the loader, which these two are worked out from.
    onLoaderChoicesChanged: if (visible) Qt.callLater(fixBuild)
    onBuildsChanged: if (visible) Qt.callLater(fixBuild)

    Connections {
        target: dialog.game
        enabled: dialog.visible
        function onFinished(ok) {
            dialog.close()
        }
    }

    objectName: "gameDialog"
    width: Math.min(520, (parent ? parent.width : 520) - 48)
    title: qsTr("Minecraft version and loader")
    subtitle: instance ? qsTr("What %1 runs. Mods are not changed: after a move to another version, the Health panel lists the ones that no longer fit.").arg(instance.name) : ""
    dismissable: !(game && game.busy)

    Column {
        width: parent.width
        spacing: 14

        Column {
            width: parent.width
            spacing: 6

            Label {
                text: qsTr("Minecraft version")
                role: "caption"
                color: Theme.textMuted
            }
            Row {
                width: parent.width
                spacing: 12

                Select {
                    id: versionSelect
                    objectName: "gameVersion"
                    visible: dialog.haveVersions
                    width: 220
                    searchable: true
                    searchPlaceholder: qsTr("Find a version")
                    model: dialog.shownVersions.map(v => v.kind === "release" ? v.id : v.kind === "snapshot" ? qsTr("%1 (snapshot)").arg(v.id) : qsTr("%1 (old)").arg(v.id))
                    onActivated: index => {
                        dialog.mcVersion = dialog.shownVersions[index].id
                        dialog.fixBuild()
                    }
                    Accessible.name: qsTr("Minecraft version")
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
                CheckBox {
                    id: snapshots
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Snapshots and old versions")
                }
            }
            Label {
                visible: dialog.gameChanges
                width: parent.width
                text: dialog.instance ? qsTr("Now on %1. Worlds opened in a newer version cannot go back to an older one, so back them up first.").arg(dialog.instance.mcVersion) : ""
                role: "small"
                color: Theme.warning
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.3
            }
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
                        objectName: "gameLoader-" + modelData.loader
                        quiet: true
                        text: modelData.loader
                        enabled: modelData.available
                        opacity: modelData.available ? 1 : 0.4
                        checked: dialog.loader === modelData.loader
                        onClicked: {
                            dialog.loader = modelData.loader
                            dialog.fixBuild()
                            checked = Qt.binding(() => dialog.loader === modelData.loader)
                        }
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
                        ? (dialog.currentLoader !== "Vanilla" ? qsTr("Takes %1 out. The mods stay in their folder, but the game will not load them.").arg(dialog.currentLoader) : qsTr("No mods."))
                        : dialog.loader !== dialog.currentLoader && dialog.currentLoader !== "Vanilla" ? qsTr("Replaces %1. Mods built for it will not load on %2.").arg(dialog.currentLoader).arg(dialog.loader)
                        : ""
                    return missing.length > 0 ? (picked.length > 0 ? picked + " " : "") + missing[0].why + "." : picked
                }
                visible: text.length > 0
            }
        }

        Column {
            visible: dialog.loader !== "Vanilla"
            width: parent.width
            spacing: 6

            Label {
                text: qsTr("%1 version").arg(dialog.loader)
                role: "caption"
                color: Theme.textMuted
            }
            Select {
                id: buildSelect
                objectName: "gameBuild"
                width: 220
                model: dialog.builds.map(b => b.recommended ? qsTr("%1 (recommended)").arg(b.version) : b.version)
                currentIndex: Math.max(0, dialog.builds.findIndex(b => b.version === dialog.build))
                onActivated: index => {
                    dialog.build = dialog.builds[index].version
                    currentIndex = Qt.binding(() => Math.max(0, dialog.builds.findIndex(b => b.version === dialog.build)))
                }
                Accessible.name: qsTr("Loader version")
            }
        }
    }

    actions: [
        Button {
            variant: "ghost"
            text: qsTr("Cancel")
            enabled: !(dialog.game && dialog.game.busy)
            onClicked: dialog.close()
        },
        Button {
            objectName: "gameApply"
            variant: "primary"
            text: dialog.gameChanges ? qsTr("Change to %1").arg(dialog.mcVersion) : dialog.currentLoader === "Vanilla" && dialog.loader !== "Vanilla" ? qsTr("Install %1").arg(dialog.loader) : qsTr("Apply")
            enabled: dialog.changes && dialog.haveVersions
            busy: dialog.game !== null && dialog.game.busy
            onClicked: dialog.submit()
        }
    ]
}
