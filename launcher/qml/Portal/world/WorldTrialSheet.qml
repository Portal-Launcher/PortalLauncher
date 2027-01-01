import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// Tries a world on another version in a copy, and says what survived. Three faces of one dialog:
// what to try it on, how far it is, and what came out. It can be closed while the test goes on.
Dialog {
    id: sheet

    property var instance: null
    property var world: null
    property var game: null
    property var worlds: null

    // The pack's own update page takes over from here.
    signal packWanted()

    readonly property bool ofPack: instance !== null && instance.pack !== undefined && instance.pack !== null && String(instance.pack.type || "").length > 0
    readonly property bool hasResult: view.result.outcome !== undefined
    readonly property string face: applying ? "apply" : view.state === "working" ? "working" : hasResult && !picking ? "result" : "pick"
    property bool picking: false
    property bool applying: false
    property bool everyWorld: true
    // The version it is being changed to.
    property string goal: ""
    readonly property var groups: {
        const lines = view.result.lines || []
        return [
            { tone: "fetch", word: qsTr("Only you can download") },
            { tone: "loss", word: qsTr("Lost") },
            { tone: "good", word: qsTr("Stays") },
            { tone: "unknown", word: qsTr("Unknown") },
            { tone: "note", word: qsTr("Makes no difference") }
        ].map(g => ({ tone: g.tone, word: g.word, lines: lines.filter(l => l.tone === g.tone) })).filter(g => g.lines.length > 0)
    }
    // It was tried without a mod the world has something of. The player gets that mod, and then the same test runs again.
    readonly property bool part: view.result.outcome === "part"
    readonly property bool canApply: (view.result.outcome === "works" || view.result.outcome === "loses") && !view.result.stale

    property string mcVersion: ""
    readonly property string loader: instance && instance.loader.length > 0 ? instance.loader : "Vanilla"
    // Newer than what the instance runs: worlds only go forward.
    readonly property var newer: {
        const all = Catalog.versions
        const here = instance ? all.findIndex(v => v.id === instance.mcVersion) : -1
        return here < 0 ? [] : all.slice(0, here).filter(v => v.kind === "release" || snapshots.checked)
    }
    // Without a loader there is nothing more to know than the version. The lists of the loaders can still be on their way.
    readonly property var build: mcVersion.length === 0 ? null : loader === "Vanilla" ? { available: true, version: "", why: "" } : Catalog.loading ? null : (Catalog.loadersFor(mcVersion).find(l => l.loader === loader) || null)
    readonly property var others: worlds && world ? worlds.all.filter(w => w !== world) : []
    readonly property string worldName: world ? world.name : ""

    function show(inst, target) {
        instance = inst
        world = target
        picking = false
        applying = false
        mcVersion = ""
        view.instance = inst
        view.folder = target.folder
        view.worldName = target.name
        view.lab({})
        if (ofPack)
            view.lookForPack()
        pickNewest()
        // The bell can lead here because the last test came to nothing.
        sayWhy()
        open()
    }
    function pickNewest() {
        if (newer.length > 0 && !newer.some(v => v.id === mcVersion))
            mcVersion = newer[0].id
        versionSelect.currentIndex = Math.max(0, newer.findIndex(v => v.id === mcVersion))
    }
    // Why a test did not start, or came to nothing, is said where a version is picked, and not left out beside the answer of
    // an earlier one.
    function sayWhy() {
        if (view.problem.length > 0)
            picking = true
    }
    readonly property string problem: view.problem
    onProblemChanged: sayWhy()
    function go() {
        picking = false
        if (ofPack)
            view.startPack()
        else
            view.start(mcVersion, loader, build ? build.version : "")
        sayWhy()
    }
    function again() {
        if (!part || ofPack || String(view.result.minecraft || "").length === 0) {
            picking = true
            return
        }
        view.start(view.result.minecraft, loader, view.result.loaderVersion || "")
        sayWhy()
    }
    // Does for real what was done to the copy: the backups, the version, and the mods it was tried with.
    function apply() {
        applying = true
        goal = view.result.minecraft
        view.backUp([view.folder].concat(everyWorld ? others.map(w => w.folder) : []))
    }
    function whyOver(over) {
        return over === "version" ? qsTr("The instance is on another version now, so this result is out of date.")
             : over === "mods" ? qsTr("Its mods have changed since this test. Try again before you change the version.")
             : over === "old" ? qsTr("This test is old. Try again before you change the version.")
             : qsTr("You've played the world since this test. Try again before you change the version.")
    }
    // What becomes of the mods, in a sentence or two; empty when they stay as they are.
    function modsWord(result) {
        const off = result.off || []
        const parts = []
        if ((result.updates || 0) > 0)
            parts.push(qsTr("%Ln mods get the versions they were tried with.", "", result.updates))
        if ((result.adds || 0) > 0)
            parts.push(qsTr("%Ln more are added, because those need them.", "", result.adds))
        if (off.length > 0)
            parts.push(qsTr("Switched off, because there is no new version of it in the test: %1.").arg(off.length > 6 ? qsTr("%1 and %Ln more", "", off.length - 5).arg(off.slice(0, 5).join(", ")) : off.join(", ")))
        return parts.join(" ")
    }
    function lab(c) {
        if (c.view !== undefined)
            view.lab(c.view)
        if (c.picking !== undefined)
            picking = c.picking
        return JSON.stringify({ face: face, state: view.state, step: view.step, problem: view.problem, result: view.result, pack: view.pack, packState: view.packState, versions: newer.length, build: build })
    }

    onNewerChanged: if (visible) Qt.callLater(pickNewest)
    onVisibleChanged: view.shown = visible

    WorldTrialView {
        id: view
        onModsBrought: all => {
            const mine = sheet.applying
            sheet.applying = false
            if (all && mine)
                sheet.close()
        }
        onBackedUp: (ok, problem) => {
            if (!ok) {
                sheet.applying = false
                App.toast("error", qsTr("Nothing was changed"), qsTr("The backup did not work: %1").arg(problem))
                return
            }
            if (String(view.result.packVersionId || "").length > 0) {
                sheet.applying = false
                sheet.close()
                App.toast("success", qsTr("Backed up"), qsTr("The pack's own page takes it from here."))
                sheet.packWanted()
            } else if (sheet.game) {
                sheet.game.change(view.result.minecraft, sheet.loader, view.result.loaderVersion || "")
                // It says itself why it did not begin.
                if (sheet.applying && !sheet.game.busy && sheet.instance.mcVersion !== sheet.goal) {
                    view.letBe()
                    sheet.applying = false
                }
            }
        }
    }
    Connections {
        target: sheet.game
        enabled: sheet.applying
        function onFinished(ok) {
            // Its details can be fetched later. Once it is on the new version, the mods have to follow.
            if (ok || (sheet.instance && sheet.instance.mcVersion === sheet.goal))
                view.bringMods()
            else {
                view.letBe()
                sheet.applying = false
            }
        }
    }

    objectName: "worldTrial"
    width: Math.min(560, (parent ? parent.width : 560) - 48)
    // The mods come by the queue like any update, which may have to wait for a connection.
    dismissable: !applying || view.bringing
    title: face === "pick" ? qsTr("Try %1 on another version").arg(worldName)
         : face === "working" ? qsTr("Trying %1 on %2").arg(worldName).arg(view.trying)
         : worldName
    subtitle: face === "pick" ? qsTr("Portal copies the world and your mods, opens the copy in the new version for half a minute and shows what still works. Your own world isn't changed.")
            : face === "working" ? qsTr("This is a copy. You can close this and keep using Portal. You'll get a notification when it's done.")
            : ""

    // ---- What to try it on
    Column {
        visible: sheet.face === "pick"
        width: parent.width
        spacing: 14

        TrialNote {
            objectName: "trialProblem"
            visible: view.problem.length > 0
            urgent: true
            title: qsTr("The test couldn't finish")
            detail: view.problem
        }
        TrialNote {
            visible: view.state === "other"
            title: qsTr("Another world is being tried on %1").arg(view.trying)
            detail: qsTr("One at a time, so the game has the PC to itself.")
        }

        // An instance made from a pack goes to the pack's next version, with everything in it.
        Item {
            visible: sheet.ofPack
            width: parent.width
            height: packLine.height

            Column {
                id: packLine
                width: parent.width
                spacing: 6

                Row {
                    visible: view.packState === "looking"
                    height: Theme.controlHeight
                    spacing: 10
                    Spinner {
                        anchors.verticalCenter: parent.verticalCenter
                        size: 16
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Looking for a newer version of the pack")
                        color: Theme.textMuted
                    }
                }
                Label {
                    visible: view.packState === "ready"
                    width: parent.width
                    text: view.pack.version || ""
                    role: "title"
                    elide: Text.ElideRight
                }
                Label {
                    visible: view.packState !== "looking"
                    width: parent.width
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.3
                    text: view.packState === "ready" ? (String(view.pack.minecraft || "").length > 0 ? qsTr("The newest version of the pack, for Minecraft %1. The mods you added yourself are included.").arg(view.pack.minecraft)
                                                                                                    : qsTr("The newest version of the pack. The mods you added yourself are included."))
                        : view.packState === "github" ? qsTr("Portal can't try a new version of a pack from GitHub, because nobody has checked what is in it.")
                        : view.packState === "newest" ? qsTr("You have the newest version of the pack, so there is nothing to try yet.")
                        : qsTr("The versions of the pack could not be fetched. Check the connection.")
                }
                Button {
                    visible: view.packState === "failed"
                    size: "sm"
                    iconName: "refresh-cw"
                    text: qsTr("Try again")
                    onClicked: view.lookForPack()
                }
            }
        }

        Column {
            visible: !sheet.ofPack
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
                    objectName: "trialVersion"
                    visible: sheet.newer.length > 0
                    width: 220
                    searchable: true
                    searchPlaceholder: qsTr("Find a version")
                    model: sheet.newer.map(v => v.kind === "release" ? v.id : qsTr("%1 (snapshot)").arg(v.id))
                    onActivated: index => sheet.mcVersion = sheet.newer[index].id
                    Accessible.name: qsTr("Minecraft version")
                }
                Row {
                    visible: sheet.newer.length === 0
                    height: Theme.controlHeight
                    spacing: 8

                    Spinner {
                        visible: Catalog.loading
                        anchors.verticalCenter: parent.verticalCenter
                        size: 16
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: Catalog.loading ? qsTr("Loading versions") : Catalog.versions.length === 0 ? qsTr("Could not load versions") : qsTr("This is the newest version")
                        color: Theme.textMuted
                    }
                    Button {
                        visible: !Catalog.loading && Catalog.versions.length === 0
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
                    visible: Catalog.versions.length > 0
                    text: qsTr("Snapshots")
                }
            }
            Label {
                visible: text.length > 0
                width: parent.width
                role: "small"
                color: sheet.build && !sheet.build.available ? Theme.warning : Theme.textDim
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.3
                text: sheet.newer.length === 0 || sheet.loader === "Vanilla" ? ""
                    : !sheet.build ? qsTr("Still looking up %1 for this version.").arg(sheet.loader)
                    : sheet.build.available ? qsTr("With %1 %2 and the builds of your mods for that version.").arg(sheet.loader).arg(sheet.build.version)
                    : qsTr("%1.").arg(sheet.build.why)
            }
        }
        Label {
            width: parent.width
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
            text: qsTr("Minecraft opens without sound and closes again by itself. Don't use its window. This doesn't count as play time, and friends don't see it.")
        }
    }

    // ---- How far it is
    Column {
        visible: sheet.face === "working"
        width: parent.width
        spacing: 2

        Repeater {
            model: [
                { key: "copy", text: qsTr("Copying the world") },
                { key: "fetch", text: qsTr("Fetching %1 and reading what is in your world").arg(view.trying) },
                { key: "start", text: qsTr("Starting Minecraft") },
                { key: "open", text: qsTr("Opening the copy") },
                { key: "look", text: qsTr("Checking the world") },
                { key: "compare", text: qsTr("Closing it and comparing") }
            ]

            Item {
                id: line

                required property var modelData
                required property int index
                readonly property var order: ["copy", "fetch", "start", "open", "look", "compare"]
                readonly property int at: order.indexOf(view.step)
                readonly property bool now: index === at
                readonly property bool done: index < at

                width: parent.width
                height: now && view.progress >= 0 ? 48 : 36
                Accessible.role: Accessible.StaticText
                Accessible.name: done ? qsTr("%1, done").arg(modelData.text) : now ? qsTr("%1, now").arg(modelData.text) : modelData.text

                Behavior on height {
                    enabled: !Theme.reduceMotion
                    NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic }
                }
                Item {
                    width: 20
                    height: 36

                    Spinner {
                        visible: line.now
                        anchors.centerIn: parent
                        size: 16
                    }
                    Icon {
                        visible: line.done
                        anchors.centerIn: parent
                        name: "check"
                        size: 16
                        color: Theme.positive
                    }
                }
                Label {
                    x: 32
                    width: parent.width - 32 - amount.width - 8
                    height: 36
                    verticalAlignment: Text.AlignVCenter
                    text: line.modelData.text
                    role: line.now ? "strong" : "body"
                    color: line.now ? Theme.text : line.done ? Theme.textMuted : Theme.textDim
                    elide: Text.ElideRight
                }
                Label {
                    id: amount
                    visible: line.now && view.progress >= 0
                    anchors.right: parent.right
                    height: 36
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("%1%").arg(Math.floor(Math.max(0, view.progress) * 100))
                    role: "small"
                    tabular: true
                    color: Theme.textMuted
                }
                ProgressBar {
                    visible: line.now && view.progress >= 0
                    x: 32
                    y: 36
                    width: parent.width - 32
                    implicitHeight: 3
                    value: Math.max(0, view.progress)
                }
            }
        }
        Item {
            width: 1
            height: 10
            visible: asks.visible
        }
        TrialNote {
            id: asks
            objectName: "trialAsks"
            visible: view.asking
            urgent: true
            title: qsTr("Minecraft may be asking something")
            detail: qsTr("Answer in its window. Your choice only affects the copy.")
        }
    }

    // ---- What came out
    Column {
        visible: sheet.face === "result" || sheet.face === "apply"
        width: parent.width
        spacing: 16

        // The one thing here that still asks for something, so it leads.
        TrialNote {
            objectName: "trialLeft"
            visible: view.left !== 0 && !sheet.applying
            urgent: true
            title: view.left < 0 ? qsTr("The mods weren't updated") : qsTr("%Ln mods weren't updated", "", view.left)
            detail: qsTr("The instance is on the new version. Update the mods before you open a world in it, or everything your worlds have from them is lost. The backups are made.")

            Button {
                objectName: "trialBring"
                size: "sm"
                variant: "primary"
                text: view.bringing ? qsTr("Updating them") : qsTr("Update them")
                busy: view.bringing
                enabled: !view.bringing
                onClicked: view.bringMods()
            }
            Button {
                size: "sm"
                variant: "ghost"
                text: qsTr("I'll do it myself")
                enabled: !view.bringing
                onClicked: view.letBe()
            }
        }
        Column {
            width: parent.width
            spacing: 4
            Label {
                objectName: "trialTitle"
                width: parent.width
                text: view.result.title || ""
                role: "heading"
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Label {
                width: parent.width
                text: view.result.detail || ""
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.3
            }
        }
        // What it found, sorted by what it means for the world, the worst first.
        Repeater {
            model: sheet.groups

            Column {
                id: group

                required property var modelData
                width: parent.width
                spacing: 8

                Label {
                    width: parent.width
                    text: group.modelData.word
                    role: "group"
                    color: group.modelData.tone === "loss" ? Theme.warning : group.modelData.tone === "good" ? Theme.positive : Theme.textDim
                    Accessible.role: Accessible.Heading
                }
                Repeater {
                    model: group.modelData.lines
                    TrialNote {
                        id: found

                        required property var modelData
                        readonly property string page: String(modelData.page || "")
                        title: modelData.title
                        detail: modelData.detail

                        Button {
                            visible: found.page.length > 0
                            size: "sm"
                            iconName: "external-link"
                            text: qsTr("Open its page")
                            Accessible.name: qsTr("Open the page of %1").arg(found.title)
                            onClicked: App.openExternal(found.page)
                        }
                    }
                }
            }
        }
        Label {
            width: parent.width
            role: "small"
            color: view.result.stale && view.left === 0 ? Theme.warning : Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
            text: !sheet.hasResult ? ""
                : view.result.stale && view.left === 0 ? qsTr("Tried on %1, %2. %3").arg(view.result.target).arg(Format.agoInside(view.result.at)).arg(sheet.whyOver(view.result.over))
                : qsTr("Tried on %1, %2.").arg(view.result.target).arg(Format.agoInside(view.result.at))
        }
    }

    foot: Column {
        visible: (sheet.face === "result" || sheet.face === "apply") && (sheet.canApply || sheet.applying)
        width: parent ? parent.width : 0
        spacing: 8

        Label {
            width: parent.width
            text: sheet.others.length === 0 ? qsTr("Portal backs up the world before changing the version. That backup is the only way back to %1.").arg(sheet.instance ? sheet.instance.mcVersion : "")
                : qsTr("This changes the whole instance, including %Ln other worlds that weren't tested. The backups are the only way back to %1.", "", sheet.others.length).arg(sheet.instance ? sheet.instance.mcVersion : "")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
        Label {
            objectName: "trialMods"
            visible: text.length > 0
            width: parent.width
            text: String(view.result.packVersionId || "").length > 0 ? "" : sheet.modsWord(view.result)
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
        CheckBox {
            visible: sheet.others.length > 0
            enabled: !sheet.applying
            checked: sheet.everyWorld
            text: qsTr("Back up the other %Ln worlds too", "", sheet.others.length)
            onToggled: sheet.everyWorld = checked
        }
    }

    actions: [
        Button {
            visible: sheet.face !== "apply" || view.bringing
            variant: "ghost"
            text: sheet.face === "pick" && sheet.hasResult ? qsTr("Back") : sheet.face === "working" || view.bringing ? qsTr("Hide") : sheet.face === "pick" ? qsTr("Cancel") : qsTr("Close")
            onClicked: sheet.face === "pick" && sheet.hasResult ? sheet.picking = false : sheet.close()
        },
        Button {
            objectName: "trialStop"
            visible: sheet.face === "working"
            text: qsTr("Stop the test")
            onClicked: view.stop()
        },
        Button {
            objectName: "trialAgain"
            visible: sheet.face === "result"
            variant: sheet.part ? "primary" : "secondary"
            text: view.result.stale || sheet.part ? qsTr("Try again") : qsTr("Try another version")
            onClicked: sheet.again()
        },
        Button {
            objectName: "trialApply"
            visible: sheet.face === "apply" || (sheet.face === "result" && sheet.canApply)
            // Losing something is the player's to choose, and then not what the dialog pushes.
            variant: view.result.outcome === "works" ? "primary" : "ghost"
            text: view.backingUp ? qsTr("Backing up") : view.bringing ? qsTr("Updating the mods") : sheet.applying ? qsTr("Changing") : qsTr("Change version")
            busy: sheet.applying
            enabled: !sheet.applying && !(sheet.instance && (sheet.instance.running || sheet.instance.launching))
            onClicked: sheet.apply()
        },
        Button {
            objectName: "trialStart"
            visible: sheet.face === "pick"
            variant: "primary"
            iconName: "flask-conical"
            text: qsTr("Try it")
            enabled: view.state === "none" && (sheet.ofPack ? view.packState === "ready" : sheet.newer.length > 0 && sheet.build !== null && sheet.build.available)
            onClicked: sheet.go()
        }
    ]
}
