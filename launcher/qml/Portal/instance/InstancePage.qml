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

    signal navigate(string page, var args)
    signal backRequested()

    readonly property var detail: info
    readonly property int gutter: 28
    readonly property real usable: Math.max(240, width - gutter * 2)
    readonly property real heroFull: height < 620 ? 136 : 176
    readonly property real heroCompact: 64
    readonly property real tabsHeight: 44

    // Tabs lay their content out below fullInset and pin their toolbars at inset.
    readonly property real fullInset: heroFull + tabsHeight
    readonly property real inset: heroHeight + tabsHeight
    readonly property Item currentTab: slots.itemFor(tab)
    readonly property real scrollY: currentTab ? Math.max(0, currentTab.scrollY) : 0
    property real heroHeight: Math.max(heroCompact, heroFull - scrollY)
    property bool settling: false
    property var visited: ({})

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

    // A change that was made at once and can be taken back from a bar at the bottom.
    function offerUndo(message, undo) {
        undoBar.show(message, undo)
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

    onTabChanged: {
        tabs.current = tab
        markVisited()
        if (currentTab)
            currentTab.forceActiveFocus()
    }
    Component.onCompleted: {
        markVisited()
        idle.start()
    }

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
    Timer {
        id: idle
        interval: 450
        repeat: true
        onTriggered: {
            if (info.content.loading)
                return
            stop()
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
        collapse: (page.heroFull - page.heroHeight) / (page.heroFull - page.heroCompact)
        onBack: page.backRequested()
        onOpenTab: key => page.openTab(key)
        onRenameRequested: page.rename()
    }

    InstanceLightbox {
        id: lightbox
        shots: info.screenshots
    }

    InstanceConfirm {
        id: confirmer
    }

    InstanceUndoBar {
        id: undoBar
        lift: page.currentTab && page.currentTab.lift !== undefined ? page.currentTab.lift : 0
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
