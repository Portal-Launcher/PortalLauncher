import QtQuick
import Portal
import Portal.Backend
import "../settings/SettingsText.js" as SettingsText
import "LayoutProbe.js" as LayoutProbe

// The whole window: sidebar, top bar, and the page that is open.
Item {
    id: shell

    // Only pages whose backend exists are offered (App.pages); the rest of the
    // launcher is still reached through its older dialogs.
    property string page: available("home") ? "home" : available("library") ? "library" : (App.pages.length > 0 ? App.pages[0] : "library")
    property var pageArgs: ({})
    property var trail: []
    property int trailIndex: -1
    property bool sidebarPinnedOpen: true
    // Pages somebody has asked for. Each is built the first time, off the click
    // and behind a skeleton, and then kept.
    property var visited: ({})

    // A game is running and the launcher is not the window in front: nothing in
    // here should be drawing. Pages hear it through their `active` property.
    property bool forceBackground: false   // scripted runs only
    // Scripted runs turn this off to see what a click costs when nothing was built ahead.
    property bool warmPages: true
    readonly property bool windowActive: !forceBackground && Window.active
    readonly property bool gameRunning: Library.running.some(i => i.running && i.asideState !== "aside")
    readonly property bool aside: gameRunning && !windowActive
    onAsideChanged: App.stepAside(aside)
    // Nobody has been able to see the window for a while (Sleeper): the pages that are not open are put away,
    // and nothing in here moves or asks for anything.
    property bool away: false
    readonly property bool asleep: aside || away

    // Pages that are put away, each with what to put back when it is built again: null when nobody had opened it.
    property var parked: ({})

    // A page nobody has opened yet has nothing to lose. One that was open is put away when it can say where it was
    // (keep and takeBack), and stays as it is when it cannot: something is being written in it, for one.
    function putAway() {
        const next = Object.assign({}, parked)
        for (const name of pageNames) {
            const slot = pages.slotFor(name)
            if (!slot || slot.current || slot.held || !slot.ready || next[name] !== undefined)
                continue
            if (!slot.seen)
                next[name] = null
            else if (slot.item.keep !== undefined) {
                const kept = slot.item.keep()
                if (kept)
                    next[name] = { page: kept, settingsPlace: slot.settingsPlace }
            }
        }
        parked = next
        away = true
    }
    function takeOut() {
        away = false
    }
    function unpark(name) {
        if (parked[name] === undefined)
            return
        const slot = pages.slotFor(name)
        if (slot)
            slot.kept = parked[name]
        const next = Object.assign({}, parked)
        delete next[name]
        parked = next
    }
    // The instance page was asked for an instance that does not exist (any more).
    readonly property bool instanceGone: {
        Library.revision
        return Library.loaded && page === "instance" && available("instance") && pageArgs.id !== undefined && Library.byId(pageArgs.id) === null
    }

    readonly property bool compactSidebar: !sidebarPinnedOpen || width < 1040
    readonly property var pageNames: ["home", "library", "discover", "wardrobe", "friends", "stats", "settings", "instance"]
    readonly property var sources: ({
        "home": "../home/HomePage.qml",
        "library": "../library/LibraryPage.qml",
        "discover": "../discover/DiscoverPage.qml",
        "wardrobe": "../wardrobe/WardrobePage.qml",
        "friends": "../friends/FriendsPage.qml",
        "stats": "../stats/StatsPage.qml",
        "settings": "../settings/SettingsPage.qml",
        "instance": "../instance/InstancePage.qml"
    })

    function available(name) {
        return App.pages.indexOf(name) >= 0
    }

    function ask(name) {
        unpark(name)
        if (visited[name] === true)
            return
        const next = Object.assign({}, visited)
        next[name] = true
        visited = next
    }

    function show(name, args) {
        ask(name)
        // Opening one of these counts for the play statistics.
        if (name !== page && ["discover", "stats", "friends", "wardrobe"].indexOf(name) >= 0)
            Together.used(name + ".open")
        if (name !== page)
            pages.askedAt = Date.now()
        pageArgs = args || {}
        // The page gets its arguments before it is shown, so a kept page never
        // flashes what it showed last time.
        pages.deliver(name)
        page = name
        // The page that comes in takes the keyboard; the ones that are out of sight cannot get it.
        // A turn later, so what decides it (is the instance there?) has settled.
        Qt.callLater(giveFocus)
    }

    function giveFocus() {
        if (instanceGone)
            missing.takeFocus()
        else
            pages.focusPage(page)
    }

    // After setup or the import over the page is gone. What has taken the keyboard since keeps it.
    function takeBackFocus() {
        const w = Window.window
        if (w && !Setup.needed && (w.activeFocusItem === null || w.activeFocusItem === w.contentItem || w.activeFocusItem === onboarding))
            giveFocus()
    }

    // Ctrl+N, the palette and the Library's button all open the one create
    // dialog, over whatever page is showing. It is built the first time it is asked for.
    function newInstance(preset) {
        if (!available("library")) {
            App.openLegacy("create")
            return
        }
        if (creator.item) {
            creator.item.start(preset || {})
        } else {
            creator.preset = preset || {}
            creator.active = true
        }
    }

    // The same dialog from a card, the palette and the instance's own page.
    function duplicateInstance(instance) {
        if (duplicator.item) {
            duplicator.item.show(instance)
        } else {
            duplicator.target = instance
            duplicator.active = true
        }
    }

    function exportInstance(instance) {
        if (exporter.item) {
            exporter.item.show(instance)
        } else {
            exporter.target = instance
            exporter.active = true
        }
    }

    // The accounts section of Settings, or the older dialog while that page is not there.
    function showAccounts() {
        if (available("settings"))
            go("settings", { section: "accounts" })
        else
            App.openLegacy("accounts")
    }

    // The New instance menus: from nothing, a pack in Discover, a file, link or code, or an invite.
    function createWay(how) {
        if (typeof how === "object")
            newInstance(how)
        else if (how === "create")
            newInstance()
        else if (how === "browse" && available("discover"))
            go("discover", { type: "modpack" })
        else if (how === "import")
            newInstance({ from: "file" })
        else if (how === "join" && available("friends"))
            go("friends", { invite: true })
        else if (how === "launchers" && available("onboarding"))
            Setup.begin("import")
        else
            App.openLegacy(how)
    }

    // What fixes a start that could not happen, as LaunchAsk and a launch's toast offer it.
    function fixLaunch(fix, instanceId, accountId) {
        switch (fix) {
        case "signIn":
        case "signInAgain":
            showAccounts()
            Accounts.beginSignIn(fix === "signInAgain" ? accountId || "" : "")
            break
        case "java":
        case "memory":
            go("instance", { id: instanceId, tab: "settings" })
            break
        case "mods":
            go("instance", { id: instanceId, tab: "content" })
            break
        case "files":
            Library.repairGameFiles(Library.byId(instanceId))
            break
        case "instance":
            go("instance", { id: instanceId })
            break
        case "sandbox":
            GameSandbox.playWithout(Library.byId(instanceId))
            break
        case "stop": {
            const inst = Library.byId(instanceId)
            if (inst)
                Library.stop(inst)
            break
        }
        }
    }

    // A pack update chosen before Play: Discover's own update, and the game starts when it is done,
    // with everything Play was first given (offline, the account, a server or world to join).
    function updateThenPlay(instanceId, projectKey, target) {
        if (projectKey.length > 0 && available("discover"))
            go("discover", { projectId: projectKey, type: "modpack", projectTab: "versions", packInstanceId: instanceId, update: true, thenPlay: instanceId, playTarget: target || {} })
        else
            go("instance", { id: instanceId })
    }

    // What a page can be told to do as it opens. An order is carried out once: the history keeps the
    // place without it, so Back never gives it again, and the same one given twice is carried out twice.
    readonly property var orders: ["update", "thenPlay", "playTarget", "pick", "pickVersion", "addFavorites", "add", "invite", "crashAction", "changeGame", "onlyUpdates", "find", "place", "shots", "shot", "withPlayer", "setting"]
    function placeOf(name, args) {
        const place = Object.assign({}, args || {})
        for (const order of orders) {
            // In Discover `place` is the creator or collection that is open, which Back has to find again.
            if (order !== "place" || name !== "discover")
                delete place[order]
        }
        return place
    }

    // Whether `args` ask for what is showing. What Discover's list is narrowed to is part of its step and not of the
    // place, and Discover without a word more is the list that is open there.
    function isHere(name, args) {
        if (trailIndex < 0 || name !== page)
            return false
        const now = placeOf(name, pageArgs)
        const next = placeOf(name, args)
        delete now.browse
        delete next.browse
        if (name === "discover" && Object.keys(args || {}).length === 0)
            return !now.projectId && !now.project && !now.place && !now.instanceId
        return JSON.stringify(next) === JSON.stringify(now)
    }

    function go(name, args) {
        // Not a page: the one way a run-out Minecraft sign-in is renewed, wherever it is offered.
        if (name === "signInAgain") {
            fixLaunch("signInAgain", "", (Accounts.active && Accounts.active.accountId) || "")
            return
        }
        // Not pages either: every badge there is, and looking for a player.
        if (name === "badges" || name === "players") {
            name === "badges" ? People.showBadges() : People.findPlayer()
            return
        }
        // Not a page either: somebody's profile lies over the page that is open.
        if (name === "person") {
            showPerson(args.id, args.name || "", args)
            return
        }
        keepPerson()
        personAhead = null
        closePerson(true)
        if (!available(name)) {
            if (name === "settings")
                App.openLegacy("settings")
            return
        }
        const place = JSON.stringify(placeOf(name, args))
        const ordered = place !== JSON.stringify(args || {})
        const here = isHere(name, args)
        if (here && (ordered || name === "settings" && (place.indexOf("section") >= 0 || place.indexOf("query") >= 0))) {
            // Something to do where the window already is, or a place in Settings they have left since it was asked
            // for last: no new step in the history either.
            show(name, args)
            return
        }
        if (here) {
            // Asked for the page that is showing: no new step in the history, and the page goes back to its top
            // (Friends closes a profile that is open over its list).
            const it = pages.itemFor(name)
            if (it && it.showTop !== undefined)
                it.showTop()
            return
        }
        const cut = trail.slice(0, trailIndex + 1)
        cut.push({ page: name, args: placeOf(name, args) })
        trail = cut
        trailIndex = cut.length - 1
        show(name, args)
    }

    // Gone from a profile to something on it: the way back leads to the profile again. One that was closed before
    // the page was left does not come back.
    function keepPerson() {
        if (trailIndex >= 0)
            trail[trailIndex].person = person
    }

    // ---- a profile over the page

    // { id, name, byKey, compare, place, from, ahead }: `place` is which part of it was open, `from` the profile it was
    // opened on, so Back goes from one to the other like it does between pages.
    property var person: null
    property var personAhead: null     // the one Back came from, for Forward
    // Where the keyboard was, to give it back.
    property var personFrom: null
    // It got there by a click, with no outline to show: it goes back without one too.
    property bool personFromClick: false

    function inside(item, box) {
        for (let i = item; i; i = i.parent) {
            if (i === box)
                return true
        }
        return false
    }
    function seeFocus() {
        personFrom = Window.window ? Window.window.activeFocusItem : null
        personFromClick = personFrom !== null && personFrom.visualFocus === false
    }
    function showPerson(id, name, how) {
        if (!id)
            return
        const there = personHost.item
        if (person === null)
            seeFocus()
        const plain = id === "me" ? People.myId : String(id).replace(/-/g, "").toLowerCase()
        const under = person === null ? null : person.id === plain ? person.from : person
        personAhead = null
        person = { id: plain, name: name, byKey: Pad.active, from: under, place: how && how.place === "wardrobe" ? "wardrobe" : "overview", look: (how && how.look) || "", book: (how && how.book) || false, compare: !!how && how.compare === true, edit: !!how && how.edit === true,
                   seenAs: (how && how.seenAs) || "" }
        // The page is open already, on them or on somebody else, and only what it is opened for is new.
        if (there) {
            if (person.place === "wardrobe")
                there.place = "wardrobe"
            opened(there, false)
        }
    }
    // What it was opened for is asked for once: coming back to it later is only coming back.
    function opened(there, byKey) {
        const { compare, edit, seenAs, look, book } = person
        person.compare = false
        person.edit = false
        person.seenAs = ""
        person.look = ""
        person.book = false
        there.arrive(byKey, compare, edit, seenAs, look, book)
    }
    // One back: to the profile this one was opened on, or to the page under them.
    function leavePerson() {
        const left = person
        if (left === null)
            return
        left.ahead = personAhead
        if (left.from)
            stepPerson(left.from)
        else
            closePerson()
        personAhead = left
    }
    // To a profile that was open before, at the place it was left at.
    function stepPerson(to) {
        const place = to.place
        person = to
        if (personHost.item)
            personHost.item.place = place
    }
    // `left` when it closes because of a press somewhere else, in the menu for one: the keyboard stays there.
    function closePerson(left) {
        if (person === null)
            return
        personAhead = null
        const from = personFrom
        const at = Window.window ? Window.window.activeFocusItem : null
        const stays = left === true && at !== null && inside(at, sidebar)
        const reason = personFromClick && !Pad.active ? Qt.OtherFocusReason : Qt.BacktabFocusReason
        person = null
        personFrom = null
        Qt.callLater(() => {
            if (shell.person !== null || stays)
                return
            if (from && from.visible && from.enabled)
                from.forceActiveFocus(reason)
            else
                pages.focusPage(shell.page)
        })
    }
    Connections {
        target: People
        function onOpenRequested(id, name) { shell.showPerson(id, name, null) }
        function onSkinsAdded(count) { App.toast("success", count === 1 ? qsTr("The skin is on your profile") : qsTr("%1 skins are on your profile").arg(count), "") }
        function onFindRequested() { findPlayer.open() }
        function onBadgesRequested() { badgePicker.open() }
        // Looked for from somewhere else and not found: said where another name can be tried.
        function onLookingChanged() {
            const state = People.looking.state || ""
            if (state.length > 0 && state !== "asking" && !findPlayer.opened)
                findPlayer.build().start(People.looking.name)
        }
    }

    LazyDialog {
        id: findPlayer
        dialog: Component { FindPlayer {} }
    }
    LazyDialog {
        id: badgePicker
        dialog: Component { BadgePicker { onNavigate: (to, args) => shell.go(to, args) } }
    }

    // What the page area shows: the page, or the profile over it.
    function frontPage() {
        return personHost.item || pages.itemFor(page)
    }

    // Changes where the current step of the trail points, for a page that moves between its
    // own things (Discover stepping from one result to the next): Back still leaves them all.
    function replace(name, args) {
        if (trailIndex < 0 || name !== page) {
            go(name, args)
            return
        }
        const next = trail.slice()
        next[trailIndex] = { page: name, args: placeOf(name, args) }
        trail = next
        show(name, args)
    }

    // Along the history, not to something new: a page that was left is found the way it was left.
    property bool retracing: false
    function retrace(to) {
        retracing = true
        show(to.page, to.args)
        retracing = false
    }

    function back() {
        if (person !== null) {
            // From the comparison to the profile it was opened on, and from there to the page.
            if (!personHost.item || !personHost.item.leaveCompare())
                leavePerson()
            return
        }
        // Something open inside the page, such as the skin editor, goes before the page does.
        const here = pages.itemFor(page)
        if (here && here.innerBack !== undefined && here.innerBack())
            return
        if (trailIndex <= 0)
            return
        keepPerson()
        // Forward has the page that was left now, not a profile that was closed on it.
        personAhead = null
        trailIndex--
        retrace(trail[trailIndex])
        if (trail[trailIndex].person)
            person = trail[trailIndex].person
    }

    function forward() {
        if (personAhead !== null) {
            const next = personAhead
            const after = next.ahead
            stepPerson(next)
            personAhead = after || null
            return
        }
        if (trailIndex >= trail.length - 1)
            return
        keepPerson()
        closePerson()
        trailIndex++
        retrace(trail[trailIndex])
    }

    function openInstance(instance) {
        if (available("instance"))
            go("instance", { id: instance.instanceId })
        else
            App.openLegacy("edit", instance.instanceId)
    }

    Component.onCompleted: {
        go(page, {})
        SourceUpdate.watch()
    }

    // When the first page stood there whole, when the library had been read under it, and
    // when the warm-up below was over, by the window's clock (Date.now()). A scripted run
    // times the start with them.
    readonly property var marks: ({ shown: 0, useful: 0, warm: 0 })
    readonly property bool useful: pages.started && Library.loaded
    readonly property bool warmedUp: !warmer.running && commander.warmed && !commander.warming
    onUsefulChanged: if (useful && marks.useful === 0) marks.useful = Date.now()
    onWarmedUpChanged: {
        if (!warmedUp)
            return
        if (marks.warm === 0)
            marks.warm = Date.now()
        // The version lists for the create and version dialogs, read now that nothing else is.
        Catalog.prepare()
    }

    Binding {
        target: Pace
        property: "asleep"
        value: shell.asleep
    }
    // Background work waits for a moment when nobody is using the window.
    HoverHandler {
        onPointChanged: {
            Pace.touch()
            TipHost.follow(shell, point.position.x, point.position.y)
        }
        onHoveredChanged: if (!hovered) TipHost.follow(null, 0, 0)
    }
    Keys.onPressed: event => {
        Pace.touch()
        event.accepted = false
        if (event.key === Qt.Key_F6) {
            shell.hop((event.modifiers & Qt.ShiftModifier) === 0)
            event.accepted = true
        }
    }

    // Qt moves the keyboard itself, before a page or the shell hears of the key, whenever the
    // focused control takes Tab stops; so Tab is taken here first, while the keyboard is in the
    // page, the sidebar or the top bar.
    property string focusRegion: ""
    // The keyboard was handed to a page or a tab when it opened (to a list inside it, say),
    // not put somewhere by Tab or a click: the first Tab then starts at the top of the page.
    property bool freshFocus: true
    property bool stepping: false
    Connections {
        target: shell.Window.window
        function onActiveFocusItemChanged() {
            const item = shell.Window.window.activeFocusItem
            shell.focusRegion = item ? shell.regionOf(item) : ""
            if (!shell.stepping)
                shell.freshFocus = item !== null && item.activeFocusOnTab !== true
        }
    }
    Shortcut {
        sequence: "Tab"
        enabled: shell.focusRegion !== ""
        onActivated: shell.stepFocus(true)
    }
    Shortcut {
        sequences: ["Shift+Tab", "Backtab", "Shift+Backtab"]
        enabled: shell.focusRegion !== ""
        onActivated: shell.stepFocus(false)
    }

    // Tab goes through the page in reading order (top to bottom, then left to right, as it
    // would be with nothing scrolled), then the sidebar, then the top bar, and back to the
    // page. Qt's own order follows the order things are written in, which put the sidebar
    // ahead of every page and the instance page's banner after its tabs. F6 hops between
    // the three. Popups and dialogs keep Tab to themselves.
    // A strip docked along the bottom of a page (Discover's install queue) says keysAfterPage: Tab goes
    // through it whole, after the page. So does the second column of a two-column page, read column by column,
    // and a control the page wants last of all; keysAfterPageOrder sorts those among themselves. In plain reading order its rows would fall between the
    // stops of a column beside it that runs further down unscrolled, and Tab from a row would leave it.
    function focusables(root, out, docked) {
        if (!root || !root.visible || !root.enabled || root.opacity < 0.01)
            return out
        if (docked !== undefined && root.keysAfterPage === true) {
            docked.push(root)
            return out
        }
        if (root !== shell && root.activeFocusOnTab === true && root.width > 0 && root.height > 0)
            out.push(root)
        const kids = root.children
        for (let i = 0; i < kids.length; i++)
            focusables(kids[i], out, docked)
        return out
    }

    // Where an item is with every scroll undone, so a list that has moved does not reorder the page.
    function readingPlace(item, root) {
        const at = item.mapToItem(root, 0, 0)
        let x = at.x
        let y = at.y
        // A scrolling view counts from where its rows begin.
        if (item.contentItem !== undefined && item.topMargin !== undefined && item.originY !== undefined)
            y += item.topMargin
        for (let p = item.parent; p && p !== root; p = p.parent) {
            if (p.contentY !== undefined && p.originY !== undefined && p.topMargin !== undefined && p.contentItem !== undefined) {
                y += p.contentY - p.originY + p.topMargin
                x += p.contentX - p.originX + (p.leftMargin || 0)
            }
        }
        return { x: x, y: y }
    }

    function pageOrder() {
        const root = frontPage()
        if (!root)
            return []
        const docked = []
        let order = inReading(focusables(root, [], docked), root)
        docked.sort((a, b) => (a.keysAfterPageOrder || 0) - (b.keysAfterPageOrder || 0))
        for (const strip of docked)
            order = order.concat(inReading(focusables(strip, []), root))
        return order
    }

    function inReading(items, root) {
        const placed = items.map(item => ({ item: item, at: readingPlace(item, root) }))
        // Things on one line (within half a control's height) go left to right.
        placed.sort((a, b) => Math.abs(a.at.y - b.at.y) > 14 ? a.at.y - b.at.y : a.at.x - b.at.x)
        return placed.map(p => p.item)
    }

    function regionOf(item) {
        const root = frontPage()
        for (let p = item; p; p = p.parent) {
            if (p === root)
                return "page"
            if (p === sidebar)
                return "sidebar"
            if (p === topBar)
                return "bar"
        }
        return ""
    }

    function stepFocus(forward) {
        const w = Window.window
        const now = w ? w.activeFocusItem : null
        if (!now)
            return false
        const region = regionOf(now)
        if (region === "")
            return false
        const list = pageOrder().concat(focusables(sidebar, []), focusables(topBar, []))
        if (list.length === 0)
            return false
        let at = -1
        for (let p = now; p && at < 0 && !(freshFocus && region === "page"); p = p.parent)
            at = list.indexOf(p)
        let next
        if (at < 0)
            next = forward ? list[0] : list[Math.max(0, pageOrder().length - 1)]
        else
            next = list[(at + (forward ? 1 : -1) + list.length) % list.length]
        stepping = true
        next.forceActiveFocus(Qt.TabFocusReason)
        stepping = false
        freshFocus = false
        reveal(next)
        return true
    }

    // Focus never sits out of sight: a control in a scrolling view is brought in, a third of
    // the way down so a banner or a pinned bar over the top of the view does not hide it.
    function reveal(item) {
        for (let p = item.parent; p; p = p.parent) {
            if (p.contentY === undefined || p.contentItem === undefined || p.originY === undefined || p.height <= 0)
                continue
            const top = item.mapToItem(p.contentItem, 0, 0).y
            const bottom = top + item.height
            if (top >= p.contentY + p.height * 0.3 && bottom <= p.contentY + p.height - 16)
                return
            const lowest = p.originY - p.topMargin
            const highest = Math.max(lowest, p.originY + p.contentHeight - p.height + p.bottomMargin)
            p.contentY = Math.max(lowest, Math.min(highest, top - p.height * 0.35))
            return
        }
    }

    // F6: the page, the sidebar, the top bar, in turn.
    function hop(forward) {
        const w = Window.window
        const now = w ? w.activeFocusItem : null
        const order = ["page", "sidebar", "bar"]
        const here = Math.max(0, order.indexOf(now ? regionOf(now) : "page"))
        const to = order[(here + (forward ? 1 : 2)) % 3]
        const items = to === "page" ? pageOrder() : focusables(to === "sidebar" ? sidebar : topBar, [])
        if (items.length > 0) {
            items[0].forceActiveFocus(Qt.TabFocusReason)
            reveal(items[0])
        }
    }

    // ---- a controller ----

    // The backend reads the controllers; an older build (or a test without it) has none, and
    // the launcher works as it did.
    readonly property var gamepad: {
        try {
            return Gamepad
        } catch (e) {
            return null
        }
    }
    readonly property Item sidebarItem: sidebar
    readonly property Item topBarItem: topBar
    // The cards a friend's invite or knock brings up over every page.
    readonly property Item socialItem: social.item

    Binding {
        target: shell.gamepad
        when: shell.gamepad !== null
        property: "enabled"
        value: Settings.controller !== false
    }
    Binding { target: Pad; property: "focusItem"; value: shell.Window.window ? shell.Window.window.activeFocusItem : null }
    Binding { target: Pad; property: "active"; value: shell.gamepad !== null && shell.gamepad.active }
    Binding { target: Pad; property: "bigScreen"; value: shell.gamepad !== null && (shell.gamepad.bigScreen || shell.gamepad.steamDeck) }

    PadNav {
        id: padNav
        shell: shell
        pad: shell.gamepad
        keyboard: padKeys.item
    }
    // Built the first time a controller types.
    Loader {
        id: padKeys
        active: false
        sourceComponent: Component {
            PadKeyboard {
                pad: shell.gamepad
                host: shell
            }
        }
    }
    function openKeyboard(field) {
        padKeys.active = true
        padKeys.item.open(field)
    }

    function currentPage() {
        return frontPage()
    }

    function summonPalette() {
        commander.summon()
    }

    // What covers the whole window and keeps the controller to itself: setup on a first start.
    function padCover() {
        return onboarding.item && onboarding.item.visible ? onboarding.item : null
    }

    // LB and RB on a page with no tabs: the page before or after it in the sidebar.
    function stepPage(step) {
        const list = ["home", "library", "discover", "wardrobe", "profile", "friends", "stats", "settings"]
            .filter(p => p === "profile" || available(p))
        const mine = person !== null && person.id === People.myId
        const here = list.indexOf(mine ? "profile" : page === "instance" ? "library" : page)
        const at = Math.max(0, Math.min(list.length - 1, here + step))
        if (at === here)
            return false
        if (list[at] === "profile") {
            // As its entry in the menu does. It lies over the page, and takes the focus by itself.
            sidebar.openProfile()
            return false
        }
        go(list[at])
        return true
    }

    // The view a page scrolls in: the largest that has more than it shows.
    function mainFlick() {
        const root = currentPage()
        let best = null
        let bestArea = 0
        const walk = node => {
            if (!node || !node.visible || node.opacity < 0.01)
                return
            if (node.contentY !== undefined && node.contentItem !== undefined && node.originY !== undefined
                && node.contentHeight > node.height + 1 && node.width * node.height > bestArea) {
                best = node
                bestArea = node.width * node.height
            }
            const kids = node.children
            for (let i = 0; i < kids.length; i++)
                walk(kids[i])
        }
        walk(root)
        return best
    }

    // F11, and the window fills the screen; again, and it is as it was.
    Shortcut {
        id: fullScreen
        property int before: Window.Maximized
        sequence: "F11"
        onActivated: {
            const w = shell.Window.window
            if (!w)
                return
            if (w.visibility === Window.FullScreen) {
                w.visibility = fullScreen.before
            } else {
                fullScreen.before = w.visibility === Window.Windowed ? Window.Windowed : Window.Maximized
                w.visibility = Window.FullScreen
            }
        }
    }

    Shortcut { sequences: ["Ctrl+K", "Ctrl+P"]; onActivated: commander.summon() }
    Shortcut { sequence: "Ctrl+1"; enabled: shell.available("home"); onActivated: shell.go("home") }
    Shortcut { sequence: "Ctrl+2"; enabled: shell.available("library"); onActivated: shell.go("library") }
    Shortcut { sequence: "Ctrl+3"; enabled: shell.available("discover"); onActivated: shell.go("discover") }
    Shortcut { sequence: "Ctrl+4"; enabled: shell.available("wardrobe"); onActivated: shell.go("wardrobe") }
    Shortcut { sequence: "Ctrl+5"; enabled: shell.available("friends"); onActivated: shell.go("friends") }
    Shortcut { sequence: "Ctrl+6"; enabled: shell.available("stats"); onActivated: shell.go("stats") }
    Shortcut { sequence: "Ctrl+,"; onActivated: shell.go("settings") }
    Shortcut { sequence: "Ctrl+B"; onActivated: shell.sidebarPinnedOpen = !shell.sidebarPinnedOpen }
    Shortcut { sequences: ["Alt+Left", "Back"]; onActivated: shell.back() }
    Shortcut { sequences: ["Alt+Right", "Forward"]; onActivated: shell.forward() }
    Shortcut { sequence: "Ctrl+N"; onActivated: shell.newInstance() }
    Shortcut { sequence: "Ctrl+M"; enabled: Chat.on; onActivated: Chat.toggle() }
    // The message that offers Undo cannot take keyboard focus, so this does it.
    Shortcut {
        sequences: [StandardKey.Undo]
        enabled: toasts.hasAction && (toasts.actionKey.startsWith("library.undoRemove:") || toasts.actionKey.startsWith("instance.undo:"))
        onActivated: toasts.runAction()
    }
    Shortcut {
        sequence: "Ctrl+F"
        onActivated: {
            // A page with its own search field takes the shortcut while it is open.
            const here = pages.itemFor(shell.page)
            if (shell.person === null && here && here.focusSearch) {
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

    // An instance asked for before the library had read it is handed over when it arrives.
    Connections {
        target: Library
        function onChanged() {
            if (shell.page !== "instance" || shell.pageArgs.id === undefined)
                return
            const it = pages.itemFor("instance")
            if (it && it.instance === null && Library.byId(shell.pageArgs.id) !== null)
                pages.deliver("instance")
        }
    }

    // Removing an instance sends it to the recycle bin; the toast takes it back.
    Connections {
        target: Library
        // The page of an instance keeps watching its folders, and Windows moves no folder that is being watched.
        function onLeaving(instanceId) {
            if (shell.page === "instance" && shell.pageArgs.id === instanceId)
                shell.go("library", {})
            const it = pages.itemFor("instance")
            if (it && it.instance && it.instance.instanceId === instanceId)
                it.instance = null
        }
        function onRemoved(name, removal) {
            if (removal > 0)
                App.toastAction("success", (Qt.platform.os === "windows" ? qsTr("%1 moved to the recycle bin") : qsTr("%1 moved to the trash")).arg(name), "", qsTr("Undo"), "library.undoRemove:" + removal)
            else
                App.toast("info", qsTr("%1 was deleted").arg(name))
        }
    }
    // The recycle bin would not take it: nothing is deleted until the person says so.
    Connections {
        target: Library
        function onRemoveBlocked(instanceId, name) {
            forGood.ask(instanceId, name)
        }
        function onRemoveFailed(name) {
            App.toast("error", qsTr("%1 could not be deleted").arg(name), qsTr("Some of its files are still there. Close anything using them and try again."))
        }
        function onUndoFailed(name) {
            App.toast("error", qsTr("%1 could not be restored").arg(name), (Qt.platform.os === "windows" ? qsTr("It is still in the recycle bin. Restore it from there.") : qsTr("It is still in the trash. Restore it from there.")))
        }
        function onSettingsKept(name, folder, carried) {
            // Revealing opens the folder a path is in.
            if (carried > 0)
                App.toastAction("success", qsTr("%Ln settings you changed in %1 stayed yours", "", carried).arg(name), qsTr("The update brought new files. The old ones are kept too."), qsTr("Show in folder"), "library.reveal:" + folder + "/.")
            else
                App.toastAction("info", qsTr("Your older settings for %1 are kept").arg(name), qsTr("The update changed the same files, so yours were copied first."), qsTr("Show in folder"), "library.reveal:" + folder + "/.")
        }
    }
    Connections {
        target: App
        function onToastActionTriggered(actionKey) {
            if (actionKey.startsWith("library.undoRemove:"))
                Library.undoRemove(Number(actionKey.slice(19)))
            else if (actionKey.startsWith("library.unarchive:"))
                Storage.restore("ar-" + actionKey.slice(18))
            else if (actionKey === "library.unarchiveAll")
                puttingAway.last.forEach(id => Storage.restore("ar-" + id))
            else if (actionKey.startsWith("library.getMissing:"))
                Storage.getMissing(actionKey.slice(19))
            else if (actionKey === "portal.source.get")
                SourceUpdate.rebuild()
            else if (actionKey.startsWith("library.reveal:"))
                LibraryJobs.reveal(actionKey.slice(15))
            else if (actionKey.startsWith("library.openCopy:"))
                shell.go("instance", { id: actionKey.slice(17) })
            else if (actionKey.startsWith("play.fix:")) {
                // play.fix:<fix>:<instance id>:<account id>
                const parts = actionKey.split(":")
                shell.fixLaunch(parts[1], parts[2], parts.slice(3).join(":"))
            }
        }
    }
    Connections {
        target: LibraryFlow
        function onCreateRequested(preset) {
            shell.newInstance(preset)
        }
        function onDuplicateRequested(instance) {
            shell.duplicateInstance(instance)
        }
        function onExportRequested(instance) {
            shell.exportInstance(instance)
        }
        function onArchiveRequested(instanceIds) {
            archiving.ask(instanceIds)
        }
    }
    // Several go one after the other and are said together, once the last is through.
    Connections {
        id: puttingAway
        property var done: []
        // What one Undo brings back.
        property var last: []
        target: Storage

        function room(bytes, inBin) {
            if (!(bytes >= 1e6))
                return ""
            const much = SettingsText.bytes(bytes)
            if (!inBin)
                return qsTr("That freed %1.").arg(much)
            return Qt.platform.os === "windows" ? qsTr("Emptying the recycle bin frees %1.").arg(much) : qsTr("Emptying the trash frees %1.").arg(much)
        }

        function onArchived(instanceId, name, freed, inBin) {
            if (!LibraryFlow.archivesSaid)
                done = done.concat([{ id: instanceId, name: name, freed: freed, inBin: inBin }])
        }
        function onArchivingOver() {
            if (done.length === 0)
                return
            const all = done
            done = []
            last = all.map(it => it.id)
            const frees = room(all.reduce((sum, it) => sum + it.freed, 0), all[0].inBin)
            App.toastAction("success", all.length === 1 ? qsTr("%1 is archived").arg(all[0].name) : qsTr("%Ln instances are archived", "", all.length),
                            (frees + " " + qsTr("Restore is in Settings, under Storage.")).trim(),
                            qsTr("Undo"), all.length === 1 ? "library.unarchive:" + last[0] : "library.unarchiveAll")
        }
        function onRestored(name, instanceId, missing) {
            if (missing > 0) {
                const names = Storage.missingFiles[instanceId] || []
                App.toastAction("warning", qsTr("%1 is back, but %Ln files are missing", "", missing).arg(name),
                                qsTr("Portal could not get them: %1").arg(names.slice(0, 3).join(", ")) + (names.length > 3 ? " " + qsTr("and %1 more").arg(names.length - 3) : ""),
                                qsTr("Try again"), "library.getMissing:" + instanceId)
            } else if (!LibraryFlow.archivesSaid) {
                App.toastAction("success", qsTr("%1 is back").arg(name), qsTr("It is in your library again."), qsTr("Open"), "library.openCopy:" + instanceId)
            }
        }
    }
    // An export can outlive its dialog (Stop is the only way to end it early), so the
    // result is said here.
    Connections {
        target: exporter.active ? LibraryJobs : null
        function onExported(name, path) {
            App.toastAction("success", qsTr("%1 was exported").arg(name), path, qsTr("Show in folder"), "library.reveal:" + path)
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.sunken
    }

    // Lies over the window only in the moment after an instance was pressed, and lets every press
    // through but the second one of a double click.
    MouseArea {
        anchors.fill: parent
        z: 100
        enabled: SecondPress.instance !== null
        acceptedButtons: Qt.LeftButton
        onPressed: mouse => {
            const p = mapToItem(null, mouse.x, mouse.y)
            mouse.accepted = SecondPress.take(p.x, p.y)
        }
    }

    // The side buttons of a mouse go along the history, wherever the pointer is. Every other press and the wheel go
    // through. A dialog lies over this and keeps them.
    MouseArea {
        objectName: "sideButtons"
        anchors.fill: parent
        z: 101
        enabled: shell.padCover() === null
        acceptedButtons: Qt.BackButton | Qt.ForwardButton
        onPressed: mouse => mouse.button === Qt.BackButton ? shell.back() : shell.forward()
    }

    // Files, links and codes dropped anywhere or pasted with Ctrl V. Under everything, so a
    // page that takes drops of its own is asked first.
    WayInDrop {
        id: wayIn
        anchors.fill: parent
    }

    Sidebar {
        id: sidebar
        z: 5
        height: parent.height
        current: shell.person !== null && shell.person.id === People.myId ? "profile" : shell.page === "instance" ? "library" : shell.page
        compact: shell.compactSidebar
        openInstanceId: shell.page === "instance" && shell.person === null ? shell.pageArgs.id || "" : ""
        onNavigate: name => shell.go(name)
        onOpenInstance: instance => shell.openInstance(instance)
        onAccountRequested: shell.showAccounts()
        onProfileRequested: People.open(People.myId, People.myName)
        onSignInRequested: accountId => shell.fixLaunch(accountId.length > 0 ? "signInAgain" : "signIn", "", accountId)
    }

    // The top bar and the page are placed for the width the sidebar is going to
    // have, so toggling it lays them out once; only the sidebar itself slides.
    TopBar {
        id: topBar
        anchors.left: parent.left
        anchors.leftMargin: sidebar.targetWidth
        anchors.right: parent.right
        // The pages with a WinterSnow.
        snowHere: shell.person !== null || ["home", "friends", "stats"].indexOf(shell.page) >= 0
        sidebarCompact: shell.compactSidebar
        onPaletteRequested: commander.summon()
        onSidebarToggled: shell.sidebarPinnedOpen = !shell.sidebarPinnedOpen
        onOpenInstance: instance => shell.openInstance(instance)
        onNavigate: (name, args) => shell.go(name, args)
    }
    // What waits for the player, for the bell.
    NoticeSources {
        viewed: shell.page === "instance" ? String(shell.pageArgs.id || "") : ""
    }
    NoticeActions {}
    Connections {
        target: Notices
        function onListWanted() { topBar.showNotifications() }
        function onActed(action, key) {
            if (action === "portal.new") {
                Notices.done(key)
                PortalUpdate.showNews()
                return
            }
            if (action !== "rate.played")
                return
            Notices.done(key)
            if (Reviews.toRate.length === 0)
                return
            ratePlayed.active = true
            ratePlayed.item.beginPlayed(Reviews.toRate)
            Reviews.ratedPlayed()
        }
    }
    Loader {
        id: ratePlayed
        active: false
        sourceComponent: RateModsDialog {}
    }
    Connections {
        target: PortalUpdate
        function onNewsWanted(which) {
            whatsNew.active = true
            whatsNew.item.begin(which)
        }
    }
    Loader {
        id: whatsNew
        active: false
        sourceComponent: WhatsNewDialog {}
    }

    // The page sits on a panel with one rounded corner, tucked under the chrome.
    Item {
        id: stage
        anchors.left: parent.left
        anchors.leftMargin: sidebar.targetWidth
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

            // Commands for a scripted run that arrive before the page exists wait here.
            property var waiting: ({})

            // The page on screen, and the one kept up under a page that is still being built.
            property string showing: ""
            property string holding: ""
            // The page asked for has taken longer than a blink: its skeleton is up.
            property bool late: true
            // True once the first page has been shown; what is not needed for that waits for it.
            property bool started: false

            function turn() {
                const next = slotFor(shell.page)
                if (!next || next.ready)
                    return
                // It could not be loaded the last time, or while it was built ahead: tried afresh.
                if (next.broken)
                    next.again()
                if (showing === "") {
                    // The window has just opened: the first frame already has the page's shape.
                    late = true
                    return
                }
                holding = showing
                late = false
                lateTimer.restart()
            }

            function arrived() {
                lateTimer.stop()
                holding = ""
                late = false
                showing = shell.page
                if (!started)
                    shell.marks.shown = Date.now()
                started = true
                tookMs = Date.now() - askedAt
            }

            // When the page now open was asked for, and how long it was until it stood
            // there whole. A scripted run reads it to say what a click costs.
            property double askedAt: Date.now()
            property int tookMs: -1

            function itemFor(name) {
                for (let i = 0; i < repeater.count; i++) {
                    const loader = repeater.itemAt(i)
                    if (loader && loader.name === name)
                        return loader.item
                }
                return null
            }

            function slotFor(name) {
                for (let i = 0; i < repeater.count; i++) {
                    const loader = repeater.itemAt(i)
                    if (loader && loader.name === name)
                        return loader
                }
                return null
            }

            function deliver(name) {
                const slot = slotFor(name)
                if (slot)
                    slot.deliver()
            }

            function focusPage(name) {
                const it = itemFor(name)
                if (it)
                    it.forceActiveFocus()
            }

            function whenReady(name, action) {
                const item = itemFor(name)
                if (item) {
                    action(item)
                    return
                }
                const next = Object.assign({}, waiting)
                next[name] = (next[name] || []).concat([action])
                waiting = next
            }

            function loading() {
                for (let i = 0; i < repeater.count; i++) {
                    const loader = repeater.itemAt(i)
                    if (loader && loader.status === Loader.Loading)
                        return true
                }
                return false
            }

            Repeater {
                id: repeater
                model: shell.pageNames

                PageLoader {
                    id: slot

                    required property string modelData
                    readonly property string name: modelData
                    objectName: "pageSlot-" + name
                    readonly property bool current: shell.page === name
                    readonly property bool ready: status === Loader.Ready
                    readonly property bool shown: current && ready
                    // The page that was open stays up, inert, while the one asked for is built.
                    readonly property bool held: pages.holding === name && ready
                    // It has been on screen since it was built.
                    property bool seen: false
                    // Where it was when it was put away, until it has gone back there.
                    property var kept: null
                    // The place in Settings that was asked for last.
                    property string settingsPlace: ""

                    // A page that is not on screen keeps the size it had, so the window being
                    // resized does not lay out every page that was built ahead. It takes the
                    // current size when it is shown (and while it is still being built).
                    Binding {
                        target: slot
                        property: "width"
                        value: pages.width
                        when: slot.current || !slot.ready
                        restoreMode: Binding.RestoreNone
                    }
                    Binding {
                        target: slot
                        property: "height"
                        value: pages.height
                        when: slot.current || !slot.ready
                        restoreMode: Binding.RestoreNone
                    }

                    enabled: current && shell.person === null
                    asynchronous: true
                    // Never while it is being built: a page put together over several frames
                    // would show its parts arriving.
                    visible: shown || held
                    z: current ? 1 : 0
                    page: shell.visited[name] === true && shell.parked[name] === undefined ? shell.sources[name] : ""
                    // Every page comes in the same way, whether it was kept or just built.
                    onShownChanged: {
                        if (!shown)
                            return
                        seen = true
                        pages.arrived()
                        enter.restart()
                    }

                    // What the page needs to know about where it is now: who it is
                    // showing (the instance page) or where to jump to (settings).
                    function deliver() {
                        const it = item
                        if (!it)
                            return
                        const args = shell.pageArgs
                        if (name === "instance") {
                            const inst = args.id !== undefined ? Library.byId(args.id) : null
                            if (it.instance !== inst) {
                                if (it.tab !== undefined)
                                    it.tab = "overview"
                                it.instance = inst
                            }
                            // A caller can ask for a tab, as Home does when it opens the logs after a crash.
                            if (args.tab !== undefined && it.tab !== undefined)
                                it.tab = args.tab
                            // One setting of it, from a notice about it.
                            if (args.setting !== undefined && it.showSetting !== undefined)
                                it.showSetting(args.setting)
                            // The bell's row about a world that was tried on another version.
                            if (args.trial !== undefined && it.takeTrial !== undefined)
                                it.takeTrial(args.trial, args)
                            // Home's crash row: the way out it offered is taken here, as the Overview would.
                            if (args.crashAction !== undefined && it.takeCrashAction !== undefined)
                                it.takeCrashAction(args.crashAction, args)
                            // One file of it, from the search or from a notice about it.
                            if (args.find !== undefined && it.findContent !== undefined)
                                it.findContent(args.find, args)
                            // One world or server of its statistics, and the pictures of a day.
                            if (args.place !== undefined && it.takePlace !== undefined)
                                it.takePlace(args.place, args)
                            if ((args.shots !== undefined || args.withPlayer !== undefined) && it.takeShots !== undefined)
                                it.takeShots(args)
                            if (args.changeGame === true && inst !== null && it.askChangeGame !== undefined)
                                it.askChangeGame()
                        } else if (it.args !== undefined) {
                            it.args = args
                        } else if (name === "settings") {
                            // Back to the place that was asked for last: they may have gone on from it since, and a
                            // search they cleared is not put back.
                            const place = JSON.stringify(shell.placeOf(name, args))
                            const kept = shell.retracing && place === slot.settingsPlace
                            slot.settingsPlace = place
                            if (!kept && (args.section !== undefined || args.query !== undefined))
                                it.arrive(args.section || "", args.query || "", args.row || "")
                        }
                    }

                    onLoaded: {
                        settingsPlace = ""
                        seen = shown
                        if (kept) {
                            settingsPlace = kept.settingsPlace
                            item.takeBack(kept.page)
                            seen = true
                            kept = null
                        }
                        if (item.openInstance)
                            item.openInstance.connect(shell.openInstance)
                        if (item.createRequested)
                            item.createRequested.connect(shell.createWay)
                        if (item.navigate)
                            item.navigate.connect((name, args) => shell.go(name, args))
                        if (item.replaceRequested)
                            item.replaceRequested.connect((name, args) => shell.replace(name, args))
                        if (item.backRequested)
                            item.backRequested.connect(shell.back)
                        // A page that declares `active` is told when it may draw and tick.
                        if (item.active !== undefined)
                            item.active = Qt.binding(() => slot.current && !shell.asleep && shell.person === null)
                        if (current) {
                            deliver()
                            shell.giveFocus()
                        }
                        const queued = pages.waiting[name]
                        if (queued) {
                            const next = Object.assign({}, pages.waiting)
                            delete next[name]
                            pages.waiting = next
                            for (const action of queued)
                                action(item)
                        }
                    }

                    ParallelAnimation {
                        id: enter
                        NumberAnimation { target: slot; property: "opacity"; from: Theme.enterFrom; to: 1; duration: Theme.fast }
                        NumberAnimation { target: rise; property: "y"; from: Theme.rise; to: 0; duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                    }
                    transform: Translate { id: rise }
                }
            }

            // The page asked for, when it cannot be loaded.
            readonly property PageLoader broken: {
                for (let i = 0; i < repeater.count; i++) {
                    const loader = repeater.itemAt(i)
                    if (loader && loader.current)
                        return loader.broken ? loader : null
                }
                return null
            }
            onBrokenChanged: if (broken) { lateTimer.stop(); holding = "" }
            // Made from what the window already has, and not from a file: a file could fail to load just as the page did.
            Loader {
                anchors.fill: parent
                z: 2
                active: pages.broken !== null
                sourceComponent: PageTrouble {
                    again: pages.broken !== null && pages.broken.misses > 2
                    onAgainRequested: {
                        // Its shape is up while it is tried, not the page before it.
                        pages.late = true
                        pages.broken.again()
                    }
                }
                onLoaded: item.takeFocus()
            }

            // Shown in place of a page that takes longer than a blink to build. Until then
            // the page before it stays, so a click never leads to an empty frame.
            Loader {
                anchors.fill: parent
                active: pages.late
                source: active ? "PageSkeleton.qml" : ""
                onLoaded: item.page = Qt.binding(() => shell.page)
            }
            Timer {
                id: lateTimer
                interval: 100
                onTriggered: {
                    pages.holding = ""
                    pages.late = true
                }
            }
            Connections {
                target: shell
                function onPageChanged() {
                    pages.turn()
                }
            }
        }

        // A profile, over the page it was opened from. Made when it opens and gone when it closes.
        PageLoader {
            id: personHost
            objectName: "personHost"
            anchors.fill: parent
            anchors.leftMargin: 1
            anchors.topMargin: 1
            z: 2
            active: shell.person !== null
            page: active ? "../people/ProfilePage.qml" : ""
            // Closed and opened again is asked for afresh.
            onActiveChanged: if (!active) misses = 0
            onLoaded: {
                item.personId = Qt.binding(() => shell.person ? shell.person.id : "")
                item.personName = Qt.binding(() => shell.person ? shell.person.name : "")
                item.closeRequested.connect(shell.leavePerson)
                const place = shell.person.place
                if (place)
                    item.place = place
                item.placeChanged.connect(() => { if (shell.person && shell.person.id === item.personId) shell.person.place = item.place })
                item.navigate.connect((name, args) => shell.go(name, args))
                shell.opened(item, shell.person.byKey)
            }
        }
        // Without this a profile that cannot be loaded would leave the page under it dead and nothing said.
        Loader {
            anchors.fill: personHost
            z: 3
            active: personHost.broken
            sourceComponent: PageTrouble {
                again: personHost.misses > 2
                onAgainRequested: personHost.again()
            }
            onLoaded: item.takeFocus()
        }
    }

    // Over the page, when the instance it was asked for is not there. Built the
    // first time that happens.
    Loader {
        id: missing
        anchors.left: parent.left
        anchors.leftMargin: sidebar.targetWidth
        anchors.top: topBar.bottom
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        active: false
        source: active ? "MissingInstance.qml" : ""

        function takeFocus() {
            if (item)
                item.takeFocus()
        }
        onLoaded: {
            item.shown = Qt.binding(() => shell.instanceGone)
            item.canGoBack = Qt.binding(() => shell.trailIndex > 0)
            item.libraryRequested.connect(() => shell.go("library"))
            item.backRequested.connect(shell.back)
        }
        Connections {
            target: shell
            function onInstanceGoneChanged() {
                if (shell.instanceGone)
                    missing.active = true
            }
        }
    }

    // Pages nobody has opened yet are built one at a time while nothing else is
    // going on, so the first click on one finds it ready.
    Timer {
        id: warmer
        // Short, so the whole round is over a few seconds after the window opens.
        interval: 350
        repeat: true
        running: shell.warmPages && !shell.asleep
        onTriggered: {
            const slot = pages.slotFor(shell.page)
            if (!slot || !slot.ready || pages.loading() || !Pace.quiet(800))
                return
            // Every page, the likeliest next click first. The Library was missing from this
            // round, so the first click on it was the one click that had to wait for a build.
            for (const name of ["library", "home", "discover", "settings", "friends", "wardrobe", "instance"]) {
                // Put away while nobody looked.
                if (shell.parked[name] !== undefined) {
                    shell.unpark(name)
                    return
                }
                if (shell.available(name) && shell.visited[name] !== true && warmer.worth(name)) {
                    shell.ask(name)
                    return
                }
            }
            stop()
        }

        // Discover and the Wardrobe cost the most to build out of sight: Discover asks the network
        // for its front and fades its pictures in, the Wardrobe sets up its figure. About 50 MB each,
        // and memory a page once took is not given back when it goes. They were built ahead for anyone
        // who had opened them once, which came to every start for most people; built on the first
        // click instead, behind the skeleton, Discover stands there in about 20 ms and the Wardrobe in
        // about a quarter of a second.
        readonly property var heavy: ["discover", "wardrobe"]

        function worth(name) {
            return heavy.indexOf(name) < 0
        }
    }

    // The palette is built once the first page is up and the window is quiet, so
    // Ctrl+K never has to build it.
    Timer {
        interval: 600
        repeat: true
        running: !commander.warmed && !warmer.running && !shell.asleep
        onTriggered: {
            const slot = pages.slotFor(shell.page)
            if (shell.asleep || !slot || !slot.ready || pages.loading() || commander.showing || !Pace.quiet(800))
                return
            commander.warm()
        }
    }

    // What follows is not part of the first frame, so none of it is read from disk
    // until it is wanted: each is named by its file, and built the first time.

    // Messages. The first one builds the lane.
    Loader {
        id: toasts
        readonly property bool hasAction: item !== null && item.hasAction
        readonly property string actionKey: item !== null && item.current ? item.current.actionKey : ""

        function runAction() {
            if (item)
                item.runAction()
        }

        active: false
        source: active ? "Toasts.qml" : ""
        onLoaded: {
            item.laneX = Qt.binding(() => topBar.x + topBar.laneX)
            // The bell's list says the same as the update's message, with more room: one place at a time.
            topBar.notificationsShown.connect(() => item.withdraw("portal.update."))
            item.laneY = Qt.binding(() => topBar.y + 4)
            item.laneWidth = Qt.binding(() => topBar.laneWidth)
            item.laneHeight = Qt.binding(() => topBar.height - 8)
            item.asleep = Qt.binding(() => shell.asleep)
            item.attended = Qt.binding(() => shell.windowActive)
        }
    }
    Connections {
        target: App
        enabled: toasts.item === null
        function onToastRequested(kind, title, detail) {
            toasts.active = true
            toasts.item.show(kind, title, detail)
        }
        function onToastActionRequested(kind, title, detail, actionLabel, actionKey) {
            toasts.active = true
            toasts.item.show(kind, title, detail, actionLabel, actionKey)
        }
    }

    // A Mac's Portal has no updater of its own: it looks for a new version and says when one is out.
    Connections {
        target: SourceUpdate
        function onOut(version) {
            App.toastAction("info", qsTr("Portal %1 is out").arg(version), qsTr("Quit Portal first. Then open the disk image and drag Portal Launcher into Applications to replace this one."),
                            qsTr("Download"), "portal.source.get")
        }
    }

    Loader {
        id: forGood
        property var asked: null

        function ask(instanceId, name) {
            if (item) {
                item.ask(instanceId, name)
            } else {
                asked = { id: instanceId, name: name }
                active = true
            }
        }

        active: false
        source: active ? "DeleteForGoodDialog.qml" : ""
        onLoaded: item.ask(asked.id, asked.name)
    }

    // What an archive takes and frees, asked before one is made.
    Loader {
        id: archiving
        property var asked: []

        function ask(instanceIds) {
            if (item) {
                item.ask(instanceIds)
            } else {
                asked = instanceIds
                active = true
            }
        }

        active: false
        source: active ? "ArchiveDialog.qml" : ""
        onLoaded: item.ask(asked)
    }

    // Worlds and favorite screenshots the player would miss: asked before anything is moved.
    Loader {
        id: missed
        active: false
        sourceComponent: InstanceConfirm {
            objectName: "muchInside"
        }
    }
    Connections {
        target: Library
        function onMuchInside(ids, name, said) {
            missed.active = true
            const undo = Qt.platform.os === "windows" ? qsTr("Deleting moves them to the recycle bin with everything else.") : qsTr("Deleting moves them to the trash with everything else.")
            missed.item.ask(ids.length === 1 ? qsTr("Delete \"%1\"?").arg(name) : qsTr("Delete %Ln instances?", "", ids.length),
                            said + " " + undo, qsTr("Delete"), () => Library.removeSure(ids),
                            ids.length === 1 ? qsTr("Archive it instead") : "", ids.length === 1 ? () => LibraryFlow.archive(ids[0]) : null)
        }
    }

    // Instances in a folder that a cloud client keeps in sync.
    Loader {
        id: synced
        active: false
        source: active ? "SyncedFolderDialog.qml" : ""
        onLoaded: item.open()
    }
    Connections {
        target: SyncedFolders
        function onWanted() {
            if (synced.item)
                synced.item.open()
            else
                synced.active = true
        }
    }

    Loader {
        id: creator
        property var preset: ({})
        active: false
        source: active ? "../library/CreateInstanceDialog.qml" : ""
        onLoaded: item.start(preset)
    }
    Connections {
        target: creator.item
        ignoreUnknownSignals: true
        function onCreated(instance) {
            const library = pages.itemFor("library")
            if (library)
                library.selected = instance
            // Its own page, whichever one was open: another instance's page would look like the new one.
            // One of several fetched from the account lands in the library without a word more than the note.
            if (!Together.broughtPack(instance.instanceId))
                shell.openInstance(instance)
            const leftOut = instance.leftOut ? instance.leftOut() : ""
            App.toast("success", qsTr("%1 is ready").arg(instance.name),
                      leftOut.length > 0 ? qsTr("Left out of the zip, to keep your PC safe: %1. Set them yourself in the instance's settings if you trust where it came from.").arg(leftOut)
                                         : instance.fetching ? qsTr("Its game files are downloading in the background. Press Play whenever you like.") : qsTr("Press Play to download the game and start."))
        }
    }
    Loader {
        id: duplicator
        property var target: null
        active: false
        source: active ? "../instance/InstanceDuplicateDialog.qml" : ""
        onLoaded: item.show(target)
    }
    Connections {
        target: duplicator.item
        ignoreUnknownSignals: true
        function onCopied(made) {
            if (made)
                App.toastAction("success", qsTr("Made %1").arg(made.name), "", qsTr("Open"), "library.openCopy:" + made.instanceId)
            else
                App.toast("success", qsTr("Copy made"), qsTr("It is in your library."))
        }
    }
    Loader {
        id: exporter
        property var target: null
        active: false
        source: active ? "../library/ExportDialog.qml" : ""
        onLoaded: item.show(target)
    }

    // The command palette. A quiet moment after start builds it (see below), so
    // Ctrl+K finds it ready; asked for before that, it is built on the spot.
    Loader {
        id: commander
        readonly property bool warmed: item !== null && item.warmed
        readonly property bool warming: item !== null && item.warming
        readonly property bool showing: item !== null && item.visible
        readonly property var results: item ? item.results : []

        function summon() {
            active = true
            // Its rows are what the palette searches for settings; null until that page is built.
            item.settingsPage = pages.itemFor("settings")
            item.summon()
        }
        function close() {
            if (item)
                item.close()
        }
        function warm() {
            active = true
            item.settingsPage = pages.itemFor("settings")
            item.warm()
        }
        function bench(words, runs) {
            active = true
            return item.bench(words, runs)
        }

        active: false
        source: active ? "CommandPalette.qml" : ""
        onLoaded: {
            item.navigate.connect((name, args) => shell.go(name, args))
            item.openInstance.connect(shell.openInstance)
            item.newInstanceRequested.connect(() => shell.newInstance())
            item.importRequested.connect(() => shell.createWay("import"))
            item.accountsRequested.connect(shell.showAccounts)
            item.sidebarToggled.connect(() => shell.sidebarPinnedOpen = !shell.sidebarPinnedOpen)
            item.backRequested.connect(shell.back)
        }
    }
    Connections {
        target: commander.item
        enabled: onboarding.item !== null
        function onOpened() {
            if (!commander.warming)
                onboarding.item.paletteOpened()
        }
    }

    // Sharing dialogs and friend notifications, reachable from any page.
    Loader {
        id: social
        anchors.fill: parent
        z: 49
        // Built once the first page is up: nothing in it is needed to draw the window,
        // and read any earlier it would be read ahead of that page.
        active: shell.available("friends") && pages.started
        asynchronous: true
        source: active ? "../friends/FriendsOverlay.qml" : ""
        onLoaded: {
            item.navigate.connect((name, args) => shell.go(name, args))
            item.createRequested.connect(preset => shell.newInstance(preset))
        }
    }

    // What Play asks and says in the window: who is playing, an update or memory to decide on,
    // files nobody checked, stopping a game that is up, and a start that cannot happen with the
    // one thing that fixes it. Built the first time a start has something to ask.
    Loader {
        id: asker
        property var waiting: null

        function ask(question) {
            if (item) {
                item.show(question)
            } else {
                waiting = question
                active = true
            }
        }

        active: false
        source: active ? "LaunchAsk.qml" : ""
        onLoaded: {
            item.fixRequested.connect((fix, question) => shell.fixLaunch(fix, question.instanceId, question.accountId || ""))
            if (waiting) {
                item.show(waiting)
                waiting = null
            }
        }
    }
    Connections {
        target: Library
        function onLaunchAsked(question) {
            asker.ask(question)
        }
        function onLaunchQuestionClosed(id) {
            if (asker.item)
                asker.item.retract(id)
        }
        function onPackUpdateForPlay(instanceId, projectKey, target) {
            shell.updateThenPlay(instanceId, projectKey, target)
        }
    }
    Connections {
        target: WayIn
        function onNavigateRequested(name, args) {
            shell.go(name, args)
        }
        function onImportRequested(source) {
            shell.newInstance({ from: "file", file: source })
        }
        function onLinkRequested(kind, id) {
            if (social.item)
                social.item.openLink(kind, id)
            else if (kind === "instance")
                shell.go("instance", { id: id })
            else
                shell.go("friends", { invite: true })
        }
    }
    // The drop state, over everything but first-run setup. It takes no input.
    WayInVeil {
        anchors.fill: parent
        z: 90
        seen: wayIn.seen
    }

    // First run. Covers everything until setup is finished or skipped.
    Loader {
        id: onboarding
        anchors.fill: parent
        z: 100
        active: Setup.needed
        source: active ? "../onboarding/OnboardingFlow.qml" : ""
        onLoaded: item.forceActiveFocus()
        // The keyboard was in it, and Qt leaves it on this empty Loader: the page gets it back.
        onActiveChanged: if (!active) Qt.callLater(shell.takeBackFocus)
    }

    // Scripted runs only (see lab): never running otherwise.
    Timer {
        id: gcStorm
        interval: 2
        repeat: true
        onTriggered: gc()
    }

    // Where the keyboard is: the item, whether it is inside the page that is open, and whether it is on screen.
    function describeFocus() {
        const item = Window.window ? Window.window.activeFocusItem : null
        if (!item)
            return { item: "none", page: page }
        const current = pages.slotFor(page)
        let inPage = false
        let sidebarOrBar = false
        for (let p = item; p; p = p.parent) {
            if (p === current)
                inPage = true
            if (p === sidebar || p === topBar)
                sidebarOrBar = true
        }
        const at = item.mapToItem(null, 0, 0)
        const onScreen = item.visible && at.x + item.width > 0 && at.y + item.height > 0 && at.x < shell.width && at.y < shell.height
        // What a person would call it: its accessible name or its text, after the object name.
        const said = item.Accessible && item.Accessible.name ? item.Accessible.name : item.text !== undefined ? String(item.text) : ""
        return {
            item: item.objectName || String(item).split("(")[0],
            said: said.slice(0, 40),
            page: page,
            inCurrentPage: inPage,
            inChrome: sidebarOrBar,
            onScreen: onScreen,
            x: Math.round(at.x),
            y: Math.round(at.y)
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
        // A controller button, a direction or "scroll:x,y", as if from a pad. Without the
        // backend it goes to the shell directly.
        case "pad":
            if (gamepad) {
                gamepad.simulate(c.input)
            } else if (["up", "down", "left", "right"].indexOf(c.input) >= 0) {
                padNav.move(c.input)
            } else if (c.input.startsWith("scroll:")) {
                const xy = c.input.slice(7).split(",")
                padNav.scroll(Number(xy[0]), Number(xy[1]))
            } else {
                padNav.button(c.input)
            }
            return describeFocus()
        case "back": back(); break
        case "theme": Theme.dark = c.dark; if (c.accent) Theme.accent = c.accent; break
        case "dataset": Library.dataset = c.name; break
        case "covers": Library.coversReady = c.on; break
        case "sidebar": sidebarPinnedOpen = c.open; break
        case "palette": c.open ? commander.summon() : commander.close(); break
        case "paletteFind": return JSON.stringify(commander.results.map(r => ({ section: r.section, title: r.title, hint: r.hint })))
        case "newInstance": newInstance(c.preset); break
        case "duplicate": LibraryFlow.duplicate(Library.byId(c.id)); break
        case "export": LibraryFlow.exportInstance(Library.byId(c.id)); break
        case "create": {
            // Sets the open create dialog's fields and can press its button.
            const d = creator.item
            if (!d)
                return "{}"
            for (const key of Object.keys(c.set || {}))
                d[key] = c.set[key]
            if (c.sourceId !== undefined)
                d.source = Library.byId(c.sourceId)
            if (c.pickFile)
                d.file = LibraryJobs.choosePackFile()
            if (c.submit)
                d.submit()
            return JSON.stringify({ advanced: d.advanced, from: d.from, builds: d.builds.length, loaderVersion: d.loaderVersion, canCreate: d.canCreate, error: d.error, waiting: d.waiting, visible: d.visible })
        }
        case "exportRun": {
            const d = exporter.item
            if (!d)
                return "{}"
            for (const key of Object.keys(c.set || {}))
                d[key] = c.set[key]
            if (c.submit)
                d.submit()
            return JSON.stringify({ format: d.format, busy: d.busy, error: d.error, visible: d.visible, formats: d.formats })
        }
        case "accounts": showAccounts(); break
        // Collects garbage every few milliseconds, so anything that only survives by luck shows itself.
        case "gcstorm": gcStorm.running = c.on !== false; break
        // One whole collection, and how many milliseconds it took.
        case "gc": {
            const before = Date.now()
            gc()
            return String(Date.now() - before)
        }
        case "libraryState": return JSON.stringify({ loaded: Library.loaded, count: Library.count, creating: Library.creating, exporting: exporter.active ? LibraryJobs.exporting : false, idle: !Library.creating && !LibraryJobs.exporting && Activity.busy === 0 })
        case "toast": App.toast(c.kind, c.title, c.detail); break
        case "toastAction": App.toastAction(c.kind, c.title, c.detail || "", c.label, c.key); break
        case "launch": Library.launch(c.id !== undefined ? Library.byId(c.id) : Library.all[c.index], c.target); break
        case "setAside": Library.setAside(c.id !== undefined ? Library.byId(c.id) : Library.all[c.index]); break
        case "press": Library.press(c.id !== undefined ? Library.byId(c.id) : Library.all[c.index]); break
        case "stop": Library.stop(c.id !== undefined ? Library.byId(c.id) : Library.all[c.index]); break
        case "instanceState": {
            const inst = Library.byId(c.id)
            return JSON.stringify(inst ? { launching: inst.launching, running: inst.running, aside: inst.asideState, stage: inst.stage, progress: inst.progress, launchEnd: inst.launchEnd, launchEndDetail: inst.launchEndDetail, launchEndFix: inst.launchEndFix || "", over: !inst.launching && !inst.running } : {})
        }
        case "running": Library.stageLaunch(Library.all[c.index], c.on ? "running" : "closed"); break
        // Puts an instance (by id, else by place) through the states of a launch without starting anything.
        case "launchState": Library.stageLaunch(c.id !== undefined ? Library.byId(c.id) : Library.all[c.index], c.state, c.progress || 0, c.stage || ""); break
        // Puts the question a start would ask on screen, in its real words, with nothing behind it.
        case "stageAsk": Library.stageAsk(c.id !== undefined ? Library.byId(c.id) : Library.all[c.index || 0], c.what); break
        // Presses a choice in the open question (never a sign-in in a scripted run).
        case "askPick": if (asker.item) asker.item.pick(c.key); break
        case "asked": return JSON.stringify(asker.item && asker.item.question ? { visible: asker.item.visible, what: asker.item.question.what, title: asker.item.title, choices: asker.item.choices.map(x => x.key) } : { visible: false })
        case "playBlock": return JSON.stringify(Library.playBlock)
        // What the one way in makes of some text, does with it, or shows while it is dragged over the window.
        case "wayIn": return JSON.stringify(WayIn.read(c.text))
        case "wayInAct": WayIn.act(c.text, c.key || ""); break
        case "drag": c.on === false ? wayIn.unstage() : wayIn.stage(c.urls || [], c.text || ""); break
        case "remove": Library.remove(Library.all[c.index]); break
        case "background": forceBackground = c.on; break
        case "trash": Library.trashWorks = c.on; break
        case "removeId": Library.remove(Library.byId(c.id)); break
        case "undoRemove": Library.undoRemove(c.removal || 0); break
        case "copyNow": Library.create({ from: "instance", sourceId: c.id, name: c.name, copyWorlds: true }); break
        case "activity": return JSON.stringify({ busy: Activity.busy, failed: Activity.failed, idle: Activity.busy === 0, jobs: Activity.snapshot() })
        case "notice": Notices.post(c.notice); break
        case "notices": return JSON.stringify(Notices.rows)
        case "noticesPublish": Notices.publish(c.source, c.all); break
        case "noticesLab": Notices.lab(c); break
        case "toasts": return JSON.stringify(App.toastLog())
        // Portal's own update: what the notice and Settings read, and the presses they offer.
        // The state is also a key of its own ("is_ready": true), for an until step.
        case "portalUpdate": return JSON.stringify({ ["is_" + PortalUpdate.state]: true, state: PortalUpdate.state, way: PortalUpdate.way, offered: PortalUpdate.offered, running: PortalUpdate.running,
                                                      version: PortalUpdate.version, progress: PortalUpdate.progress, paused: PortalUpdate.paused,
                                                      autoUpdate: PortalUpdate.autoUpdate, pinned: PortalUpdate.pinned, game: PortalUpdate.game,
                                                      restartArmed: PortalUpdate.restartArmed, waiting: PortalUpdate.waiting, error: PortalUpdate.error,
                                                      backTo: PortalUpdate.backTo, goingBack: PortalUpdate.goingBack, requested: PortalUpdate.requested,
                                                      handedOver: PortalUpdate.handedOver, installer: PortalUpdate.installer, notIn: PortalUpdate.notIn, repaired: PortalUpdate.repaired,
                                                      lastStart: PortalUpdate.lastStart() })
        case "portalUpdateDo": {
            if (c.what === "auto")
                PortalUpdate.autoUpdate = c.on !== false
            else if (typeof PortalUpdate[c.what] === "function")
                PortalUpdate[c.what]()
            break
        }
        // Presses a toast's button the way its button does.
        case "toastPress": App.toastActionTriggered(c.key); break
        case "palettebench": return JSON.stringify(commander.bench(c.words, c.runs || 20))
        case "focus": return JSON.stringify(describeFocus())
        // Words that do not fit under one item (by objectName; the open page without one): see LayoutProbe.js.
        case "layout": {
            // "@popups": each open dialog, popover and menu on its own.
            if (c.object === "@popups")
                return JSON.stringify(LayoutProbe.popups(Window.window.contentItem, c.limit || 40))
            const root = c.object ? LayoutProbe.find(Window.window.contentItem, c.object) : frontPage()
            return JSON.stringify(root ? LayoutProbe.probe(root, c.limit || 40) : [{ kind: "missing", what: c.object || page }])
        }
        // Whether an item is on screen, for a script's `until`: friends, search results and pages come when they come.
        case "there": {
            const item = LayoutProbe.find(Window.window.contentItem, c.object)
            return JSON.stringify({ there: !!item && item.visible && item.width > 0 })
        }
        // The page's Tab stops in the order Tab takes them.
        case "padState": {
            const pool = padNav.candidates()
            const kb = padKeys.item
            return JSON.stringify({
                focus: describeFocus(),
                active: Pad.active,
                root: String(pool.root).split("(")[0],
                count: pool.items.length,
                start: pool.start ? (pool.start.objectName || String(pool.start).split("(")[0]) : null,
                pageCount: pageOrder().length,
                shoulder: (who => who ? (who.objectName || String(who).split("(")[0]) : null)(padNav.claimant(padNav.focused(), "padShoulder")),
                keyboard: kb ? { showing: kb.showing, x: kb.x, y: kb.y, w: kb.width, h: kb.height } : null
            })
        }
        case "focusOrder": {
            const root = frontPage()
            return JSON.stringify(pageOrder().map(i => {
                const at = readingPlace(i, root)
                return (i.objectName || String(i).split("(")[0]) + " " + Math.round(at.x) + "," + Math.round(at.y)
            }))
        }
        // tookMs: from the click to the page standing there whole. warm: the pages and the
        // palette that are built ahead in quiet moments are all built.
        case "where": return JSON.stringify({ page: page, there: pages.itemFor(page) !== null, broken: pages.broken !== null, pages: App.pages, tookMs: pages.tookMs, warm: warmedUp, marks: marks })
        case "resize": Window.window.width = c.w; Window.window.height = c.h; break
        case "lastLaunch": return JSON.stringify(Library.lastLaunch())
        case "warm": warmPages = c.on; break
        case "rest": App.rest(); break
        case "built": return JSON.stringify({ visited: visited, parked: Object.keys(parked), away: away })
        // Lets a page that is built go again (not the open one), to see what that gives back.
        case "forget": {
            if (c.page === page || visited[c.page] !== true)
                break
            const next = Object.assign({}, visited)
            delete next[c.page]
            visited = next
            break
        }
        // Builds a page out of sight the way the warm-up does, to see what each one costs.
        case "ask": ask(c.page); break
        case "prop": {
            const name = page
            pages.whenReady(name, item => { item[c.name] = c.value })
            break
        }
        case "motion": Theme.reduceMotion = !c.on; break
        case "snow":
            Winter.watched = true
            if (c.on !== undefined)
                Settings.snow = c.on
            if (c.pass > 0)
                Winter.passed(c.pass)
            break
        case "friends": case "sharing": case "share": case "packUpdate": case "joinMods": case "worlds": case "crew": case "help": case "chat":
            if (social.item) {
                social.item.lab(c)
            } else {
                // Asked before that part is made: it waits its turn instead of being lost.
                const late = () => { social.loaded.disconnect(late); social.item.lab(c) }
                social.loaded.connect(late)
            }
            break
        case "probe": {
            // What a page says about itself (the open one unless a name is given), for a script that checks it.
            const item = pages.itemFor(c.page || page)
            // A probe that throws says why instead of answering nothing at all.
            try {
                return JSON.stringify(item && item.probe ? item.probe() : {})
            } catch (e) {
                return JSON.stringify({ error: String(e) })
            }
        }
        case "invoke": {
            // Calls a function on the open page, for states that need more than a property.
            pages.whenReady(page, target => {
                if (typeof target[c.name] === "function")
                    target[c.name].apply(target, c.args || [])
            })
            break
        }
        }
        return true
    }
}
