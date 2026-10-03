import QtQuick
import Portal
import Portal.Backend

// The whole window: sidebar, top bar, and the page that is open.
Item {
    id: shell

    // Only pages whose backend exists are offered (App.pages); the rest of the
    // launcher is still reached through its older dialogs.
    property string page: available("library") ? "library" : (App.pages.length > 0 ? App.pages[0] : "library")
    property var pageArgs: ({})
    property var trail: []
    property int trailIndex: -1
    property bool sidebarPinnedOpen: true
    property var visited: ({})

    readonly property bool compactSidebar: !sidebarPinnedOpen || width < 1040
    readonly property var topPages: ["home", "library", "discover", "wardrobe", "friends", "settings"]
    readonly property var sources: ({
        "home": "../home/HomePage.qml",
        "library": "../library/LibraryPage.qml",
        "discover": "../discover/DiscoverPage.qml",
        "wardrobe": "../wardrobe/WardrobePage.qml",
        "friends": "../friends/FriendsPage.qml",
        "settings": "../settings/SettingsPage.qml",
        "instance": "../instance/InstancePage.qml"
    })

    function available(name) {
        return App.pages.indexOf(name) >= 0
    }

    function show(name, args) {
        const next = Object.assign({}, visited)
        next[name] = true
        visited = next
        pageArgs = args || {}
        page = name
    }

    function go(name, args) {
        if (!available(name)) {
            if (name === "settings")
                App.openLegacy("settings")
            return
        }
        if (trailIndex >= 0 && name === page && JSON.stringify(args || {}) === JSON.stringify(pageArgs))
            return
        const cut = trail.slice(0, trailIndex + 1)
        cut.push({ page: name, args: args || {} })
        trail = cut
        trailIndex = cut.length - 1
        show(name, args)
    }

    function back() {
        if (trailIndex <= 0)
            return
        trailIndex--
        show(trail[trailIndex].page, trail[trailIndex].args)
    }

    function forward() {
        if (trailIndex >= trail.length - 1)
            return
        trailIndex++
        show(trail[trailIndex].page, trail[trailIndex].args)
    }

    function openInstance(instance) {
        if (available("instance"))
            go("instance", { id: instance.instanceId })
        else
            App.openLegacy("edit", instance.instanceId)
    }

    Component.onCompleted: go(page, {})

    Shortcut { sequences: ["Ctrl+K", "Ctrl+P"]; onActivated: commander.open() }
    Shortcut { sequence: "Ctrl+1"; enabled: shell.available("home"); onActivated: shell.go("home") }
    Shortcut { sequence: "Ctrl+2"; enabled: shell.available("library"); onActivated: shell.go("library") }
    Shortcut { sequence: "Ctrl+3"; enabled: shell.available("discover"); onActivated: shell.go("discover") }
    Shortcut { sequence: "Ctrl+4"; enabled: shell.available("wardrobe"); onActivated: shell.go("wardrobe") }
    Shortcut { sequence: "Ctrl+5"; enabled: shell.available("friends"); onActivated: shell.go("friends") }
    Shortcut { sequence: "Ctrl+,"; onActivated: shell.go("settings") }
    Shortcut { sequence: "Ctrl+B"; onActivated: shell.sidebarPinnedOpen = !shell.sidebarPinnedOpen }
    Shortcut { sequences: ["Alt+Left", "Back"]; onActivated: shell.back() }
    Shortcut { sequences: ["Alt+Right", "Forward"]; onActivated: shell.forward() }
    Shortcut { sequence: "Ctrl+N"; onActivated: App.openLegacy("create") }
    Shortcut {
        sequence: "Ctrl+F"
        onActivated: {
            // A page with its own search field takes the shortcut while it is open.
            const here = pages.itemFor(shell.page)
            if (here && here.focusSearch) {
                here.focusSearch()
                return
            }
            if (!shell.available("library"))
                return
            shell.go("library")
            const item = pages.itemFor("library")
            if (item && item.focusSearch)
                item.focusSearch()
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.sunken
    }

    Sidebar {
        id: sidebar
        height: parent.height
        current: shell.page === "instance" ? "library" : shell.page
        compact: shell.compactSidebar
        onNavigate: name => shell.go(name)
        onOpenInstance: instance => shell.openInstance(instance)
        onAccountRequested: App.openLegacy("accounts")
    }

    TopBar {
        id: topBar
        anchors.left: sidebar.right
        anchors.right: parent.right
        canGoBack: shell.trailIndex > 0
        canGoForward: shell.trailIndex < shell.trail.length - 1
        sidebarCompact: shell.compactSidebar
        onBack: shell.back()
        onForward: shell.forward()
        onPaletteRequested: commander.open()
        onSidebarToggled: shell.sidebarPinnedOpen = !shell.sidebarPinnedOpen
    }

    // The page sits on a panel with one rounded corner, tucked under the chrome.
    Item {
        id: stage
        anchors.left: sidebar.right
        anchors.top: topBar.bottom
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        clip: true

        Rectangle {
            width: parent.width + 24
            height: parent.height + 24
            topLeftRadius: 14
            color: Theme.window
            border.width: 1
            border.color: Theme.line
        }

        Item {
            id: pages
            anchors.fill: parent
            anchors.leftMargin: 1
            anchors.topMargin: 1

            function itemFor(name) {
                for (let i = 0; i < repeater.count; i++) {
                    const loader = repeater.itemAt(i)
                    if (loader && loader.name === name)
                        return loader.item
                }
                return null
            }

            Repeater {
                id: repeater
                model: shell.topPages

                Loader {
                    id: slot

                    required property string modelData
                    readonly property string name: modelData
                    readonly property bool current: shell.page === name

                    anchors.fill: parent
                    active: shell.visited[name] === true
                    visible: current
                    source: active ? shell.sources[name] : ""
                    onCurrentChanged: if (current) enter.restart()
                    onLoaded: {
                        if (item.openInstance)
                            item.openInstance.connect(shell.openInstance)
                        if (item.createRequested)
                            item.createRequested.connect(how => how === "browse" && shell.available("discover") ? shell.go("discover") : App.openLegacy(how))
                        if (item.navigate)
                            item.navigate.connect((name, args) => shell.go(name, args))
                        if (item.backRequested)
                            item.backRequested.connect(shell.back)
                        if (current)
                            item.forceActiveFocus()
                        passArgs()
                    }

                    // A top-level page that declares `property var args` receives the
                    // navigation arguments. Deferred so page and args arrive together.
                    function passArgs() {
                        if (current && item && item.args !== undefined)
                            item.args = shell.pageArgs
                    }
                    Connections {
                        target: shell
                        function onPageArgsChanged() { Qt.callLater(slot.passArgs) }
                        function onPageChanged() { Qt.callLater(slot.passArgs) }
                    }

                    ParallelAnimation {
                        id: enter
                        NumberAnimation { target: slot; property: "opacity"; from: 0; to: 1; duration: Theme.normal }
                        NumberAnimation { target: rise; property: "y"; from: 10; to: 0; duration: Theme.page; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                    }
                    transform: Translate { id: rise }
                }
            }

            Loader {
                id: instanceSlot
                anchors.fill: parent
                active: shell.page === "instance"
                visible: active
                source: active ? shell.sources["instance"] : ""
                onLoaded: {
                    item.instance = Library.byId(shell.pageArgs.id)
                    if (item.navigate)
                        item.navigate.connect((name, args) => shell.go(name, args))
                    if (item.backRequested)
                        item.backRequested.connect(shell.back)
                    instanceEnter.restart()
                    item.forceActiveFocus()
                }

                NumberAnimation {
                    id: instanceEnter
                    target: instanceSlot
                    property: "opacity"
                    from: 0
                    to: 1
                    duration: Theme.normal
                }
            }
        }
    }

    Toasts {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 20
        z: 50
    }

    CommandPalette {
        id: commander
        onNavigate: name => shell.go(name)
        onOpenInstance: instance => shell.openInstance(instance)
    }

    // Sharing dialogs and friend notifications, reachable from any page.
    Loader {
        id: social
        anchors.fill: parent
        z: 49
        active: shell.available("friends")
        source: active ? "../friends/FriendsOverlay.qml" : ""
        onLoaded: item.navigate.connect((name, args) => shell.go(name, args))
    }

    // First run. Covers everything until setup is finished or skipped.
    Loader {
        id: onboarding
        anchors.fill: parent
        z: 100
        active: Setup.needed
        source: active ? "../onboarding/OnboardingFlow.qml" : ""
        onLoaded: item.forceActiveFocus()
    }
    Connections {
        target: commander
        enabled: onboarding.item !== null
        function onOpened() {
            onboarding.item.paletteOpened()
        }
    }

    // Hooks for scripted runs of the lab host. The launcher never calls this.
    function lab(c) {
        switch (c.cmd) {
        case "onboarding":
            if (c.variant !== undefined || !Setup.needed) {
                Setup.needed = false
                Setup.begin(c.variant)
            }
            if (onboarding.item)
                onboarding.item.lab(c)
            break
        case "go": go(c.page, c.args); break
        case "back": back(); break
        case "theme": Theme.dark = c.dark; if (c.accent) Theme.accent = c.accent; break
        case "dataset": Library.dataset = c.name; break
        case "covers": Library.coversReady = c.on; break
        case "sidebar": sidebarPinnedOpen = c.open; break
        case "palette": c.open ? commander.open() : commander.close(); break
        case "toast": App.toast(c.kind, c.title, c.detail); break
        case "launch": Library.launch(Library.all[c.index]); break
        case "running": Library.all[c.index].running = c.on; break
        case "prop": {
            const item = pages.itemFor(page) || instanceSlot.item
            if (item)
                item[c.name] = c.value
            break
        }
        case "motion": Theme.reduceMotion = !c.on; break
        case "friends": case "sharing": case "share": case "packUpdate":
            if (social.item)
                social.item.lab(c)
            break
        case "invoke": {
            // Calls a function on the open page, for states that need more than a property.
            const target = pages.itemFor(page) || instanceSlot.item
            if (target && typeof target[c.name] === "function")
                target[c.name].apply(target, c.args || [])
            break
        }
        }
        return true
    }
}
