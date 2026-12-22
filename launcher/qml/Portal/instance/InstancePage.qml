import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords

// Everything about one instance. The banner on top shrinks to a slim bar as
// the open tab scrolls, so long lists get the height.
Item {
    id: page

    property var instance: null
    // Where a controller starts on the page: Play.
    readonly property string padStart: "instancePlay"
    property string tab: "overview"
    // Set by the shell: false while another page is open, or while a game is
    // running and the launcher is in the background. Nothing here ticks or reads then.
    property bool active: true

    signal navigate(string page, var args)
    signal backRequested()

    function openPackVersions() {
        const key = InstanceWords.packProjectKey(instance ? instance.pack : null)
        if (key.length > 0)
            navigate("discover", { projectId: key, type: "modpack", projectTab: "versions", packInstanceId: instance.instanceId })
    }

    // With no instance there is nothing to play or edit; the shell says so over the page.
    enabled: instance !== null

    readonly property var detail: info
    // The page takes its accent from the instance's cover; the launcher's own when the cover has no colour.
    readonly property color tint: InstanceWords.tint(instance ? instance.coverColor : "transparent", Theme.dark, Theme.window, Theme.accent)
    readonly property int gutter: 28
    readonly property real usable: Math.max(240, width - gutter * 2)
    readonly property real heroFull: height < 620 ? 148 : 232
    readonly property real heroCompact: 64
    readonly property real tabsHeight: 44

    // Tabs lay their content out below fullInset and pin their toolbars at inset.
    readonly property real fullInset: heroFull + tabsHeight
    readonly property real inset: heroHeight + tabsHeight
    // `built` is read so that this is asked again when a tab finishes loading: looking a tab up goes
    // through the repeater, which does not say when one of its loaders gets its item.
    readonly property Item currentTab: slots.built >= 0 ? slots.itemFor(tab) : null
    readonly property real scrollY: currentTab ? Math.max(0, currentTab.scrollY) : 0
    property real heroHeight: Math.max(heroCompact, heroFull - scrollY)
    property bool settling: false
    // Tabs that have been shown for the instance on screen. Pointing the page at another
    // instance keeps only the open one, so the others are not rebound until somebody opens them.
    property var visited: ({})
    property var shownFor: null

    readonly property var tabKeys: ["overview", "content", "worlds", "servers", "screenshots", "stats", "logs", "settings"]
    readonly property var tabSources: ({
        "overview": "InstanceOverviewTab.qml",
        "content": "InstanceContentTab.qml",
        "worlds": "InstanceWorldsTab.qml",
        "servers": "InstanceServersTab.qml",
        "screenshots": "InstanceScreenshotsTab.qml",
        "stats": "InstanceStatsTab.qml",
        "logs": "InstanceLogsTab.qml",
        "settings": "InstanceSettingsTab.qml"
    })

    // `then` is given the tab once it is there; one nobody has opened yet is still to be built.
    function openTab(key, then) {
        tabTask = then ? { key: key, instance: instance, run: then } : null
        if (key !== tab) {
            settling = true
            tab = key
            settle.restart()
        }
        if (then)
            Qt.callLater(runTabTask)
    }

    property var tabTask: null
    function runTabTask() {
        const task = tabTask
        const open = task ? slots.itemFor(task.key) : null
        if (!open || task.instance !== instance)
            return
        tabTask = null
        task.run(open)
    }

    function stepTab(delta) {
        const i = tabKeys.indexOf(tab)
        openTab(tabKeys[(i + delta + tabKeys.length) % tabKeys.length])
    }

    function showShot(index) {
        lightbox.show(index)
    }
    // `ids`: the pictures to step through, null for all; `done` is told which one was on at the end.
    function showShots(ids, id, done) {
        lightbox.showFrom(ids, id, done)
    }
    // The gallery with only what was taken in one place (a key of the screenshots' places).
    function openPlace(key) {
        openTab("screenshots", gallery => gallery.showPlace(key))
    }

    function confirm(title, detailText, actionLabel, action) {
        refusedShots = []
        confirmer.ask(title, detailText, actionLabel, action)
    }

    // A change that was made at once and can be taken back from the message in the top
    // bar. Messages queue up there, so each keeps its own action until it is pressed
    // (the window holds five at most). Each acts on the instance shown here, so they go
    // when the page moves to another one.
    readonly property string undoKey: "instance.undo:page:"
    // The pictures the open question is about, when it is the one about a recycle bin that took nothing.
    property var refusedShots: []
    property var undoActions: ({})
    property int undoSerial: 0

    function offerUndo(message, undo) {
        const serial = ++undoSerial
        const next = {}
        for (let i = serial - 40; i < serial; i++) {
            if (undoActions[i] !== undefined)
                next[i] = undoActions[i]
        }
        next[serial] = undo
        undoActions = next
        App.toastAction("success", message, "", qsTr("Undo"), undoKey + serial)
    }

    // One after the other within a moment is one message, and its Undo brings all of them back.
    property var joined: ({})
    function offerJoined(group, say, undo) {
        const was = joined[group]
        const goesOn = was !== undefined && Date.now() - was.at < 7000 && undoActions[was.serial] !== undefined
        const undos = goesOn ? was.undos.concat([undo]) : [undo]
        if (goesOn)
            App.withdrawToasts(undoKey + was.serial)
        offerUndo(say(undos.length), () => undos.slice().reverse().forEach(run => run()))
        joined[group] = { serial: undoSerial, at: Date.now(), undos: undos }
    }

    function takeUndo(actionKey) {
        const serial = Number(actionKey.slice(undoKey.length))
        const run = undoActions[serial]
        if (run === undefined)
            return
        const next = Object.assign({}, undoActions)
        delete next[serial]
        undoActions = next
        run()
    }

    // After a crash: puts the mods back to the last set that closed the game cleanly.
    function goBackToGood(snapshot) {
        const content = info.content
        if (!snapshot || content.restoreSnapshot(snapshot.snapshotId) === 0)
            return
        const changeId = content.history[0].changeId
        info.health.dismissCrash()
        offerUndo(qsTr("Went back to %1").arg(InstanceWords.workingSetName(snapshot.when)), () => content.undo(changeId))
    }

    // After a crash that began with an update: puts that one mod back. Going back takes the update
    // out of History and says itself how it went, so there is nothing here to undo.
    function undoModUpdate(mod) {
        const content = info.content
        if (!mod || !content.rollback(mod))
            return
        info.health.dismissCrash()
    }

    // Loads a tab nobody has opened yet, so it is ready by the time someone does.
    function warm(key) {
        if (visited[key] === true)
            return
        const next = Object.assign({}, visited)
        next[key] = true
        visited = next
    }

    // Sharing, inviting, pushing and getting an update all happen in the share flow of the Friends area.
    function share(view) {
        if (instance)
            ShareFlow.share(instance, view || "")
    }

    // Home's crash row sends the way out it offered. The files may still be being read here, so it is taken
    // once the same way is on offer, and only once for one visit (the shell hands the page its arguments again
    // whenever the library changes).
    property var crashAsk: null
    property var crashAskFrom: null
    function takeCrashAction(key, from) {
        if (from === crashAskFrom)
            return
        crashAskFrom = from
        crashAsk = { key: key, instance: instance, until: Date.now() + 15000 }
        crashAskTimer.restart()
    }
    Timer {
        id: crashAskTimer
        interval: 150
        repeat: true
        onTriggered: {
            const ask = page.crashAsk
            if (!ask || ask.instance !== page.instance || Date.now() > ask.until) {
                // Another instance, or the crash had its answer elsewhere: nothing is done blindly.
                page.crashAsk = null
                stop()
                return
            }
            if (!info.health.crashActions.some(w => w.key === ask.key))
                return
            page.crashAsk = null
            stop()
            page.runCrashAction(ask.key)
        }
    }

    // What the launcher can do about the last crash, by the key the health checks give it (see CrashLadder).
    function runCrashAction(key) {
        const way = info.health.crashActions.find(w => w.key === key) || {}
        // A way of fixing the crash was tried: for the play statistics, the next game says whether it worked.
        if (key !== "note" && key !== "log")
            Together.fixTried(instance.instanceId)
        switch (key) {
        case "undo":
            undoModUpdate(info.content.find(info.health.crash.culprit))
            break
        case "goBack":
            goBackToGood(info.health.lastGood)
            break
        case "fix":
            turnOffSuspect(way.value)
            break
        case "hunt":
            startHunt()
            break
        case "resume":
            resumeHunt()
            break
        case "getJava":
            // Fetched from the row itself when the version is known; the settings tab has the rest.
            if (way.value > 0)
                info.health.getJava()
            else
                openTab("settings")
            break
        case "getDependency":
            // Discover on the name, for this instance: the player picks the build that fits.
            navigate("discover", { type: "mod", instanceId: instance.instanceId, query: way.value || "" })
            break
        case "note":
            info.health.copyNote()
            break
        case "log":
            openTab("logs")
            break
        default: {
            const said = info.health.act(key)
            if (!said || !said.title)
                return
            if (said.undo)
                offerUndo(said.title, () => info.health.undoAct(said.token))
            else
                App.toast("success", said.title, said.detail || "")
        }
        }
    }

    // After a crash: plays without the suspect, with Undo in the message.
    function turnOffSuspect(fileId) {
        const content = info.content
        const mod = content.byId(fileId || "")
        if (!mod || !mod.enabled || instance.running || instance.launching)
            return
        content.setEnabled([mod], false)
        // Another program has it open; that has been said.
        if (mod.enabled)
            return
        const changeId = content.history[0].changeId
        info.health.dismissCrash()
        offerUndo(qsTr("%1 is off").arg(mod.name), () => content.undo(changeId))
    }

    // The search for the mod that breaks the game, in its own dialog.
    function startHunt() {
        whenBuilt(hunt, item => item.open())
    }

    function resumeHunt() {
        if (info.health.resumeHunt())
            whenBuilt(hunt, item => item.open())
    }

    // Minecraft version, loader and loader build. focus "loader" opens it ready to add a loader.
    function changeGame(focus) {
        if (!instance)
            return
        whenBuilt(gameDialog, item => item.show(instance, info.loaderVersion, focus || ""))
    }

    // The same from the command palette, where nothing says yet whether it can be done now.
    function askChangeGame() {
        if (instance.running || instance.launching)
            App.toast("info", qsTr("Close the game first"), qsTr("The version of %1 can be changed while it is not running.").arg(instance.name))
        else
            changeGame("")
    }

    function duplicate() {
        if (instance)
            whenBuilt(duplicateDialog, item => item.show(instance))
    }

    function exportInstance() {
        if (instance)
            whenBuilt(exportDialog, item => item.show(instance))
    }

    // Dialogs are built the first time they are asked for.
    function whenBuilt(loader, action) {
        if (loader.item) {
            action(loader.item)
            return
        }
        loader.pending = action
        loader.active = true
    }

    // What a scripted run asks the page about itself: the open tab and what the backend says now.
    function probe() {
        const out = {
            tab: tab,
            name: instance ? instance.name : "",
            mcVersion: instance ? instance.mcVersion : "",
            loader: instance ? instance.loader : "",
            loaderVersion: instance ? instance.loaderVersion : "",
            cover: instance ? String(instance.cover) : "",
            tint: String(tint),
            content: { loading: info.content.loading, counts: info.content.counts, enabled: info.content.enabledCount, updates: info.content.updateCount },
            settings: { memoryMb: info.settings.memoryMb, memoryDefaultMb: info.settings.memoryDefaultMb, backupOnLaunch: info.settings.backupOnLaunch, windowWidth: info.settings.windowWidth, notes: info.settings.notes },
            worlds: info.worlds.all.length,
            servers: info.servers.all.length,
            screenshots: info.screenshots.all.length,
            log: { selected: info.log.selectedLog, available: info.log.logs, lines: info.log.lines.count, errors: info.log.errorCount, warnings: info.log.warningCount, crashLine: info.log.crashLine },
            problems: info.health.problems.length,
            hero: heroHeight,
            active: active,
            enabled: enabled,
            logReading: info.log.active,
            warming: idle.running,
            bound: info.bound,
            snapshots: info.content.snapshots.length,
            lastGood: info.health.lastGood,
            lastGoodDiff: info.health.lastGoodDiff,
            crashActions: info.health.crashActions.map(a => a.key),
            crash: info.health.crash,
            hunt: info.health.hunt,
            pinned: info.content.items.filter(it => it.pinned).map(it => it.name),
            versionsState: info.content.versionsState,
            sharing: { role: info.sharing.role, membersKnown: info.sharing.membersKnown, members: info.sharing.members.length },
            game: { mcVersion: instance ? instance.mcVersion : "", loader: instance ? instance.loader : "", loaderVersion: info.loaderVersion, busy: info.game.busy },
            environment: info.settings.environment,
            jvmArgs: info.settings.jvmArgs,
            transfer: info.transfer.busy,
            performance: { boost: info.settings.boost, startupSeconds: info.performance.startupSeconds, usualStartupSeconds: info.performance.usualStartupSeconds, launches: info.performance.launchCount }
        }
        if (currentTab && currentTab.probe)
            out.tabState = currentTab.probe()
        // For a script that waits for the open tab to have everything it reads.
        out.tabReady = !!(out.tabState && out.tabState.ready)
        return out
    }

    // Discover is the place to add content: it opens on this kind, with this instance as the one to install into.
    function addContent(kind) {
        if (!instance)
            return
        const types = { mod: "mod", resourcepack: "resourcepack", shaderpack: "shader", datapack: "datapack" }
        navigate("discover", { type: types[kind] || "mod", instanceId: instance.instanceId })
    }

    function personalize() {
        if (!instance)
            return
        if (personalizer.item)
            personalizer.item.show(instance)
        else
            personalizer.active = true
    }

    // The instance goes to the recycle bin; the window offers to bring it back. What the delete
    // really gives back is worked out while the question is up: mods other instances share stay.
    property string deleteMeasuring: ""

    function deleteDetail(frees, sharedBytes, sharedFiles, others) {
        const undo = qsTr("It goes to the recycle bin, and a message right after lets you undo it.")
        if (frees < 0)
            return undo
        let text = qsTr("%1 comes back once the bin is emptied.").arg(InstanceWords.bytes(frees))
        if (sharedFiles > 0)
            text += " " + qsTr("%1 (%2) stay, since %3.").arg(Format.count(sharedFiles, qsTr("1 of its mods"), qsTr("%1 of its mods"))).arg(InstanceWords.bytes(sharedBytes))
                    .arg(Format.count(others, qsTr("another instance uses them too"), qsTr("%1 other instances use them too")))
        return undo + " " + text
    }

    function deleteInstance() {
        if (!instance)
            return
        const target = instance
        deleteMeasuring = target.instanceId
        Storage.measureDelete(target.instanceId)
        confirm(qsTr("Delete \"%1\"?").arg(target.name), deleteDetail(-1, 0, 0, 0), qsTr("Delete"), () => {
            backRequested()
            Library.remove(target)
        })
    }

    Connections {
        target: Storage
        function onDeleteMeasured(instanceId, frees, sharedBytes, sharedFiles, others) {
            if (instanceId === page.deleteMeasuring && confirmer.visible)
                confirmer.subtitle = page.deleteDetail(frees, sharedBytes, sharedFiles, others)
        }
    }

    function rename() {
        openTab("settings", settings => settings.focusName())
    }

    function markVisited() {
        if (visited[tab] === true)
            return
        const next = Object.assign({}, visited)
        next[tab] = true
        visited = next
    }

    // The shell hands the keyboard to the page when it comes in; the keys belong to the open tab.
    function focusTab() {
        // Asked directly: currentTab still holds the previous tab while tab is changing.
        const open = slots.itemFor(tab)
        if (open)
            open.forceActiveFocus()
    }

    // The shell's Ctrl+F asks the open page first; only tabs with a search field take it. False
    // when the open one has none, so the shell can offer its own search instead.
    function focusSearch() {
        if (!currentTab || !currentTab.focusSearch)
            return false
        currentTab.focusSearch()
        return true
    }

    onActiveFocusChanged: if (activeFocus) focusTab()
    onTabChanged: {
        if (tabTask && tabTask.key !== tab)
            tabTask = null
        tabs.current = tab
        markVisited()
        focusTab()
    }
    onInstanceChanged: {
        if (instance === shownFor)
            return
        shownFor = instance
        tabTask = null
        undoActions = {}
        App.withdrawToasts(undoKey)
        const only = {}
        only[tab] = true
        visited = only
        // Another instance starts the wait over.
        warming = false
        warming = true
    }
    Component.onCompleted: markVisited()

    // Hooks for scripted lab runs: { what: "dataset" | "flood" | "select" | "shot" | "hunt" | "restore" | "addServer", ... }
    property var labCommand: null
    onLabCommandChanged: {
        const c = labCommand
        if (!c)
            return
        switch (c.what) {
        case "dataset": info.dataset = c.name; break
        case "flood": info.log.floodRate = c.rate; break
        case "shot": lightbox.show(c.index); break
        case "hunt": startHunt(); break
        // The game's part in a test of the search, played from the files as they are (see InstanceHunt::lab).
        case "standin": case "dropFile": info.health.lab(c); break
        case "killHunt": if (hunt.item) hunt.item.close(); break
        case "game": changeGame(c.focus); break
        case "duplicate": duplicate(); break
        case "delete": deleteInstance(); break
        case "export": exportInstance(); break
        case "exportTo": whenBuilt(exportDialog, item => { item.format = c.format || "zip"; item.start(c.file) }); break
        case "crashAction": runCrashAction(c.key); break
        case "boost": info.settings.boost = c.on !== false; break
        // Scripted runs cannot start the game, so they ask for the set a clean exit would have saved.
        case "captureGood": if (info.content.lab) info.content.lab({ what: "captureGood", when: c.when || (info.health.crash ? info.health.crash.when - 3600000 : Date.now()) }); break
        case "importWorld": info.worlds.importFrom([c.file]); break
        default:
            if (currentTab && currentTab.lab)
                currentTab.lab(c)
        }
    }

    // The banner follows the instance at once. The lists behind the tabs follow in stages: the
    // open tab's first, the others when their tab is opened or a moment later (see InstanceDetail).
    InstanceDetail {
        id: info
        instance: page.instance
        view: page.tab
    }

    // Content is where people go next; build it while the overview is being read.
    // It waits for the page to be on screen.
    property bool warming: true
    Timer {
        id: idle
        interval: 450
        repeat: true
        running: page.active && page.warming && page.instance !== null
        onTriggered: {
            if (!info.ready.content || info.content.loading)
                return
            page.warming = false
            page.warm("content")
        }
    }

    Timer {
        id: settle
        interval: Theme.slow + 60
        onTriggered: page.settling = false
    }

    Behavior on heroHeight {
        enabled: page.settling
        NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Tab && (event.modifiers & Qt.ControlModifier)) {
            stepTab(1)
        } else if (event.key === Qt.Key_Backtab && (event.modifiers & Qt.ControlModifier)) {
            stepTab(-1)
        } else if ((event.modifiers & Qt.AltModifier) && event.key >= Qt.Key_1 && event.key <= Qt.Key_8) {
            openTab(tabKeys[event.key - Qt.Key_1])
        } else {
            return
        }
        event.accepted = true
    }

    Item {
        id: slots
        anchors.fill: parent
        // Long lists scroll under the banner; nothing may show above the page.
        clip: true
        // Counts every tab that comes or goes.
        property int built: 0

        function itemFor(key) {
            for (let i = 0; i < repeater.count; i++) {
                const loader = repeater.itemAt(i)
                if (loader && loader.key === key)
                    return loader.item
            }
            return null
        }

        Repeater {
            id: repeater
            model: page.tabKeys

            Loader {
                id: slot

                required property string modelData
                readonly property string key: modelData
                readonly property bool current: page.tab === key
                readonly property bool wanted: page.instance !== null && page.visited[key] === true

                anchors.fill: parent
                visible: current
                asynchronous: true
                // A tab is built when it is first wanted and let go when the page moves to another
                // instance. One that is still being built is left to finish first: taking it away half
                // made upsets the engine.
                function settle() {
                    if (wanted && status === Loader.Null)
                        setSource(page.tabSources[key], { host: page })
                    else if (!wanted && status === Loader.Ready)
                        Qt.callLater(release)
                }

                // The rows of its lists go first, in a turn of their own: a list makes the next ones ahead
                // of time, and one of them may be half made.
                function release() {
                    if (wanted || status !== Loader.Ready)
                        return
                    if (item.built === true) {
                        item.built = false
                        Qt.callLater(release)
                    } else {
                        source = ""
                    }
                }

                function fill() {
                    if (wanted && item && item.built !== undefined)
                        item.built = true
                }

                onWantedChanged: {
                    settle()
                    fill()
                }
                onStatusChanged: settle()
                onItemChanged: slots.built++
                onCurrentChanged: if (current) enter.restart()
                onLoaded: {
                    if (current)
                        item.forceActiveFocus()
                    // Lists get their rows a turn after the tab is finished, never while it is being built.
                    Qt.callLater(() => {
                        slot.fill()
                        page.runTabTask()
                    })
                }

                NumberAnimation {
                    id: enter
                    target: slot
                    property: "opacity"
                    from: 0
                    to: 1
                    duration: Theme.fast
                }
            }
        }
    }

    // What stands in for a tab that is still being built: the shape of what is coming, so the page
    // under the banner is never an empty sheet, and what arrives lands where its stand-in was.
    Loader {
        id: standIn
        y: page.fullInset + 20
        x: page.gutter
        width: page.usable
        active: page.instance !== null && page.currentTab === null
        sourceComponent: page.tab === "overview" ? overviewShape : listShape
    }
    Component {
        id: overviewShape

        // The overview's own build: its first line, the last world, and the panel of facts beside.
        Item {
            readonly property bool wide: page.usable >= 780
            readonly property real mainWidth: wide ? Math.round((page.usable - 16) * 0.62) : page.usable

            Item {
                width: parent.mainWidth
                height: 40

                Skeleton { y: 2; width: 17; height: 17; radius: 9 }
                Skeleton { x: 28; y: 3; width: 150; height: 11 }
                Skeleton { x: 28; y: 23; width: Math.min(280, parent.width - 40); height: 9 }
            }
            Skeleton { y: 56; width: 64; height: 14 }
            Rectangle {
                y: 94
                width: parent.mainWidth
                height: 84
                radius: Theme.radiusLg
                color: Theme.surface
                border.width: 1
                border.color: Theme.line

                Skeleton { x: 16; y: 14; width: 56; height: 56; radius: 10 }
                Skeleton { x: 88; y: 26; width: Math.min(220, parent.width - 220); height: 12 }
                Skeleton { x: 88; y: 48; width: Math.min(140, parent.width - 260); height: 9 }
            }
            Rectangle {
                visible: parent.wide
                x: parent.mainWidth + 16
                width: page.usable - x
                height: 4 * 46 + 8
                radius: Theme.radiusLg
                color: Theme.surface
                border.width: 1
                border.color: Theme.line

                Repeater {
                    model: 4

                    Item {
                        required property int index
                        x: 16
                        y: 4 + index * 46
                        width: parent.width - 32
                        height: 46

                        Skeleton { y: 17; width: 52; height: 9 }
                        Skeleton { x: 96; y: 16; width: Math.min(120 + (index * 37) % 60, parent.width - 110); height: 11 }
                    }
                }
            }
        }
    }
    Component {
        id: listShape

        Column {
            y: 40
            spacing: 20

            Repeater {
                model: 7

                Row {
                    required property int index
                    spacing: 12
                    Skeleton { width: 36; height: 36; radius: 8 }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 7
                        Skeleton { width: 150 + (index * 53) % 130; height: 10 }
                        Skeleton { width: 220 + (index * 71) % 180; height: 8 }
                    }
                }
            }
        }
    }

    // Tab strip, pinned under the banner.
    Rectangle {
        id: strip
        y: page.heroHeight
        width: parent.width
        height: page.tabsHeight
        color: Theme.window
        z: 2

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
        }

        Tabs {
            id: tabs
            objectName: "instanceTabs"
            accent: page.tint
            x: page.gutter - 12
            y: 4
            width: parent.width - x - page.gutter
            current: page.tab
            onPicked: key => page.openTab(key)
            tabs: [
                { key: "overview", label: qsTr("Overview") },
                // A count shows once its list speaks for this instance, never the one left over from the last.
                { key: "content", label: qsTr("Content"), count: !info.ready.content || info.content.loading ? undefined : Number(info.content.count).toLocaleString(Qt.locale(), "f", 0) },
                { key: "worlds", label: qsTr("Worlds"), count: info.ready.worlds && info.worlds.all.length > 0 ? info.worlds.all.length : undefined },
                { key: "servers", label: qsTr("Servers"), count: info.ready.servers && info.servers.all.length > 0 ? info.servers.all.length : undefined },
                { key: "screenshots", label: qsTr("Screenshots"), count: info.ready.screenshots && info.screenshots.all.length > 0 ? info.screenshots.all.length : undefined },
                { key: "stats", label: qsTr("Statistics") },
                { key: "logs", label: qsTr("Logs") },
                { key: "settings", label: qsTr("Settings") }
            ]
        }
    }

    InstanceHero {
        id: hero
        width: parent.width
        height: page.heroHeight
        z: 3
        instance: page.instance
        detail: info
        tint: page.tint
        collapse: (page.heroFull - page.heroHeight) / (page.heroFull - page.heroCompact)
        onBack: page.backRequested()
        onOpenTab: key => page.openTab(key)
        onRenameRequested: page.rename()
        onPersonalizeRequested: page.personalize()
        onChangeGameRequested: page.changeGame("")
        onDuplicateRequested: page.duplicate()
        onExportRequested: page.exportInstance()
        onShareRequested: view => page.share(view)
        onDeleteRequested: page.deleteInstance()
          onPackVersionsRequested: page.openPackVersions()
    }

    // Name, icon and cover are the library's own dialog, built the first time it is asked for.
    Loader {
        id: personalizer
        active: false
        source: "../library/PersonalizeDialog.qml"
        onLoaded: item.show(page.instance)
    }

    InstanceLightbox {
        id: lightbox
        shots: info.screenshots
        // Closed while its own Undo was still up: the window offers it from here.
        onUndoLeft: (name, count, tokens) => page.offerShots(name, count, tokens)
    }
    // Deleted one after the other they are one message, like offerJoined. The files know where they were, so this
    // one works whichever instance is shown by then.
    readonly property string shotKey: "instance.undo:shot:"
    property var lastShots: null
    function offerShots(name, count, tokens) {
        const was = lastShots !== null && Date.now() - lastShots.at < 7000 ? lastShots : null
        const all = was ? was.tokens.concat(tokens) : tokens
        const many = was ? was.count + count : count
        if (was)
            App.withdrawToasts(shotKey + was.tokens.join(","))
        lastShots = { tokens: all, count: many, at: Date.now() }
        App.toastAction("success", many === 1 ? qsTr("Deleted %1").arg(name) : qsTr("Deleted %1 screenshots").arg(many), "", qsTr("Undo"), shotKey + all.join(","))
    }
    // A deleted screenshot goes to the recycle bin; the message says so and offers it back.
    Connections {
        target: info.screenshots
        function onRemoved(name, count, token) {
            // The viewer says it itself, where the message would cover its buttons.
            if (token === 0)
                App.toast("success", count === 1 ? qsTr("Deleted %1").arg(name) : qsTr("Deleted %1 screenshots").arg(count), "")
            else if (!lightbox.visible)
                page.offerShots(name, count, [token])
        }
        // The recycle bin did not take them. They are still there, and only go for good when the player says so.
        function onRefused(more) {
            // Deleted one after the other they come one by one, and the open question is about all of them.
            const ids = page.refusedShots.concat(more)
            page.confirm(ids.length === 1 ? qsTr("Delete this screenshot for good?") : qsTr("Delete %1 screenshots for good?").arg(ids.length),
                         qsTr("The recycle bin did not take %1. This cannot be undone.").arg(ids.length === 1 ? qsTr("it") : qsTr("them")),
                         qsTr("Delete for good"), () => info.screenshots.removeForGood(ids))
            page.refusedShots = ids
        }
    }

    // Deleting sends the world to the backups, so it is one click to take back. Said once it is done.
    Connections {
        target: info.worlds
        function onWorldRemoved(world, name) {
            page.offerUndo(qsTr("Moved \"%1\" to backups").arg(name), () => info.worlds.restoreRemoved(world))
        }
    }

    component LazyDialog: Loader {
        property var pending: null
        active: false
        onLoaded: {
            if (pending)
                pending(item)
            pending = null
        }
    }

    LazyDialog {
        id: gameDialog
        sourceComponent: InstanceGameDialog {
            game: info.game
        }
    }
    LazyDialog {
        id: duplicateDialog
        sourceComponent: InstanceDuplicateDialog {
            transfer: info.transfer
            onCopied: made => {
                if (!made) {
                    App.toast("success", qsTr("Copy made"), qsTr("It is in your library."))
                    return
                }
                page.madeCopy = made
                App.toastAction("success", qsTr("Made %1").arg(made.name), "", qsTr("Open"), "instance.openCopy")
            }
        }
    }
    LazyDialog {
        id: exportDialog
        sourceComponent: InstanceExportDialog {
            transfer: info.transfer
        }
    }

    // The copy the last duplicate made, for the Open button of its message.
    property var madeCopy: null

    InstanceConfirm {
        id: confirmer
        onClosed: page.refusedShots = []
    }

    Connections {
        target: App
        function onToastActionTriggered(actionKey) {
            if (actionKey.startsWith(page.undoKey))
                page.takeUndo(actionKey)
            else if (actionKey.startsWith(page.shotKey)) {
                page.lastShots = null
                for (const token of actionKey.slice(page.shotKey.length).split(",").reverse())
                    info.screenshots.undoRemove(Number(token))
            }
            else if (actionKey === "instance.openCopy" && page.madeCopy)
                page.navigate("instance", { id: page.madeCopy.instanceId })
        }
    }

    // The search's dialog, built the first time it is asked for.
    LazyDialog {
        id: hunt
        sourceComponent: InstanceHuntDialog {
            health: info.health
            content: info.content
            instance: page.instance
            onFinished: said => {
                if (!said || !said.title)
                    return
                if (said.undo) {
                    const content = info.content
                    const changeId = content.history[0].changeId
                    page.offerUndo(said.title, () => content.undo(changeId))
                } else {
                    App.toast("success", said.title, said.detail || "")
                }
            }
            onUpdateRequested: mod => {
                info.content.updateNow(mod)
                App.toast("success", qsTr("Updating %1 to %2").arg(mod.name).arg(mod.updateVersion), qsTr("Everything else is back the way it was."))
            }
        }
    }
}
