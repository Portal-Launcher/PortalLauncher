import QtQuick
import Portal
import Portal.Backend
import "InstanceWords.js" as InstanceWords

// Takes the instance to another Minecraft version, mod loader or build of that loader. First which
// versions its mods are out for, then everything that would happen to it, and only then does it
// happen: in a copy unless the player says otherwise. What touches no mods skips the plan.
Dialog {
    id: dialog

    property var instance: null
    property var game: null
    property string detailVersion: ""

    property string mcVersion: ""
    property string loader: "Vanilla"
    property string build: ""
    // "copy" or "here"
    property string way: "copy"
    property bool downloadsAsked: false

    signal openInstanceRequested(string instanceId)

    readonly property InstanceMove move: InstanceMove {
        instance: dialog.instance
        catalog: Catalog
    }
    readonly property var job: move.job
    readonly property var plan: move.plan
    readonly property var groups: plan.groups || []
    readonly property string step: job.state && job.way !== "again" && job.way !== "back" ? (job.state === "working" ? "working" : "end") : move.planState.length > 0 ? "plan" : "pick"
    readonly property bool gameOpen: instance !== null && (instance.running || instance.launching)

    readonly property bool haveVersions: Catalog.versions.length > 0
    readonly property string currentVersion: instance && instance.versionKnown ? instance.mcVersion : ""
    readonly property string currentLoader: instance && instance.loader.length > 0 ? instance.loader : "Vanilla"
    // The version the instance is on stays in the list even when it is a snapshot.
    readonly property var shownVersions: Catalog.versions.filter(v => v.kind === "release" || snapshots.checked || v.id === currentVersion || v.id === mcVersion)
    readonly property var loaderChoices: Catalog.loading ? Catalog.loadersFor(mcVersion).slice(0, 1) : Catalog.loadersFor(mcVersion)
    readonly property var chosenLoader: loaderChoices.find(l => l.loader === loader) || loaderChoices[0]
    readonly property var builds: game && loader !== "Vanilla" && !Catalog.loading ? game.loaderBuilds(loader, mcVersion) : []
    readonly property bool gameChanges: mcVersion.length > 0 && mcVersion !== currentVersion
    readonly property bool loaderChanges: loader !== currentLoader
    readonly property bool changes: instance !== null && (gameChanges || loaderChanges || (loader !== "Vanilla" && build !== detailVersion))
    // Another build of the same loader, a first loader, or taking it out, on the same Minecraft: every mod file stays what it is.
    readonly property bool simple: changes && (currentVersion.length === 0
        || (!gameChanges && (!loaderChanges || loader === "Vanilla" || (currentLoader === "Vanilla" && !move.reading && move.mods === 0 && move.strangers === 0)))
        || (!move.reading && move.siteProblem.length === 0 && !move.worthPlan))
    readonly property bool counted: loader !== "Vanilla" && move.mods > 0
    // When a site stops answering, only what was counted before that.
    readonly property var countRows: !counted ? [] : move.siteProblem.length > 0 ? move.versions.filter(v => v.ready >= 0) : move.versions
    // The most mods any newer version has, and which version that is. Only said once every one has answered.
    readonly property string bestVersion: {
        if (!counted || move.counting)
            return ""
        let best = null
        let least = Number.MAX_VALUE
        for (const v of move.versions) {
            if (!v.newer || v.ready < 0)
                continue
            least = Math.min(least, v.ready)
            if (best === null || v.ready > best.ready)
                best = v
        }
        // When it is the same for every one of them there is nothing to recommend.
        return best && best.ready > least ? best.id : ""
    }
    readonly property bool mayHere: !move.managed && !move.follower && !move.worldsTooNew
    readonly property var comingWorlds: move.worlds.filter(w => !w.stays)
    readonly property var stayingWorlds: move.worlds.filter(w => w.stays)

    // focus: "loader" opens it for adding a loader to an instance without one.
    function show(inst, loaderVersion, focus) {
        instance = inst
        detailVersion = loaderVersion || ""
        mcVersion = currentVersion
        loader = currentLoader
        build = detailVersion
        way = "copy"
        keepWorlds.checked = true
        if (focus === "loader" && loader === "Vanilla") {
            const first = loaderChoices.find(l => l.loader !== "Vanilla" && l.available)
            if (first)
                loader = first.loader
        }
        // How the last one ended was seen when it was closed.
        if (job.state && job.state !== "working")
            move.forget()
        move.open()
        pickLoader(loader)
        syncVersion()
        open()
    }

    function syncVersion() {
        if (mcVersion.length === 0 && shownVersions.length > 0)
            mcVersion = shownVersions[0].id
    }

    function pickVersion(id) {
        mcVersion = id
        syncVersion()
        fixBuild()
        if (id !== currentVersion)
            move.countAlso(id)
    }

    function pickLoader(name) {
        loader = name
        fixBuild()
        move.countFor(loader)
    }

    // The build follows the loader and the game version: the one installed while it still fits, else the recommended one.
    function fixBuild() {
        if (loader === "Vanilla") {
            build = ""
            return
        }
        if (Catalog.loading)
            return
        if (!chosenLoader || chosenLoader.loader !== loader || !chosenLoader.available) {
            loader = "Vanilla"
            build = ""
            move.countFor(loader)
            return
        }
        if (!builds.some(b => b.version === build))
            build = chosenLoader.version
    }

    function submit() {
        if (!changes || gameOpen)
            return
        if (simple)
            game.change(mcVersion, loader, build)
        else
            move.look(mcVersion, loader, build)
    }

    function trouble(code) {
        switch (code) {
        case "offline": return qsTr("There is no connection to Modrinth and CurseForge, so Portal can't tell which mods have a version.")
        case "rateLimited": return qsTr("The mod sites ask to be left alone for a while. Try again in a few minutes.")
        case "": return ""
        default: return qsTr("The mod sites don't answer right now, so Portal can't tell which mods have a version.")
        }
    }

    function groupWords(key, n) {
        switch (key) {
        case "hand": return { title: qsTr("%Ln to download yourself", "", n), detail: qsTr("The author only allows downloads from the page. Get the file there, then press Check downloads. Without it the mod is switched off.") }
        case "clash": return { title: qsTr("%Ln switched off: they don't work with the others", "", n), detail: "" }
        case "needs": return { title: qsTr("%Ln switched off: a mod they need has no version yet", "", n), detail: "" }
        case "none": return { title: qsTr("%Ln switched off: no version yet", "", n), detail: qsTr("The files stay in the instance. Portal can look for them again later.") }
        case "unknown": return { title: qsTr("%Ln not certain", "", n), detail: qsTr("Neither Modrinth nor CurseForge knows these files. They stay switched on. If the game doesn't start, try without them first.") }
        case "adds": return { title: qsTr("%Ln come along", "", n), detail: qsTr("The new versions need them.") }
        case "ready": return { title: qsTr("%Ln get a new version", "", n), detail: "" }
        case "off": return { title: qsTr("%Ln were off already and have no version", "", n), detail: "" }
        case "fits": return { title: qsTr("%Ln already fit", "", n), detail: "" }
        default: return { title: qsTr("%Ln packs stay as they are", "", n), detail: qsTr("There is no version of them marked for this Minecraft. Many still work. The game warns about the ones it doubts.") }
        }
    }

    function probe() {
        return {
            step: step, mcVersion: mcVersion, loader: loader, build: build, simple: simple, changes: changes, way: way, mayHere: mayHere, best: bestVersion,
            reading: move.reading, counting: move.counting, siteProblem: move.siteProblem, mods: move.mods, strangers: move.strangers, versions: move.versions,
            planState: move.planState, known: plan.known, running: plan.running, goesOff: plan.goesOff, bytes: plan.bytes, older: plan.older,
            groups: groups.map(g => ({ key: g.key, n: g.rows.length, first: g.rows.slice(0, 4) })), worlds: move.worlds, lossState: move.lossState, name: nameField.text, job: job
        }
    }

    onShownVersionsChanged: if (visible) syncVersion()
    // A turn later: fixing the build can change the loader, which these two are worked out from.
    onLoaderChoicesChanged: if (visible) Qt.callLater(fixBuild)
    onBuildsChanged: if (visible) Qt.callLater(fixBuild)
    onMayHereChanged: if (!mayHere) way = "copy"
    onClosed: {
        move.close()
        if (job.state && job.state !== "working")
            move.forget()
    }

    Connections {
        target: dialog.game
        enabled: dialog.visible
        function onFinished(ok) {
            dialog.close()
        }
    }
    Connections {
        target: dialog.move
        function onPlanChanged() {
            if (dialog.move.planState.length === 0)
                nameField.touched = false
            if (!nameField.touched)
                nameField.text = dialog.move.copyName
        }
    }

    objectName: "moveDialog"
    width: Math.min(640, (parent ? parent.width : 640) - 48)
    title: step === "working" ? (job.way === "copy" ? qsTr("Making the copy for %1").arg(job.goal) : qsTr("Changing to %1").arg(job.goal))
         : step === "end" ? (job.state === "done" ? qsTr("Ready on Minecraft %1").arg(job.goal) : job.state === "stopped" ? qsTr("Stopped") : qsTr("That didn't work"))
         : step === "plan" ? (gameChanges ? qsTr("%1 to Minecraft %2").arg(instance ? instance.name : "").arg(mcVersion) : qsTr("%1 to %2").arg(instance ? instance.name : "").arg(loader))
         : qsTr("Minecraft version and loader")
    subtitle: {
        if (step !== "pick" || !instance || currentVersion.length === 0)
            return ""
        const now = currentLoader === "Vanilla" ? currentVersion : qsTr("%1 with %2").arg(currentVersion).arg(currentLoader)
        return move.worthPlan || move.reading ? qsTr("%1 is on %2. Nothing changes before you have seen what happens to its mods and worlds.").arg(instance.name).arg(now) : qsTr("%1 is on %2.").arg(instance.name).arg(now)
    }
    dismissable: !(game && game.busy)

    component Words: Label {
        width: parent ? parent.width : 0
        role: "small"
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        lineHeight: 1.3
    }
    component Caption: Label {
        role: "caption"
        color: Theme.textMuted
    }

    // ---- Which version

    Column {
        visible: dialog.step === "pick"
        width: parent.width
        spacing: 16

        Column {
            width: parent.width
            spacing: 6

            Caption { text: qsTr("Mod loader") }
            Flow {
                width: parent.width
                spacing: 6

                Repeater {
                    model: dialog.loaderChoices

                    Chip {
                        required property var modelData
                        objectName: "moveLoader-" + modelData.loader
                        quiet: true
                        text: modelData.loader === "Vanilla" ? qsTr("No loader") : modelData.loader
                        enabled: modelData.available
                        opacity: modelData.available ? 1 : 0.4
                        checked: dialog.loader === modelData.loader
                        onClicked: {
                            dialog.pickLoader(modelData.loader)
                            checked = Qt.binding(() => dialog.loader === modelData.loader)
                        }
                    }
                }
            }
            Words {
                color: Theme.textDim
                text: {
                    const missing = dialog.loaderChoices.filter(l => !l.available)
                    const picked = dialog.loader === "Vanilla"
                        ? (dialog.currentLoader !== "Vanilla" ? qsTr("Without %1 the game loads no mods.").arg(dialog.currentLoader) : "")
                        : dialog.loaderChanges && dialog.currentLoader !== "Vanilla" && dialog.move.mods + dialog.move.strangers > 0 ? qsTr("Mods made for %1 need a version for %2. Portal looks for one of each.").arg(dialog.currentLoader).arg(dialog.loader)
                        : ""
                    return missing.length > 0 ? (picked.length > 0 ? picked + " " : "") + missing[0].why + "." : picked
                }
                visible: text.length > 0
            }
        }

        Flow {
            visible: dialog.haveVersions
            width: parent.width
            spacing: 12

            Column {
                spacing: 6

                Caption { text: qsTr("Minecraft version") }
                Select {
                    id: versionSelect
                    objectName: "moveVersion"
                    width: 220
                    searchable: true
                    searchPlaceholder: qsTr("Find a version")
                    model: dialog.shownVersions.map(v => v.id === dialog.currentVersion ? qsTr("%1 (now)").arg(v.id) : v.kind === "release" ? v.id : v.kind === "snapshot" ? qsTr("%1 (snapshot)").arg(v.id) : qsTr("%1 (old)").arg(v.id))
                    currentIndex: dialog.shownVersions.findIndex(v => v.id === dialog.mcVersion)
                    onActivated: index => {
                        dialog.pickVersion(dialog.shownVersions[index].id)
                        currentIndex = Qt.binding(() => dialog.shownVersions.findIndex(v => v.id === dialog.mcVersion))
                    }
                    Accessible.name: qsTr("Minecraft version")
                }
            }
            Column {
                visible: dialog.loader !== "Vanilla"
                spacing: 6

                Caption { text: qsTr("%1 version").arg(dialog.loader) }
                Select {
                    objectName: "moveBuild"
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
        CheckBox {
            id: snapshots
            visible: dialog.haveVersions
            text: qsTr("Snapshots and old versions")
        }

        Column {
            visible: !dialog.haveVersions || dialog.counted || dialog.move.siteProblem.length > 0 || dialog.move.reading
            width: parent.width
            spacing: 6

            Item {
                visible: dialog.haveVersions && countLabel.text.length > 0
                width: parent.width
                height: countLabel.height

                Caption {
                    id: countLabel
                    text: dialog.move.reading ? qsTr("Reading the mods") : dialog.countRows.length > 0 ? qsTr("How many of its %Ln mods are ready for each version", "", dialog.move.mods) : ""
                    width: parent.width - 24
                }
                Spinner {
                    visible: dialog.move.counting
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    size: 14
                }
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

            // Only where there is something to count: without mods one version is as good as the next.
            Column {
                visible: dialog.countRows.length > 0 && dialog.haveVersions
                width: parent.width

                Repeater {
                    model: dialog.visible ? dialog.countRows : null

                    Rectangle {
                        id: versionRow

                        required property var modelData
                        readonly property bool picked: modelData.id === dialog.mcVersion
                        readonly property bool known: modelData.ready >= 0 && modelData.total > 0

                        objectName: "moveVersion-" + modelData.id
                        width: parent.width
                        height: 34
                        radius: Theme.radius
                        color: picked ? Theme.pressed : rowHover.hovered ? Theme.hover : "transparent"
                        border.width: picked ? 1 : 0
                        border.color: Theme.line
                        activeFocusOnTab: true
                        Accessible.role: Accessible.RadioButton
                        Accessible.checked: picked
                        Accessible.name: known ? qsTr("Minecraft %1, %2 of %3 mods ready").arg(modelData.id).arg(modelData.ready).arg(modelData.total) : qsTr("Minecraft %1").arg(modelData.id)
                        Accessible.onPressAction: dialog.pickVersion(modelData.id)
                        Keys.onSpacePressed: dialog.pickVersion(modelData.id)
                        Keys.onReturnPressed: dialog.pickVersion(modelData.id)

                        FocusRing {
                            visible: versionRow.activeFocus
                            ringRadius: versionRow.radius
                        }
                        HoverHandler {
                            id: rowHover
                            cursorShape: Qt.PointingHandCursor
                        }
                        TapHandler {
                            onTapped: dialog.pickVersion(versionRow.modelData.id)
                        }
                        Label {
                            x: 10
                            width: 74
                            anchors.verticalCenter: parent.verticalCenter
                            text: versionRow.modelData.id
                            role: "strong"
                        }
                        Rectangle {
                            id: track
                            x: 92
                            width: Math.max(60, parent.width - x - 190)
                            height: 6
                            radius: 3
                            anchors.verticalCenter: parent.verticalCenter
                            color: Theme.raised

                            Rectangle {
                                visible: versionRow.known && versionRow.modelData.ready > 0
                                width: visible ? Math.max(6, parent.width * versionRow.modelData.ready / versionRow.modelData.total) : 0
                                height: parent.height
                                radius: 3
                                color: versionRow.modelData.ready === versionRow.modelData.total ? Theme.positive : Theme.textMuted
                            }
                        }
                        Label {
                            anchors.left: track.right
                            anchors.leftMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            text: versionRow.known ? qsTr("%1 of %2").arg(versionRow.modelData.ready).arg(versionRow.modelData.total) : ""
                            role: "small"
                            tabular: true
                            color: Theme.textMuted
                        }
                        Label {
                            anchors.right: parent.right
                            anchors.rightMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            visible: text.length > 0
                            text: versionRow.modelData.id === dialog.bestVersion ? qsTr("Most mods") : !versionRow.modelData.newer ? qsTr("Older") : ""
                            role: "small"
                            color: versionRow.modelData.newer ? Theme.text : Theme.textDim
                        }
                    }
                }
            }

            Words {
                objectName: "moveTrouble"
                visible: text.length > 0
                color: Theme.warning
                text: dialog.trouble(dialog.move.siteProblem)
            }
            Button {
                visible: dialog.move.siteProblem.length > 0
                size: "sm"
                iconName: "refresh-cw"
                text: qsTr("Try again")
                onClicked: {
                    dialog.move.close()
                    dialog.move.open()
                    dialog.move.countFor(dialog.loader)
                }
            }
            Words {
                visible: dialog.move.strangers > 0 && dialog.counted
                color: Theme.textDim
                text: qsTr("%Ln mods are on neither site and are not counted.", "", dialog.move.strangers)
            }
        }
    }

    // ---- What would happen

    Column {
        visible: dialog.step === "plan"
        width: parent.width
        spacing: 18

        Row {
            visible: dialog.move.planState === "asking"
            spacing: 10

            Spinner { size: 18 }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Looking for a version of each mod")
                color: Theme.textMuted
            }
        }
        Words {
            visible: dialog.move.planState === "failed"
            color: Theme.warning
            text: dialog.trouble(dialog.move.siteProblem)
        }

        Column {
            visible: dialog.plan.minecraft !== undefined
            width: parent.width
            spacing: 4

            Label {
                objectName: "moveSummary"
                visible: dialog.plan.known > 0
                width: parent.width
                role: "title"
                text: dialog.plan.running === dialog.plan.known ? qsTr("All %Ln mods work on it", "", dialog.plan.known || 0) : qsTr("%1 of %2 mods stay switched on").arg(dialog.plan.running).arg(dialog.plan.known)
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Words {
                visible: text.length > 0
                text: {
                    const parts = []
                    if (dialog.plan.bytes > 0)
                        parts.push(qsTr("%1 to download.").arg(InstanceWords.bytes(dialog.plan.bytes)))
                    if (dialog.plan.loader && dialog.plan.loader.length > 0)
                        parts.push(qsTr("It runs on %1 %2.").arg(dialog.plan.loader).arg(dialog.plan.loaderVersion))
                    return parts.join(" ")
                }
            }
            Words {
                objectName: "movePackNote"
                visible: dialog.move.managed
                text: qsTr("This instance follows a pack, and the pack sets its versions. The copy is on its own: it no longer gets updates of the pack.")
            }
            Words {
                visible: dialog.move.follower
                text: qsTr("This instance follows a friend's shared pack. The copy is on its own and no longer gets their updates.")
            }
        }

        // ---- Where

        Column {
            visible: dialog.plan.minecraft !== undefined
            width: parent.width
            spacing: 8

            Segmented {
                objectName: "moveWay"
                visible: dialog.mayHere
                options: [{ value: "copy", label: qsTr("Make a copy") }, { value: "here", label: qsTr("Change this instance") }]
                value: dialog.way
                onPicked: value => dialog.way = value
            }
            Words {
                text: dialog.way === "here" ? qsTr("This instance itself changes. Its worlds are backed up, and the old mods are kept so that you can go back.")
                                            : qsTr("This instance stays as it is, and you can keep playing it.")
            }
            Caption {
                visible: dialog.way === "copy"
                text: qsTr("Name of the copy")
            }
            TextField {
                id: nameField
                property bool touched: false
                objectName: "moveName"
                visible: dialog.way === "copy"
                width: parent.width
                invalid: text.trim().length === 0
                onTextEdited: touched = true
                Accessible.name: qsTr("Name of the copy")
            }
        }

        // ---- The worlds

        Column {
            visible: dialog.plan.minecraft !== undefined && dialog.move.worlds.length > 0
            width: parent.width
            spacing: 6

            Label {
                text: qsTr("Worlds")
                role: "strong"
            }
            Words {
                visible: dialog.comingWorlds.length > 0
                text: dialog.way === "here" ? qsTr("Each world gets a backup first. Once the newer Minecraft has opened a world, the older one can't open it any more.")
                                            : qsTr("The copy gets worlds of its own. Yours stay in this instance and keep working here.")
            }
            Words {
                objectName: "moveWorldsStay"
                visible: dialog.stayingWorlds.length > 0
                color: Theme.warning
                text: qsTr("%Ln worlds were played in a newer Minecraft than %1, which can't open them. They stay here and don't come along: %2.", "", dialog.stayingWorlds.length).arg(dialog.plan.minecraft || "").arg(dialog.stayingWorlds.slice(0, 4).map(w => w.name).join(", "))
            }
            CheckBox {
                id: keepWorlds
                objectName: "moveWorlds"
                visible: dialog.way === "copy" && dialog.comingWorlds.length > 0
                checked: true
                text: qsTr("Copy %Ln worlds too", "", dialog.comingWorlds.length)
            }
            Row {
                visible: dialog.move.lossState === "reading"
                spacing: 8

                Spinner { size: 14 }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Reading what the worlds have from the mods that are switched off, %1%").arg(Math.round(dialog.move.lossProgress * 100))
                    role: "small"
                    color: Theme.textMuted
                }
            }
            Words {
                objectName: "moveNoLoss"
                visible: dialog.move.lossState === "done" && dialog.plan.goesOff > 0 && dialog.comingWorlds.length > 0 && !dialog.comingWorlds.some(w => w.lines.length > 0)
                text: dialog.comingWorlds.some(w => w.unsure) ? qsTr("Parts of the worlds could not be read, so Portal can't say what they have from the mods that are switched off.") : qsTr("The worlds have nothing in them from the mods that are switched off.")
            }
            Repeater {
                model: dialog.visible && dialog.move.lossState === "done" && (dialog.way === "here" || keepWorlds.checked) ? dialog.comingWorlds.filter(w => w.lines.length > 0) : null

                Column {
                    id: loss
                    required property var modelData
                    width: parent ? parent.width : 0
                    topPadding: 4
                    spacing: 4

                    Words {
                        color: Theme.warning
                        text: qsTr("%1 loses what these mods put in it:").arg(loss.modelData.name)
                    }
                    Repeater {
                        model: loss.modelData.lines

                        Words {
                            required property var modelData
                            x: 20
                            width: loss.width - 20
                            text: qsTr("%1: %2").arg(modelData.title).arg(modelData.detail)
                        }
                    }
                }
            }
        }

        // ---- Each of its files

        Repeater {
            model: dialog.visible && dialog.step === "plan" ? dialog.groups : null

            Column {
                id: group

                required property var modelData
                readonly property string key: modelData.key
                readonly property var rows: modelData.rows
                readonly property var words: dialog.groupWords(key, rows.length)
                // What asks for a look is open. The rest is a number until somebody wants the names.
                property bool open: key === "hand" || key === "clash" || key === "needs" || key === "none" || key === "unknown"

                // A few names say what it is about. The worlds and the choice under them should not be a long way down.
                property bool all: false
                readonly property var shown: all || rows.length <= 8 ? rows : rows.slice(0, 6)

                objectName: "moveGroup-" + key
                width: parent ? parent.width : 0
                spacing: 4

                Item {
                    width: parent.width
                    height: Math.max(24, groupTitle.height)
                    activeFocusOnTab: true
                    Accessible.role: Accessible.Button
                    Accessible.name: groupTitle.text
                    Accessible.onPressAction: group.open = !group.open
                    Keys.onSpacePressed: group.open = !group.open
                    Keys.onReturnPressed: group.open = !group.open

                    FocusRing {
                        visible: parent.activeFocus
                        ringRadius: Theme.radius - 2
                    }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: group.open = !group.open }

                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: group.open ? "chevron-down" : "chevron-right"
                        size: 14
                        color: Theme.textMuted
                    }
                    Label {
                        id: groupTitle
                        x: 20
                        width: parent.width - x
                        anchors.verticalCenter: parent.verticalCenter
                        text: group.words.title
                        role: "strong"
                        color: group.key === "hand" ? Theme.warning : Theme.text
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                }
                Words {
                    x: 20
                    width: parent.width - 20
                    visible: group.open && text.length > 0
                    text: group.words.detail
                }
                Column {
                    x: 20
                    visible: group.open
                    width: parent.width - 20

                    Repeater {
                        model: group.open ? group.shown : null

                        Item {
                            id: line

                            required property var modelData
                            readonly property string said: group.key === "hand" ? "" : modelData.detail

                            width: parent ? parent.width : 0
                            height: 28 + (under.visible ? under.height + 4 : 0)

                            Label {
                                y: 5
                                width: parent.width - (pageButton.visible ? pageButton.width + 12 : pair.width + 16)
                                text: line.modelData.off && group.key !== "look" && group.key !== "off" ? qsTr("%1 (switched off now)").arg(line.modelData.title) : line.modelData.title
                                role: "small"
                                horizontalAlignment: Text.AlignLeft
                            }
                            VersionPair {
                                id: pair
                                visible: !pageButton.visible
                                anchors.right: parent.right
                                y: 6
                                room: Math.round(line.width * 0.46)
                                from: line.modelData.from
                                to: line.modelData.to
                                fromFull: line.modelData.fromFull || ""
                                toFull: line.modelData.toFull || ""
                                toColor: group.key === "ready" || group.key === "adds" ? Theme.text : Theme.textMuted
                            }
                            Button {
                                id: pageButton
                                visible: group.key === "hand" && line.modelData.page.length > 0
                                anchors.right: parent.right
                                size: "sm"
                                variant: "ghost"
                                iconName: "external-link"
                                text: qsTr("Open page")
                                Accessible.name: qsTr("Open the page of %1").arg(line.modelData.title)
                                onClicked: dialog.move.openPage(line.modelData.page)
                            }
                            Words {
                                id: under
                                visible: text.length > 0
                                y: 25
                                color: Theme.textDim
                                text: line.said
                            }
                        }
                    }
                }
                Button {
                    x: 10
                    visible: group.open && group.shown.length < group.rows.length
                    size: "sm"
                    variant: "ghost"
                    text: qsTr("Show %Ln more", "", group.rows.length - group.shown.length)
                    onClicked: group.all = true
                }
                Button {
                    x: 20
                    visible: group.key === "hand"
                    objectName: "moveDownloads"
                    size: "sm"
                    iconName: "refresh-cw"
                    text: qsTr("Check downloads")
                    enabled: dialog.move.planState === "ready"
                    onClicked: dialog.move.lookInDownloads()
                }
            }
        }
    }

    // ---- While it happens

    Column {
        visible: dialog.step === "working"
        width: parent.width
        spacing: 8

        Label {
            width: parent.width
            text: dialog.job.stage && dialog.job.stage.length > 0 ? dialog.job.stage : qsTr("Getting ready")
            role: "small"
            color: Theme.textMuted
        }
        ProgressBar {
            objectName: "moveProgress"
            width: parent.width
            value: Math.max(0, dialog.job.progress || 0)
            indeterminate: !(dialog.job.progress >= 0)
        }
        Words {
            color: Theme.textDim
            text: qsTr("You can close this window. It goes on, and the activity list shows how far it is.")
        }
    }

    // ---- How it ended

    Column {
        visible: dialog.step === "end"
        width: parent.width
        spacing: 12

        Words {
            objectName: "moveProblem"
            visible: dialog.job.state === "failed" || dialog.job.state === "stopped"
            text: (dialog.job.state === "failed" && dialog.job.problem ? dialog.job.problem + "\n" : "") + (dialog.job.way === "copy" ? qsTr("No copy was made, and this instance is as it was.") : qsTr("This instance is as it was."))
        }
        Words {
            visible: dialog.job.state === "done"
            text: dialog.job.way === "copy" ? qsTr("The copy is in your library. Start it once before you throw anything away here.")
                                            : qsTr("Start it once to see that everything works. You can go back from the Overview tab.")
        }
        Column {
            visible: dialog.job.state === "done" && (dialog.job.waiting || []).length > 0
            width: parent.width
            spacing: 2

            Label {
                width: parent.width
                text: qsTr("%Ln mods are switched off", "", (dialog.job.waiting || []).length)
                role: "strong"
            }
            Words { text: qsTr("The Overview tab of the instance can look for them again later.") }
            Item { width: 1; height: 4 }
            Repeater {
                model: dialog.step === "end" ? dialog.job.waiting : null

                Label {
                    required property var modelData
                    width: parent ? parent.width : 0
                    height: 22
                    text: modelData.title
                    role: "small"
                }
            }
        }
    }

    foot: [
        Row {
            visible: dialog.step === "plan" && dialog.move.planState === "checking"
            spacing: 8

            Spinner { size: 14 }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Checking that the new versions work together")
                role: "small"
                color: Theme.textMuted
            }
        },
        Words {
            visible: dialog.gameOpen && (dialog.step === "pick" || dialog.step === "plan")
            color: Theme.warning
            text: qsTr("Close the game first. The version can't change while Minecraft is open.")
        }
    ]

    actions: [
        Button {
            objectName: "moveBack"
            visible: dialog.step === "plan"
            variant: "ghost"
            text: qsTr("Other version")
            onClicked: dialog.move.dropPlan()
        },
        Button {
            objectName: "moveCancel"
            visible: dialog.step !== "end"
            variant: "ghost"
            text: dialog.step === "working" ? qsTr("Stop") : qsTr("Cancel")
            enabled: dialog.step === "working" ? dialog.job.canCancel === true : !(dialog.game && dialog.game.busy)
            onClicked: {
                if (dialog.step === "working")
                    dialog.move.cancel()
                else
                    dialog.close()
            }
        },
        Button {
            objectName: "moveNext"
            visible: dialog.step === "pick"
            variant: "primary"
            text: !dialog.simple ? qsTr("See what happens") : dialog.gameChanges ? qsTr("Change to %1").arg(dialog.mcVersion) : dialog.currentLoader === "Vanilla" && dialog.loader !== "Vanilla" ? qsTr("Install %1").arg(dialog.loader) : qsTr("Apply")
            enabled: dialog.changes && dialog.haveVersions && !dialog.gameOpen && !Catalog.loading && (dialog.simple || (!dialog.move.reading && dialog.move.siteProblem.length === 0))
            busy: dialog.game !== null && dialog.game.busy
            onClicked: dialog.submit()
        },
        Button {
            visible: dialog.step === "plan" && dialog.move.planState === "failed"
            variant: "primary"
            text: qsTr("Try again")
            onClicked: dialog.submit()
        },
        Button {
            objectName: "moveStart"
            visible: dialog.step === "plan" && dialog.move.planState !== "failed"
            variant: "primary"
            text: dialog.way === "here" ? qsTr("Change this instance") : qsTr("Make the copy")
            enabled: dialog.move.planState === "ready" && !dialog.gameOpen && (dialog.way === "here" || nameField.text.trim().length > 0)
            onClicked: dialog.move.start(dialog.way, nameField.text, keepWorlds.checked)
        },
        Button {
            visible: dialog.step === "end"
            variant: dialog.job.state === "done" && dialog.job.way === "copy" ? "ghost" : "primary"
            text: qsTr("Close")
            onClicked: dialog.close()
        },
        Button {
            objectName: "moveOpen"
            visible: dialog.step === "end" && dialog.job.state === "done" && dialog.job.way === "copy"
            variant: "primary"
            text: qsTr("Open the copy")
            onClicked: {
                const made = dialog.job.madeId
                dialog.close()
                dialog.openInstanceRequested(made)
            }
        }
    ]
}
