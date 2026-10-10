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
    property string tab: "overview"
    // Set by the shell: false while another page is open, or while a game is
    // running and the launcher is in the background. Nothing here ticks or reads then.
    property bool active: true

    signal navigate(string page, var args)
    signal backRequested()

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
    readonly property Item currentTab: slots.itemFor(tab)
    readonly property real scrollY: currentTab ? Math.max(0, currentTab.scrollY) : 0
    property real heroHeight: Math.max(heroCompact, heroFull - scrollY)
    property bool settling: false
    // Tabs that have been shown for the instance on screen. Pointing the page at another
    // instance keeps only the open one, so the others are not rebound until somebody opens them.
    property var visited: ({})
    property var shownFor: null

    readonly property var tabKeys: ["overview", "content", "worlds", "servers", "screenshots", "logs", "settings"]
    readonly property var tabSources: ({
        "overview": "InstanceOverviewTab.qml",
        "content": "InstanceContentTab.qml",
        "worlds": "InstanceWorldsTab.qml",
        "servers": "InstanceServersTab.qml",
        "screenshots": "InstanceScreenshotsTab.qml",
        "logs": "InstanceLogsTab.qml",
        "settings": "InstanceSettingsTab.qml"
    })

    function openTab(key) {
        if (key === tab)
            return
        settling = true
        tab = key
        settle.restart()
    }

    function stepTab(delta) {
        const i = tabKeys.indexOf(tab)
        openTab(tabKeys[(i + delta + tabKeys.length) % tabKeys.length])
    }

    function showShot(index) {
        lightbox.show(index)
    }

    function confirm(title, detailText, actionLabel, action) {
        confirmer.ask(title, detailText, actionLabel, action)
    }

    // A change that was made at once and can be taken back from the message in the top
    // bar. Messages queue up there, so each keeps its own action until it is pressed
    // (the window holds five at most).
    property var undoActions: ({})
    property int undoSerial: 0

    function offerUndo(message, undo) {
        const serial = ++undoSerial
        const next = {}
        for (let i = serial - 5; i < serial; i++) {
            if (undoActions[i] !== undefined)
                next[i] = undoActions[i]
        }
        next[serial] = undo
        undoActions = next
        App.toastAction("success", message, "", qsTr("Undo"), "instance.undo:" + serial)
    }

    function takeUndo(actionKey) {
        const serial = Number(actionKey.slice("instance.undo:".length))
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

    // After a crash that began with an update: puts that one mod back.
    function undoModUpdate(mod) {
        const content = info.content
        if (!mod || !content.rollback(mod))
            return
        const changeId = content.history[0].changeId
        info.health.dismissCrash()
        offerUndo(qsTr("%1 is back on %2").arg(mod.name).arg(mod.version), () => content.undo(changeId))
    }

    // Loads a tab nobody has opened yet, so it is ready by the time someone does.
    function warm(key) {
        if (visited[key] === true)
            return
        const next = Object.assign({}, visited)
        next[key] = true
        visited = next
    }

    // Sharing opens the friends flow when that page is part of the window, the classic dialog until then.
    function share(view) {
        if (!instance)
            return
        if (App.pages.indexOf("friends") >= 0)
            ShareFlow.share(instance, view || "")
        else
            App.openLegacy(view === "invite" ? "invite" : "share", instance.instanceId)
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
            warming: idle.running
        }
        if (currentTab && currentTab.probe)
            out.tabState = currentTab.probe()
        return out
    }

    // Discover is the place to add content once it is part of the window; until then the classic window opens on the page that downloads.
    function addContent(kind) {
        if (!instance)
            return
        if (App.pages.indexOf("discover") >= 0) {
            navigate("discover", { instanceId: instance.instanceId, kind: kind })
            return
        }
        const pages = { mod: "mods", resourcepack: "resourcepacks", shaderpack: "shaderpacks", datapack: "datapacks" }
        App.openLegacy("edit", instance.instanceId + "|" + (pages[kind] || "mods"))
    }

    function personalize() {
        if (!instance)
            return
        if (personalizer.item)
            personalizer.item.show(instance)
        else
            personalizer.active = true
    }

    // The instance goes to the recycle bin; the window offers to bring it back.
    function deleteInstance() {
        if (!instance)
            return
        const target = instance
        confirm(qsTr("Delete \"%1\"?").arg(target.name), qsTr("It goes to the recycle bin, and a message right after lets you undo it."), qsTr("Delete"), () => {
            backRequested()
            Library.remove(target)
        })
    }

    function rename() {
        openTab("settings")
        Qt.callLater(() => {
            if (currentTab && currentTab.focusName)
                currentTab.focusName()
        })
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

    // The shell's Ctrl+F asks the open page first; only tabs with a search field take it.
    function focusSearch() {
        if (currentTab && currentTab.focusSearch)
            currentTab.focusSearch()
    }

    onActiveFocusChanged: if (activeFocus) focusTab()
    onTabChanged: {
        tabs.current = tab
        markVisited()
        focusTab()
    }
    onInstanceChanged: {
        if (instance === shownFor)
            return
        shownFor = instance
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
        case "hunt": hunt.open(); break
        default:
            if (currentTab && currentTab.lab)
                currentTab.lab(c)
        }
    }

    InstanceDetail {
        id: info
        instance: page.instance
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
            if (info.content.loading)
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
        } else if ((event.modifiers & Qt.AltModifier) && event.key >= Qt.Key_1 && event.key <= Qt.Key_7) {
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
                onWantedChanged: {
                    if (wanted && status === Loader.Null)
                        setSource(page.tabSources[key], { host: page })
                    else if (!wanted && status !== Loader.Null)
                        source = ""
                }
                onCurrentChanged: if (current) enter.restart()
                onLoaded: if (current) item.forceActiveFocus()

                NumberAnimation {
                    id: enter
                    target: slot
                    property: "opacity"
                    from: 0
                    to: 1
                    duration: Theme.normal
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
                { key: "content", label: qsTr("Content"), count: info.content.loading ? undefined : Number(info.content.items.length).toLocaleString(Qt.locale(), "f", 0) },
                { key: "worlds", label: qsTr("Worlds"), count: info.worlds.all.length > 0 ? info.worlds.all.length : undefined },
                { key: "servers", label: qsTr("Servers"), count: info.servers.all.length > 0 ? info.servers.all.length : undefined },
                { key: "screenshots", label: qsTr("Screenshots"), count: info.screenshots.all.length > 0 ? info.screenshots.all.length : undefined },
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
        onShareRequested: view => page.share(view)
        onDeleteRequested: page.deleteInstance()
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
    }

    InstanceConfirm {
        id: confirmer
    }

    Connections {
        target: App
        function onToastActionTriggered(actionKey) {
            if (actionKey.startsWith("instance.undo:"))
                page.takeUndo(actionKey)
        }
    }

    InstanceHuntDialog {
        id: hunt
        health: info.health
        instance: page.instance
    }

    function startHunt() {
        info.health.startHunt()
        hunt.open()
    }
}
