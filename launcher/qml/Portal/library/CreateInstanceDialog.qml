import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// New instance, the short way: a name, a game version, a loader. Everything
// else has a sensible default and can be changed later. The advanced part
// (closed until asked for) picks an exact loader build, sets the memory, or
// starts from another instance or a pack file instead of from nothing.
Dialog {
    id: dialog

    property string loader: "Vanilla"
    property url icon: Catalog.icons[0].url
    property bool nameEdited: false
    // True from pressing Create until the library answers.
    property bool waiting: false
    property string error: ""
    // Cancel was pressed while it was being made, and what to say when that has to wait.
    property bool cancelled: false
    property string held: ""

    // The advanced part.
    property bool advanced: false
    // "" from nothing, "instance" as a copy of `source`, "file" from the pack at `file`
    property string from: ""
    property var source: null
    property string file: ""
    property bool copyWorlds: true
    // An exact loader build, or "" for the one the launcher would pick.
    property string build: ""
    property bool ownMemory: false
    property int memoryMb: Settings.memoryMb

    // What goes into it once it is there, or null.
    property var adds: null

    signal created(var instance)

    // Opens it. preset: {} or { from: "instance", sourceId } to start as a copy of an instance,
    // or { from: "file", file } to start from a pack file, an address or a CurseForge share code
    // (what was dropped, pasted or picked; empty to choose one here),
    // or { from: "game", minecraft, loader, name, adds } to start from nothing with that version and loader chosen, and
    // a name if there is one. `adds` is { hits, title, oneOf }: projects from Discover that go into it once it is there.
    function start(preset) {
        open()
        if (preset && preset.from === "game") {
            wanted = { minecraft: preset.minecraft || "", loader: String(preset.loader || "") }
            nameField.text = preset.name || ""
            adds = preset.adds || null
            applyWanted()
            return
        }
        if (preset && preset.from === "instance") {
            const inst = Library.byId(preset.sourceId)
            if (inst) {
                advanced = true
                from = "instance"
                source = inst
            }
        } else if (preset && preset.from === "file") {
            advanced = true
            from = "file"
            file = preset.file || ""
            linkField.text = file.length > 0 && !local ? file : ""
            if (file.length === 0)
                Qt.callLater(linkField.forceActiveFocus)
        }
    }

    // The version and loader asked for from outside; they are put in once the lists that hold them have loaded.
    property var wanted: null
    function applyWanted() {
        if (!wanted || !haveVersions)
            return
        // Setting the version calls this again, so what is wanted is kept at hand.
        const asked = wanted
        let at = shownVersions.findIndex(v => v.id === asked.minecraft)
        if (at < 0 && Catalog.versions.some(v => v.id === asked.minecraft)) {
            snapshots.checked = true
            at = shownVersions.findIndex(v => v.id === asked.minecraft)
        }
        if (at >= 0)
            mcVersion = asked.minecraft
        if (Catalog.loading)
            return
        const name = asked.loader.toLowerCase()
        const fit = loaderChoices.find(l => l.loader.toLowerCase() === name && l.available)
        if (fit)
            loader = fit.loader
        wanted = null
    }
    // A version chosen here stays chosen when the list under it changes; one that is no longer in it
    // (a snapshot, once they are hidden again) gives way to the newest.
    onShownVersionsChanged: {
        applyWanted()
        if (!shownVersions.some(v => v.id === mcVersion))
            mcVersion = shownVersions.length > 0 ? shownVersions[0].id : ""
    }

    // What the file source holds, read the way the rest of the window reads it.
    readonly property var fileRead: from === "file" && file.length > 0 ? WayIn.read(file) : ({})
    // A link that is not a pack to unpack (an invite, a project page) is said, with where it goes instead.
    readonly property bool linkElsewhere: from === "file" && file.length > 0 && !local && ["packUrl", "shareCode", "packFile"].indexOf(fileRead.kind || "") < 0
    readonly property string linkWhy: !linkElsewhere ? ""
        : (fileRead.kind || "").length === 0 ? qsTr("Portal cannot create an instance from that. Paste a link to a .mrpack or .zip, or a CurseForge share code.")
        : fileRead.kind === "github" ? "" : qsTr("That is %1, not a pack file.").arg(fileRead.title)
    // A path on this PC, as opposed to an address or a code.
    readonly property bool local: file.length > 0 && (fileRead.kind === "packFile" || /^[A-Za-z]:[\\\/]/.test(file) || file.startsWith("\\\\"))

    readonly property bool scratch: from === ""
    readonly property bool haveVersions: Catalog.versions.length > 0
    readonly property var shownVersions: Catalog.versions.filter(v => v.kind === "release" || (snapshots.checked && v.kind !== "release"))
    property string mcVersion: ""
    // While the lists are still loading only Vanilla is offered. Reading
    // Catalog.loading here also refreshes the choices once they arrive.
    readonly property var loaderChoices: Catalog.loading ? Catalog.loadersFor(mcVersion).slice(0, 1) : Catalog.loadersFor(mcVersion)
    readonly property var chosenLoader: loaderChoices.find(l => l.loader === loader) || loaderChoices[0]
    // Every build of the chosen loader for the chosen game version, the usual pick first.
    readonly property var builds: advanced && scratch && loader !== "Vanilla" && !Catalog.loading ? Catalog.loaderBuilds(loader, mcVersion) : []
    readonly property string loaderVersion: build.length > 0 && builds.some(b => b.version === build) ? build : chosenLoader.version
    // The instances a new one can start as a copy of, by name.
    readonly property var sources: {
        Library.revision
        return advanced ? Library.all.slice().sort((a, b) => a.name.localeCompare(b.name)) : []
    }
    readonly property string fileName: file.length > 0 ? file.replace(/^.*[\\/]/, "") : ""
    readonly property string suggestedName: from === "instance" ? (source ? qsTr("%1 copy").arg(source.name) : "")
        : from === "file" ? ""
        : loader === "Vanilla" ? qsTr("Minecraft %1").arg(mcVersion) : qsTr("%1 %2").arg(loader).arg(mcVersion)
    // A copy has the picture of the one it is made from.
    readonly property string carried: sourced ? String(source.cover) : ""
    // What will be made, as the library will show it: the name, the icon, the version and the
    // cover that name would get. A plain object is enough for a card that cannot be pressed.
    readonly property string shownName: nameField.text.trim().length > 0 ? nameField.text.trim()
        : from === "file" ? (fileRead.kind === "shareCode" ? qsTr("Shared CurseForge pack") : fileName.length > 0 ? fileName.replace(/\.(zip|mrpack)$/i, "") : qsTr("New instance"))
        : suggestedName.length > 0 ? suggestedName : qsTr("New instance")
    readonly property bool sourced: from === "instance" && source !== null
    // A new instance has no picture yet, so its card is the one composed from its icon and version.
    readonly property var poster: Library.looks >= 0 ? Library.posterFor(shownName, String(sourced ? source.icon : icon)) : ({})
    readonly property var preview: ({
        instanceId: "preview",
        name: shownName,
        // A file brings its own picture, and nobody has seen it yet.
        icon: sourced ? source.icon : from === "file" ? "" : icon,
        cover: carried,
        coverColor: carried.length > 0 ? source.coverColor : poster.ground,
        posterMark: sourced ? source.posterMark : "",
        posterGround: poster.ground,
        posterAccent: poster.accent,
        posterPlate: poster.plate,
        iconNative: poster.iconNative,
        mcVersion: sourced ? source.mcVersion : from === "file" ? qsTr("From the file") : from === "instance" ? qsTr("From the instance") : mcVersion.length > 0 ? mcVersion : Catalog.loading ? qsTr("Loading") : qsTr("No version yet"),
        loader: sourced ? source.loader : scratch ? loader : "",
        versionKnown: sourced ? source.versionKnown : true,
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
    readonly property bool canCreate: !waiting && (from === "instance" ? source !== null : from === "file" ? file.length > 0 && !linkElsewhere : haveVersions && mcVersion.length > 0)

    title: qsTr("New instance")
    subtitle: adds === null ? qsTr("One copy of Minecraft with its own version, mods and worlds.")
        : qsTr("%1 goes into it as soon as it is made.").arg(adds.title || adds.hits[0].title)
    width: Math.min(780, roomWide - 48)
    dismissable: !waiting

    onAboutToShow: {
        nameEdited = false
        waiting = false
        error = ""
        cancelled = false
        held = ""
        wanted = null
        loader = "Vanilla"
        icon = Catalog.icons[0].url
        snapshots.checked = false
        mcVersion = shownVersions.length > 0 ? shownVersions[0].id : ""
        nameField.text = ""
        adds = null
        groupSelect.currentIndex = 0
        advanced = false
        from = ""
        source = null
        file = ""
        linkField.text = ""
        copyWorlds = true
        build = ""
        ownMemory = false
        memoryMb = Settings.memoryMb
    }
    onOpened: nameField.forceActiveFocus()

    // A loader that does not exist for the chosen version falls back to Vanilla.
    onLoaderChoicesChanged: {
        applyWanted()
        if (!chosenLoader.available)
            loader = "Vanilla"
    }
    // A build belongs to one loader and one game version.
    onLoaderChanged: build = ""
    onMcVersionChanged: build = ""
    // The instance picked as the source was deleted while the dialog was open, or made again
    // under the same id by an update. The list is empty while Advanced is folded, so the
    // library is asked rather than the list.
    onSourcesChanged: {
        if (source === null)
            return
        const now = Library.byId(source.instanceId)
        if (now !== source)
            source = now
    }

    function submit() {
        if (!canCreate)
            return
        // One made somewhere else (a retried import, say) would end the wait as if it were this one.
        if (Library.creating) {
            error = qsTr("Another instance is being created. Try again when it is done.")
            return
        }
        const groups = Library.groups.filter(g => g.name.length > 0)
        error = ""
        cancelled = false
        held = ""
        waiting = true
        const spec = {
            name: nameField.text.trim().length > 0 ? nameField.text.trim() : suggestedName,
            mcVersion: mcVersion,
            loader: loader,
            loaderVersion: loaderVersion,
            icon: scratch ? icon : "",
            group: groupSelect.currentIndex > 0 ? groups[groupSelect.currentIndex - 1].name : "",
            memoryMb: advanced && ownMemory ? memoryMb : 0,
            from: from
        }
        if (from === "instance") {
            spec.sourceId = source.instanceId
            spec.copyWorlds = copyWorlds
        } else if (from === "file") {
            spec.file = file
        }
        Library.create(spec)
    }

    // Stops the one being made. What was chosen stays, to change it or to try again.
    function stop() {
        cancelled = true
        held = !Library.cancelCreate() && waiting ? qsTr("It is at a step that has to finish. Try again in a moment.") : ""
    }

    Connections {
        target: Library
        enabled: dialog.waiting

        function onCreated(instance) {
            dialog.waiting = false
            dialog.close()
            if (dialog.adds)
                Favorites.fillNew(instance.instanceId, dialog.adds.hits, dialog.adds.title || dialog.adds.hits[0].title, dialog.adds.oneOf || 0)
            dialog.created(instance)
        }
        function onCreateFailed(reason) {
            dialog.waiting = false
            // Stopped by whoever reads this: that is no fault.
            dialog.error = dialog.cancelled ? "" : reason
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
                    placeholderText: dialog.from === "file" ? (dialog.fileName.length > 0 ? dialog.shownName : qsTr("Named after the file")) : dialog.suggestedName
                    onTextEdited: dialog.nameEdited = true
                    Keys.onReturnPressed: dialog.submit()
                }
            }

            Row {
                width: parent.width
                spacing: 12

                Column {
                    visible: dialog.scratch
                    width: (parent.width - 12) / 2
                    spacing: 6

                    Label {
                        text: qsTr("Minecraft version")
                        role: "caption"
                        color: Theme.textMuted
                    }
                    Select {
                        id: versionSelect
                        // A new list puts the control on its first row; it goes back to the version that is chosen.
                        readonly property int chosen: dialog.shownVersions.findIndex(v => v.id === dialog.mcVersion)
                        onChosenChanged: currentIndex = chosen
                        onModelChanged: currentIndex = chosen
                        Component.onCompleted: currentIndex = chosen
                        onActivated: index => dialog.mcVersion = dialog.shownVersions[index].id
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
                    width: dialog.scratch ? (parent.width - 12) / 2 : parent.width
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
                visible: dialog.scratch
                text: qsTr("Show snapshots and old versions")
            }

            Column {
                visible: dialog.scratch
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
                        // Without the version list there is nothing to pick a loader for yet.
                        if (!dialog.haveVersions)
                            return Catalog.loading ? qsTr("Mod loaders show up once the versions are in.") : qsTr("Mod loaders show up once the version list loads.")
                        const missing = dialog.loaderChoices.filter(l => !l.available)
                        // Every loader list failed (offline): one plain line, not the first loader's error.
                        if (!Catalog.loading && missing.length > 0 && missing.length === dialog.loaderChoices.length - 1)
                            return qsTr("No mods. The mod loader lists could not be loaded, so only Vanilla can be created right now.")
                        const picked = dialog.loader === "Vanilla"
                            ? qsTr("No mods. You can add a loader later.")
                            : dialog.loaderVersion === dialog.chosenLoader.version
                                ? qsTr("%1 %2, the newest build for %3.").arg(dialog.loader).arg(dialog.chosenLoader.version).arg(dialog.mcVersion)
                                : qsTr("%1 %2, picked by hand.").arg(dialog.loader).arg(dialog.loaderVersion)
                        return missing.length > 0 ? picked + " " + missing[0].why + "." : picked
                    }
                }
            }

            Column {
                visible: !dialog.sourced && dialog.from !== "file"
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

            // The advanced part: closed until somebody wants it.
            Rectangle {
                width: parent.width
                height: 1
                color: Theme.line
            }
            Button {
                objectName: "createAdvanced"
                variant: "ghost"
                size: "sm"
                iconName: dialog.advanced ? "chevron-down" : "chevron-right"
                text: qsTr("Advanced")
                Accessible.description: dialog.advanced ? qsTr("Shown") : qsTr("Hidden")
                onClicked: dialog.advanced = !dialog.advanced
            }

            Column {
                visible: dialog.advanced
                width: parent.width
                spacing: 14

                Column {
                    width: parent.width
                    spacing: 6

                    Label {
                        text: qsTr("Start from")
                        role: "caption"
                        color: Theme.textMuted
                    }
                    Segmented {
                        objectName: "createFrom"
                        value: dialog.from
                        options: [
                            { value: "", label: qsTr("Nothing") },
                            { value: "instance", label: qsTr("Another instance") },
                            { value: "file", label: qsTr("A file") }
                        ]
                        onPicked: v => dialog.from = v
                    }

                    Row {
                        visible: dialog.from === "instance"
                        width: parent.width
                        spacing: 12

                        Select {
                            id: sourceSelect
                            objectName: "createSource"
                            width: Math.min(300, parent.width - copyWorldsBox.width - 12)
                            searchable: dialog.sources.length > 8
                            model: dialog.sources.map(i => i.name)
                            currentIndex: dialog.source ? dialog.sources.indexOf(dialog.source) : -1
                            displayText: dialog.source ? dialog.source.name : qsTr("Pick an instance")
                            onActivated: index => dialog.source = dialog.sources[index]
                        }
                        CheckBox {
                            id: copyWorldsBox
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Copy its worlds")
                            checked: dialog.copyWorlds
                            onToggled: dialog.copyWorlds = checked
                        }
                    }
                    Row {
                        visible: dialog.from === "file"
                        width: parent.width
                        spacing: 12

                        Button {
                            objectName: "createChooseFile"
                            iconName: "folder-open"
                            text: dialog.local ? qsTr("Choose another") : qsTr("Choose a file")
                            onClicked: {
                                const picked = LibraryJobs.choosePackFile()
                                if (picked.length > 0) {
                                    dialog.file = picked
                                    linkField.text = ""
                                }
                            }
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - x
                            text: dialog.local ? dialog.fileName : qsTr("A .mrpack, a CurseForge zip or an exported instance.")
                            color: dialog.local ? Theme.text : Theme.textDim
                            elide: Text.ElideMiddle
                        }
                    }
                    // Or what somebody sent: a link to a pack file, a Modrinth or CurseForge address, or a share code.
                    TextField {
                        id: linkField
                        objectName: "createLink"
                        visible: dialog.from === "file"
                        width: parent.width
                        iconName: "link"
                        placeholderText: qsTr("Or paste a link or a CurseForge share code")
                        invalid: text.trim().length > 0 && dialog.linkWhy.length > 0
                        onTextEdited: {
                            const typed = text.trim()
                            if (typed.length > 0)
                                dialog.file = typed
                            else if (!dialog.local)
                                dialog.file = ""
                        }
                    }
                    Label {
                        visible: dialog.from === "file" && linkField.text.trim().length > 0
                        width: parent.width
                        role: "small"
                        color: dialog.linkWhy.length > 0 ? Theme.danger : Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        text: dialog.linkWhy.length > 0 ? dialog.linkWhy : dialog.fileRead.kind === "github" ? qsTr("Pick the release on its page.") : dialog.fileRead.title || ""
                    }
                    Button {
                        visible: dialog.linkElsewhere && (dialog.fileRead.kind || "").length > 0
                        size: "sm"
                        iconName: dialog.fileRead.icon || "link"
                        text: dialog.fileRead.hint || ""
                        onClicked: {
                            const text = dialog.file
                            dialog.close()
                            WayIn.act(text, "")
                        }
                    }
                    Label {
                        visible: !dialog.scratch
                        width: parent.width
                        role: "small"
                        color: Theme.textDim
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        text: dialog.from === "instance"
                            ? qsTr("The game version, loader, mods and settings come from the instance you pick. Its play time isn't copied.")
                            : qsTr("The game version, loader and mods come from the file. Files a pack marks as optional are left switched off.")
                    }
                }

                Column {
                    visible: dialog.scratch && dialog.loader !== "Vanilla"
                    width: parent.width
                    spacing: 6

                    Label {
                        text: qsTr("%1 build").arg(dialog.loader)
                        role: "caption"
                        color: Theme.textMuted
                    }
                    Select {
                        objectName: "createBuild"
                        width: Math.min(300, parent.width)
                        searchable: dialog.builds.length > 12
                        model: dialog.builds.map((b, i) => i === 0 ? qsTr("%1 (default)").arg(b.version) : b.recommended ? qsTr("%1 (recommended)").arg(b.version) : b.version)
                        currentIndex: {
                            const at = dialog.builds.findIndex(b => b.version === dialog.build)
                            return at < 0 ? 0 : at
                        }
                        onActivated: index => dialog.build = index === 0 ? "" : dialog.builds[index].version
                    }
                }

                Column {
                    width: parent.width
                    spacing: 6

                    Label {
                        text: qsTr("Memory")
                        role: "caption"
                        color: Theme.textMuted
                    }
                    CheckBox {
                        objectName: "createOwnMemory"
                        text: qsTr("Give this instance its own limit")
                        checked: dialog.ownMemory
                        onToggled: dialog.ownMemory = checked
                    }
                    Row {
                        visible: dialog.ownMemory
                        width: parent.width
                        spacing: 12

                        Slider {
                            id: memorySlider
                            objectName: "createMemory"
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(300, parent.width - 110)
                            from: 1024
                            to: Math.max(2048, Settings.systemMemoryMb)
                            stepSize: 256
                            snapMode: T.Slider.SnapAlways
                            value: dialog.memoryMb
                            onMoved: dialog.memoryMb = Math.round(value)
                            Accessible.name: qsTr("Memory for the game")
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("%1 MB").arg(Number(dialog.memoryMb).toLocaleString(Qt.locale(), "f", 0))
                            role: "meta"
                        }
                    }
                    Label {
                        width: parent.width
                        role: "small"
                        color: Theme.textDim
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        text: dialog.ownMemory ? qsTr("The most memory the game may take. This computer has %1 MB.").arg(Number(Settings.systemMemoryMb).toLocaleString(Qt.locale(), "f", 0))
                                               : qsTr("It follows the launcher's setting, %1 MB now.").arg(Number(Settings.memoryMb).toLocaleString(Qt.locale(), "f", 0))
                    }
                }
            }

            Column {
                visible: dialog.waiting
                width: parent.width
                spacing: 7

                Label {
                    width: parent.width
                    text: dialog.held.length > 0 ? dialog.held : Library.createStage.length > 0 ? Library.createStage : qsTr("Creating the instance")
                    role: "small"
                    color: Theme.textMuted
                }
                ProgressBar {
                    width: parent.width
                    value: Library.createProgress
                    indeterminate: Library.createProgress <= 0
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
            onClicked: {
                if (dialog.waiting)
                    dialog.stop()
                else
                    dialog.close()
            }
        },
        Button {
            objectName: "createConfirm"
            variant: "primary"
            iconName: dialog.from === "instance" ? "copy" : "plus"
            text: dialog.from === "instance" ? qsTr("Create the copy") : qsTr("Create")
            busy: dialog.waiting
            enabled: dialog.canCreate
            onClicked: dialog.submit()
        }
    ]
}
