import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "../instance/InstanceWords.js" as InstanceWords

// Home: one click back into the game, and a glance at what changed since
// last time. Top to bottom: the instance you played last, the ones before it,
// worlds and servers to go straight into, who is online, what needs a
// decision, and how much you played this week.
FocusScope {
    id: page
    // Where a controller starts on the page: Play on the hero.
    readonly property string padStart: "homePlay"

    signal navigate(string page, var args)
    signal openInstance(var instance)
    signal createRequested(string how)

    // Pages that have a backend. Friends is built separately, so nothing in
    // here may name `Friends` unless it is there; the settings and instance
    // pages decide where a click on a row goes.
    readonly property bool friendsOn: App.pages.indexOf("friends") >= 0
    readonly property bool instancePageOn: App.pages.indexOf("instance") >= 0
    readonly property bool settingsOn: App.pages.indexOf("settings") >= 0

    // What the page shows. These follow the backend; a scripted run can set
    // them to try states the mock does not reach on its own.
    property var recents: Feed.recent
    property var entries: Feed.quickPlay
    // Pack invites come from Friends. They sit after the crashes and before the
    // rest, unless the feed already lists them.
    property var attention: {
        // Nothing starts until somebody signs in, so that comes first of all.
        const block = Library.playBlock
        const signIn = block && block.word !== undefined && block.word.length > 0 ? [{ itemId: "account", kind: "account", block: block }] : []
        // Mod updates come from the updates backend, the same numbers the library and the bell show.
        const r = Updates.revision
        const waiting = Updates.waiting.filter(w => w.count > 0)
        const mods = waiting.length === 0 ? [] : [{ itemId: "updates", kind: "updates", updates: waiting.reduce((n, w) => n + w.count, 0), instances: waiting.length,
                                                    ids: waiting.map(w => w.instanceId), names: listNames(waiting.map(w => w.name)) }]
        // Portal itself went down last time: said once, before the games' own crashes, until it is looked at.
        const lastCrash = Diagnostics.lastCrash
        const portalCrash = lastCrash && lastCrash.id ? [{ itemId: "portalCrash", kind: "portalCrash", crash: lastCrash, when: lastCrash.when }] : []
        const own = signIn.concat(portalCrash, Feed.attention, mods)
        if (!friendsOn)
            return own
        const listed = own.map(i => i.itemId)
        const invites = Friends.invites.map(invite => ({ itemId: "invite-" + invite.inviteId, kind: "invite", invite: invite }))
                                        .filter(i => listed.indexOf(i.itemId) < 0)
        if (invites.length === 0)
            return own
        const at = own.findIndex(i => i.kind !== "crash" && i.kind !== "account" && i.kind !== "portalCrash")
        return at < 0 ? own.concat(invites) : own.slice(0, at).concat(invites, own.slice(at))
    }
    property var friends: friendsOn && Friends.signedIn ? Friends.online : []

    // Empty only once the instances have been read: they come in after the window opens.
    readonly property bool empty: Library.loaded && Library.count === 0
    // Or not empty at all: the drive with the instances is not connected.
    readonly property bool away: empty && Library.missingFolder.length > 0
    readonly property var heroInstance: recents.length > 0 ? recents[0] : null
    readonly property var shelfInstances: recents.slice(1)

    readonly property int gutter: 28
    readonly property real usable: Math.max(320, width - gutter * 2)
    readonly property bool twoColumns: usable >= 720
    readonly property int columnGap: 44
    // On a wide window friends and the week sit side by side next to the lists.
    readonly property bool threeColumns: usable >= 1240
    // Wider still, the lists take half the page and lay their rows two across,
    // so the room goes to more of them on one screen instead of to longer rows.
    readonly property bool wide: usable >= 1480
    readonly property int listColumns: wide ? 2 : 1
    readonly property real leftWidth: wide ? Math.round((usable - columnGap) * 0.5) : threeColumns ? Math.round((usable - columnGap * 2) * 0.44) : twoColumns ? Math.round((usable - columnGap) * 0.58) : usable
    readonly property real rightWidth: twoColumns ? usable - columnGap - leftWidth : usable
    readonly property real sideWidth: threeColumns ? Math.floor((rightWidth - columnGap) / 2) : rightWidth
    // Tall enough to lead the page, short enough that the lists below it start on the first screen.
    readonly property real heroHeight: Math.round(Math.max(320, Math.min(500, height * 0.44, usable * 0.38)))

    // Friends in a pack you have come first, then the rest who are playing,
    // then everyone who is just online.
    readonly property var friendRows: {
        const rank = f => f.presence === "playing" ? (f.instanceId && Library.byId(f.instanceId) ? 0 : 1) : 2
        const list = []
        for (let i = 0; i < friends.length; i++)
            list.push({ friend: friends[i], order: rank(friends[i]) * 10000 + i })
        list.sort((a, b) => a.order - b.order)
        return list.slice(0, 5).map(e => e.friend)
    }

    // The folded rows somebody opened ("crashes", "updatePacks"): each thing then has its own row, and its own way out.
    property var unfolded: ({})

    function unfold(kind) {
        const next = Object.assign({}, unfolded)
        next[kind] = true
        unfolded = next
    }

    // Until the instances have been read there is nothing to lead with, and nothing to say about them.
    readonly property bool waiting: heroInstance === null && (!Library.loaded || (!empty && Feed.scanned === false))

    // One row per thing. Three or more invites or crashes fold into one row.
    readonly property var attentionRows: {
        const invites = attention.filter(i => i.kind === "invite")
        const crashes = attention.filter(i => i.kind === "crash")
        const packs = attention.filter(i => i.kind === "update")
        const out = []
        for (let n = 0; n < attention.length; n++) {
            const item = attention[n]
            if (item.kind === "invite" && invites.length > 2) {
                if (item === invites[0])
                    out.push({ itemId: "invites", kind: "invites", count: invites.length, names: qsTr("From %1").arg(listNames(invites.map(i => i.invite.from))) })
            } else if (item.kind === "crash" && crashes.length > 2 && !unfolded.crashes) {
                if (item === crashes[0])
                    out.push({ itemId: "crashes", kind: "crashes", count: crashes.length, names: listNames(crashes.map(c => nameOf(c.instanceId))) })
            } else if (item.kind === "update" && packs.length > 2 && !unfolded.updatePacks) {
                if (item === packs[0])
                    out.push({ itemId: "updatePacks", kind: "updatePacks", count: packs.length, names: listNames(packs.map(p => nameOf(p.instanceId))) })
            } else {
                out.push(item)
            }
        }
        return out
    }

    // One reader per crashed instance with a row of its own, kept while its row is: the attention list is made
    // again whenever anything in it changes, and the files would be read again with every row.
    readonly property string crashKey: attentionRows.filter(i => i.kind === "crash").map(i => i.instanceId).join("|")

    // Portal's own crash, opened from its row. Once it has been looked at, the row goes; the report stays in Settings, About.
    PortalReportDialog {
        id: portalReport
        onClosed: {
            if (isCrash)
                Diagnostics.dismissCrash()
        }
    }
    Instantiator {
        id: crashReaders
        model: page.crashKey.length > 0 ? page.crashKey.split("|") : []
        delegate: QtObject {
            required property string modelData
            readonly property string instanceId: modelData
            readonly property InstanceDetail detail: InstanceDetail {
                view: "crashRow"
                instance: Library.byId(modelData)
            }
            readonly property var crash: detail.health.crash
            // Read once and then answered (a Java fetched from the row, a fix on the instance page): the row goes.
            property bool seen: false
            onCrashChanged: {
                if (crash !== null)
                    seen = true
                else if (seen)
                    Feed.dismiss("crash-" + instanceId)
            }
        }
    }

    function crashHealthOf(instanceId, count) {
        for (let i = 0; i < count; i++) {
            const reader = crashReaders.objectAt(i)
            if (reader && reader.instanceId === instanceId)
                return reader.detail.health
        }
        return null
    }

    // The keyboard moved to a row: it is brought into view and said, since the focus itself stays on the list.
    function arrive(row) {
        if (retelling)
            return
        page.reveal(row)
        const more = String(row.Accessible.description || "")
        row.Accessible.announce(row.Accessible.name + (more.length > 0 ? ". " + more : ""))
    }

    // Rows that are told again (a server answered, a friend came online) start the list afresh, on its first row.
    // The keyboard goes back to the thing it was on, so Enter never presses another one.
    property bool retelling: false
    function retell(list, rows, keyOf) {
        const held = list.activeFocus && list.currentItem ? keyOf(list.currentItem.modelData) : ""
        retelling = true
        list.model = rows
        const at = held.length > 0 ? rows.findIndex(row => keyOf(row) === held) : -1
        if (at > 0)
            list.currentIndex = at
        retelling = false
        // It is gone from the list: the keyboard is on the first row now, and that is said.
        if (held.length > 0 && at < 0 && list.currentItem)
            arrive(list.currentItem)
    }

    function nameOf(instanceId) {
        const inst = Library.byId(instanceId)
        return inst ? inst.name : ""
    }

    function listNames(names) {
        if (names.length <= 1)
            return names.length === 1 ? names[0] : ""
        if (names.length === 2)
            return qsTr("%1 and %2").arg(names[0]).arg(names[1])
        return qsTr("%1, %2 and %3 more").arg(names[0]).arg(names[1]).arg(names.length - 2)
    }

    function friendsIn(instance) {
        return instance ? friends.filter(f => f.presence === "playing" && f.instanceId === instance.instanceId) : []
    }

    function act(item, health) {
        switch (item.kind) {
        case "portalCrash":
            portalReport.openFor(item.crash.id, item.crash)
            break
        case "crash": {
            const way = health && health.crash !== null && health.crashActions.length > 0 ? health.crashActions[0] : null
            if (way !== null && way.key === "getJava" && way.value > 0) {
                // Fetched from here, with its progress on the row; the row goes when the instance uses it.
                if (InstanceWords.javaFetching(health.javaFetch))
                    health.cancelJava()
                else
                    health.getJava()
                break
            }
            if (way !== null && way.key === "note") {
                health.copyNote()
                break
            }
            Feed.dismiss(item.itemId)
            if (!instancePageOn)
                App.openLegacy("edit", item.instanceId + "|log")
            else if (way !== null)
                // The instance page takes the same step its own Overview row would, with its Undo and its dialogs.
                page.navigate("instance", { id: item.instanceId, tab: "overview", crashAction: way.key })
            else
                page.navigate("instance", { id: item.instanceId, tab: "logs" })
            break
        }
        case "crashes":
        case "updatePacks":
            page.unfold(item.kind)
            break
        case "invite":
            if (item.invite.state === "installed") {
                const made = Library.byId(item.invite.instanceId)
                Friends.dismissInvite(item.invite)
                if (made)
                    page.openInstance(made)
            } else {
                Friends.acceptInvite(item.invite)
            }
            break
        case "invites":
            page.navigate("friends", {})
            break
        case "update": {
            // Discover's update: what changes, what is kept, and the way back.
            const inst = Library.byId(item.instanceId)
            const pack = inst ? inst.pack : ({})
            if (pack.project !== undefined && String(pack.project).length > 0)
                page.navigate("discover", { projectId: pack.type === "flame" ? "cf:" + pack.project : String(pack.project), type: "modpack", projectTab: "versions", packInstanceId: item.instanceId, update: true })
            else if (inst)
                page.openInstance(inst)
            break
        }
        case "account":
            // Straight into the sign-in the Accounts section already has.
            page.navigate("settings", { section: "accounts" })
            Accounts.beginSignIn(item.block.accountId || "")
            break
        case "updates":
            // One run per instance, each in the queue and each one step in its History.
            for (const id of item.ids)
                Updates.start(id, [])
            break
        case "disk":
            if (settingsOn)
                page.navigate("settings", { section: "storage" })
            else
                App.openLegacy("reclaim")
            break
        }
    }

    // New instance: the Library's own dialog, built the first time it is asked for.
    // The other ways in go through the shell (the older dialogs or Discover).
    function create(how) {
        if (how !== "create") {
            how === "launchers" && App.pages.indexOf("onboarding") >= 0 ? Setup.begin("import") : page.createRequested(how)
        } else if (creator.item) {
            creator.item.open()
        } else {
            creator.active = true
        }
    }

    function join(friend) {
        // Into a world of their own: the notice that follows says how far it is.
        if ((friend.world || "").length > 0) {
            Friends.join(friend.userId)
            return
        }
        const inst = Library.byId(friend.instanceId)
        if (!inst)
            return
        Friends.join(friend.userId)
        App.toast("info", qsTr("Joining %1").arg(friend.name), qsTr("%1 is starting and connects to the same server.").arg(inst.name))
    }

    function showMenu(instance, anchor, x, y) {
        // The menu and what it opens are read from disk the first time one is asked for.
        menuSlot.active = true
        menuSlot.item.instance = instance
        menuSlot.item.popup(anchor, x, y)
    }

    // Brings an item into view when the keyboard lands on it. A control can
    // ask for room above itself with `revealAbove` (the week chart does, for
    // the card that opens over it).
    function reveal(item) {
        const p = item.mapToItem(flick.contentItem, 0, 0)
        const top = p.y - 20 - (item.revealAbove || 0)
        const bottom = p.y + item.height + 20
        const last = Math.max(0, flick.contentHeight - flick.height)
        let y = flick.contentY
        if (top < y)
            // Near the top of the page the hero belongs in view with it.
            y = top < 240 ? 0 : top
        else if (bottom > y + flick.height)
            y = bottom - flick.height
        y = Math.max(0, Math.min(last, y))
        if (Math.abs(y - flick.contentY) < 1)
            return
        glide.to = y
        glide.restart()
    }

    // The row a list has the keyboard on, or the list itself.
    function focusTarget(item) {
        return item.currentItem && item.currentItem.visible ? item.currentItem : item
    }

    // For a scripted run: where the page is scrolled and whether what has the
    // keyboard is on screen.
    function probe() {
        const win = page.Window.window
        const item = win ? win.activeFocusItem : null
        const out = { scrollY: Math.round(flick.contentY), maxScroll: Math.round(Math.max(0, flick.contentHeight - flick.height)) }
        if (item) {
            const target = focusTarget(item)
            const p = target.mapToItem(flick, 0, 0)
            out.focus = item.objectName || ""
            out.inView = p.y >= -1 && p.y + target.height <= flick.height + 1
        }
        return out
    }

    // The Keep playing row, so a scripted run can page it the way the arrows do.
    property Item shelf: null
    function shelfPage(direction) {
        if (shelf)
            shelf.pageBy(direction)
    }

    function scrollBy(distance) {
        glide.to = Math.max(0, Math.min(Math.max(0, flick.contentHeight - flick.height), flick.contentY + distance))
        glide.restart()
    }

    onVisibleChanged: {
        if (!visible)
            return
        Feed.refresh()
        // A crash may have had its answer on the instance's own page meanwhile.
        for (let i = 0; i < crashReaders.count; i++) {
            const reader = crashReaders.objectAt(i)
            if (reader)
                reader.detail.health.check()
        }
    }
    Component.onCompleted: if (visible) Feed.refresh()

    Keys.onPressed: event => {
        switch (event.key) {
        case Qt.Key_PageDown: scrollBy(flick.height * 0.85); break
        case Qt.Key_PageUp: scrollBy(-flick.height * 0.85); break
        case Qt.Key_Home: scrollBy(-flick.contentHeight); break
        case Qt.Key_End: scrollBy(flick.contentHeight); break
        default: return
        }
        event.accepted = true
    }

    // Whether the keyboard was inside the page the last time it moved.
    property bool focusInside: false

    Connections {
        target: page.Window.window
        function onActiveFocusItemChanged() {
            const item = page.Window.window.activeFocusItem
            let inside = false
            for (let p = item ? item.parent : null; p; p = p.parent) {
                if (p === flick.contentItem) {
                    inside = true
                    break
                }
            }
            const entered = inside && !page.focusInside
            page.focusInside = inside
            if (!inside || !page.visible || item.focusReason === Qt.MouseFocusReason)
                return
            // Coming back to the page hands the keyboard to whatever had it last. That
            // is not somebody walking there with Tab, so the page stays where it was scrolled.
            if (entered && item.focusReason !== Qt.TabFocusReason && item.focusReason !== Qt.BacktabFocusReason)
                return
            page.reveal(page.focusTarget(item))
        }
    }

    NumberAnimation {
        id: glide
        target: flick
        property: "contentY"
        duration: Theme.slow
        easing.type: Easing.BezierSpline
        easing.bezierCurve: Theme.emphasized
    }

    Loader {
        id: menuSlot
        readonly property var shownFor: item !== null && item.opened ? item.instance : null
        active: false
        source: active ? "../library/InstanceMenu.qml" : ""
    }
    Connections {
        target: menuSlot.item
        ignoreUnknownSignals: true
        function onOpenRequested(instance) {
            page.openInstance(instance)
        }
        function onPackVersionsRequested(instance) {
            page.navigate("discover", {
                projectId: InstanceWords.packProjectKey(instance.pack), type: "modpack",
                projectTab: "versions", packInstanceId: instance.instanceId
            })
        }
        function onPersonalizeRequested(instance) {
            if (personalize.item) {
                personalize.item.show(instance)
            } else {
                personalize.target = instance
                personalize.active = true
            }
        }
        function onNewGroupRequested(instance) {
            groupMaker.target = instance
            if (groupMaker.item) {
                groupMaker.item.joining = [instance]
                groupMaker.item.create()
            } else
                groupMaker.active = true
        }
    }

    // The library's own dialogs, loaded the first time the menu asks for one.
    Loader {
        id: personalize
        property var target: null
        active: false
        source: "../library/PersonalizeDialog.qml"
        onLoaded: item.show(target)
    }
    Loader {
        id: groupMaker
        property var target: null
        active: false
        source: "../library/GroupDialog.qml"
        onLoaded: {
            item.joining = target ? [target] : []
            item.create()
        }
    }
    Connections {
        target: groupMaker.item
        ignoreUnknownSignals: true
        function onCreated(name) {
            if (groupMaker.target)
                Library.setGroup(groupMaker.target, name)
            groupMaker.target = null
        }
    }
    Loader {
        id: creator
        active: false
        source: "../library/CreateInstanceDialog.qml"
        onLoaded: item.open()
    }
    Connections {
        target: creator.item
        ignoreUnknownSignals: true
        function onCreated(instance) {
            page.openInstance(instance)
            const leftOut = instance.leftOut ? instance.leftOut() : ""
            App.toast("success", qsTr("%1 is ready").arg(instance.name),
                      leftOut.length > 0 ? qsTr("Left out of the zip, to keep your PC safe: %1. Set them yourself in the instance's settings if you trust where it came from.").arg(leftOut)
                                         : instance.fetching ? qsTr("Its game files are downloading in the background. Press Play whenever you like.") : qsTr("Press Play to download the game and start."))
        }
    }

    Flickable {
        id: flick
        objectName: "homeScroll"
        anchors.fill: parent
        contentWidth: width
        contentHeight: (page.away ? awayNote.height : page.empty ? welcome.height : sections.height) + 24 + 44
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick

        // Content can get shorter under a scrolled view: a list empties, the window grows.
        function settle() {
            const last = Math.max(0, contentHeight - height)
            if (contentY > last)
                contentY = last
        }
        onContentHeightChanged: settle()
        onHeightChanged: settle()

        Connections {
            target: page
            function onEmptyChanged() {
                glide.stop()
                flick.contentY = 0
            }
        }

        SmoothWheel {
            flickable: flick
        }

        ScrollBar.vertical: ScrollBar {}

        Loader {
            id: welcome
            y: 24
            width: flick.width
            active: page.empty && !page.away
            visible: active
            focus: page.empty && !page.away
            sourceComponent: HomeWelcome {
                gutter: page.gutter
                room: flick.height
                focus: true
                onRequested: how => page.create(how)
            }
        }

        Loader {
            id: awayNote
            y: 24
            width: flick.width
            height: Math.max(360, flick.height - 24 - 44)
            active: page.away
            visible: active
            focus: page.away
            sourceComponent: InstancesAway {}
        }

        // The same shapes the shell shows while a page is built, until the library has been read.
        Loader {
            active: page.waiting
            width: flick.width
            height: flick.height
            source: active ? "../shell/PageSkeleton.qml" : ""
            onLoaded: item.page = "home"
        }

        Loader {
            id: sections
            y: 24
            width: flick.width
            active: !page.empty
            visible: active
            opacity: page.waiting ? 0 : 1
            focus: !page.empty
            sourceComponent: Column {
                spacing: 32

                HomeHero {
                    id: hero
                    objectName: "homeHero"
                    x: page.gutter
                    width: page.usable
                    height: Math.max(page.heroHeight, neededHeight)
                    visible: page.heroInstance !== null
                    focus: true
                    instance: page.heroInstance
                    // Reading quickPlay is what makes this follow a server answering.
                    targets: {
                        Feed.quickPlay
                        return page.heroInstance ? Feed.quickPlayFor(page.heroInstance.instanceId) : []
                    }
                    pending: page.heroInstance ? (Feed.pending[page.heroInstance.instanceId] || null) : null
                    friends: page.friendsIn(page.heroInstance)
                    onOpened: page.openInstance(page.heroInstance)
                    onQuickPlay: entry => Feed.play(entry)
                    onMenuRequested: (anchor, x, y) => page.showMenu(page.heroInstance, anchor, x, y)
                }

                HomeShelf {
                    objectName: "homeShelfRoot"
                    Component.onCompleted: page.shelf = this
                    width: parent.width
                    visible: page.shelfInstances.length > 0
                    gutter: page.gutter
                    instances: page.shelfInstances
                    friends: page.friends
                    menuInstance: menuSlot.shownFor
                    onOpened: instance => page.openInstance(instance)
                    onMenuRequested: (instance, anchor, x, y) => page.showMenu(instance, anchor, x, y)
                    onLibraryRequested: page.navigate("library", {})
                }

                Item {
                    x: page.gutter
                    width: page.usable
                    height: page.twoColumns ? Math.max(mainColumn.height, sideColumn.height) : mainColumn.height + sideColumn.height + (mainColumn.height > 0 ? 40 : 0)

                    Column {
                        id: mainColumn
                        width: page.leftWidth
                        spacing: 36

                        Column {
                            width: parent.width

                            HomeSection {
                                width: parent.width
                                title: qsTr("Quick play")
                                reason: qsTr("Starts the game inside a world or server")
                            }
                            // Before any world or server has been played (and once the
                            // backend has looked: it reads them off the main thread).
                            HomeEmpty {
                                objectName: "homeQuickEmpty"
                                visible: page.entries.length === 0 && Feed.scanned !== false
                                width: parent.width
                                iconName: "earth"
                                text: qsTr("Worlds and servers you play show up here, one click from the game.")
                            }
                            GridView {
                                id: quickList
                                objectName: "homeQuick"
                                x: -10
                                width: parent.width + 20
                                height: Math.ceil(count / page.listColumns) * cellHeight
                                cellWidth: Math.floor(width / page.listColumns)
                                cellHeight: 64
                                interactive: false
                                keyNavigationEnabled: true
                                activeFocusOnTab: true
                                readonly property var told: page.entries
                                onToldChanged: page.retell(quickList, told, entry => [entry.kind, entry.instanceId, entry.folder || entry.address].join("/"))
                                visible: count > 0

                                Accessible.role: Accessible.List
                                Accessible.name: qsTr("Quick play")

                                onCurrentIndexChanged: if (activeFocus && currentItem) page.arrive(currentItem)
                                // Held down is one press.
                                function play(event) {
                                    if (!event.isAutoRepeat)
                                        Feed.play(page.entries[currentIndex])
                                }
                                Keys.onReturnPressed: event => play(event)
                                Keys.onEnterPressed: event => play(event)
                                Keys.onSpacePressed: event => play(event)

                                delegate: HomeQuickRow {
                                    required property var modelData
                                    required property int index
                                    objectName: "homeQuickRow" + index
                                    width: quickList.cellWidth
                                    entry: modelData
                                    current: quickList.activeFocus && GridView.isCurrentItem
                                    onActivated: Feed.play(modelData)
                                }
                            }
                        }

                        Column {
                            width: parent.width
                            visible: page.attentionRows.length > 0

                            HomeSection {
                                width: parent.width
                                title: qsTr("Needs attention")
                                detail: String(page.attentionRows.length)
                            }
                            GridView {
                                id: attentionList
                                objectName: "homeAttention"
                                x: -10
                                width: parent.width + 20
                                height: Math.ceil(count / page.listColumns) * cellHeight
                                cellWidth: Math.floor(width / page.listColumns)
                                // How many rows hold a sentence of two lines.
                                property int tallRows: 0
                                cellHeight: tallRows > 0 ? 78 : 60
                                interactive: false
                                keyNavigationEnabled: true
                                activeFocusOnTab: true
                                readonly property var told: page.attentionRows
                                onToldChanged: page.retell(attentionList, told, item => item.itemId)

                                Accessible.role: Accessible.List
                                Accessible.name: qsTr("Needs attention")

                                // The row's own button, with what the row knows (a crash's first way out).
                                function enter(event) {
                                    if (!event.isAutoRepeat && currentItem)
                                        currentItem.press()
                                }
                                onCurrentIndexChanged: if (activeFocus && currentItem) page.arrive(currentItem)
                                Keys.onReturnPressed: event => enter(event)
                                Keys.onEnterPressed: event => enter(event)
                                Keys.onSpacePressed: event => enter(event)

                                delegate: HomeAttentionRow {
                                    required property var modelData
                                    width: attentionList.cellWidth
                                    height: attentionList.cellHeight
                                    onTallChanged: attentionList.tallRows += tall ? 1 : -1
                                    Component.onDestruction: if (tall && attentionList) attentionList.tallRows -= 1
                                    item: modelData
                                    health: modelData.kind === "crash" ? page.crashHealthOf(modelData.instanceId, crashReaders.count) : null
                                    current: attentionList.activeFocus && GridView.isCurrentItem
                                    onActed: page.act(modelData, health)
                                }
                            }
                        }

                        // Nothing waiting: one quiet line instead of an empty section.
                        Row {
                            objectName: "homeCaughtUp"
                            // Said only once everything has been looked at.
                            visible: page.attentionRows.length === 0 && Library.loaded && Feed.scanned !== false
                            height: 28
                            spacing: 10

                            Label {
                                text: page.leftWidth >= 400 ? qsTr("Nothing waiting: no updates, invites or problems.") : qsTr("Nothing waiting")
                                role: "strong"
                                color: Theme.textMuted
                                anchors.verticalCenter: parent.verticalCenter
                            }
                        }
                    }

                    Item {
                        id: sideColumn
                        x: page.twoColumns ? page.leftWidth + page.columnGap : 0
                        y: page.twoColumns ? 0 : mainColumn.height + (mainColumn.height > 0 ? 40 : 0)
                        width: page.rightWidth
                        // Without friends the week has the column to itself.
                        height: page.threeColumns ? Math.max(friendsBlock.height, weekBlock.visible ? weekBlock.height : 0)
                                                  : friendsBlock.height + (weekBlock.visible ? (page.friendsOn ? 40 : 0) + weekBlock.height : 0)

                        Loader {
                            id: friendsBlock
                            active: page.friendsOn
                            width: page.sideWidth

                            sourceComponent: Column {
                                HomeSection {
                                    width: parent.width
                                    title: qsTr("Friends online")
                                    detail: page.friends.length > 0 ? String(page.friends.length) : ""

                                    Button {
                                        objectName: "homeFriendsLink"
                                        size: "sm"
                                        variant: "ghost"
                                        text: qsTr("All friends")
                                        trailingIconName: "arrow-right"
                                        onClicked: page.navigate("friends", {})
                                        Accessible.onPressAction: clicked()
                                    }
                                }
                                ListView {
                                    id: friendList
                                    objectName: "homeFriends"
                                    x: -10
                                    width: parent.width + 20
                                    height: contentHeight
                                    visible: count > 0
                                    interactive: false
                                    keyNavigationEnabled: true
                                    activeFocusOnTab: true
                                    readonly property var told: page.friendRows
                                    onToldChanged: page.retell(friendList, told, friend => friend.userId)

                                    Accessible.role: Accessible.List
                                    Accessible.name: qsTr("Friends online")

                                    // Join when the row offers it, the friend's page otherwise.
                                    function enter(event) {
                                        if (event.isAutoRepeat || !currentItem)
                                            return
                                        const f = page.friendRows[currentIndex]
                                        if (currentItem.canJoin)
                                            page.join(f)
                                        else
                                            page.navigate("friends", { userId: f.userId })
                                    }
                                    onCurrentIndexChanged: if (activeFocus && currentItem) page.arrive(currentItem)
                                    Keys.onReturnPressed: event => enter(event)
                                    Keys.onEnterPressed: event => enter(event)
                                    Keys.onSpacePressed: event => enter(event)
                                    // A row with Join still opens the friend's page, as a click on the row does.
                                    Keys.onPressed: event => {
                                        if (event.key === Qt.Key_Menu && currentIndex >= 0) {
                                            page.navigate("friends", { userId: page.friendRows[currentIndex].userId })
                                            event.accepted = true
                                        }
                                    }

                                    delegate: HomeFriendRow {
                                        required property var modelData
                                        required property int index
                                        objectName: "homeFriendRow" + index
                                        width: friendList.width
                                        friend: modelData
                                        current: friendList.activeFocus && ListView.isCurrentItem
                                        onActivated: page.navigate("friends", { userId: modelData.userId })
                                        onJoinRequested: page.join(modelData)
                                    }
                                }
                                Label {
                                    visible: page.friends.length > page.friendRows.length
                                    topPadding: 6
                                    text: qsTr("and %1 more online").arg(page.friends.length - page.friendRows.length)
                                    role: "small"
                                    color: Theme.textDim
                                }
                                HomeEmpty {
                                    objectName: "homeFriendsEmpty"
                                    visible: page.friends.length === 0
                                    width: parent.width
                                    // The same state, and the same way out, as the Friends page.
                                    readonly property bool portal: Together.available && Friends.source !== "modrinth"
                                    readonly property string step: !portal || Friends.signedIn ? ""
                                                                 : Together.state === "noAccount" ? "noAccount"
                                                                 : Together.state === "failed" && Together.accountStale ? "stale"
                                                                 : Together.state === "failed" && Together.downForAll.length > 0 ? "down"
                                                                 : Together.state === "failed" ? "failed"
                                                                 : Together.state === "connecting" ? "connecting"
                                                                 : "off"
                                    iconName: Friends.signedIn || step === "connecting" ? "users" : step === "noAccount" ? "user-plus" : step === "off" ? "power" : step === "down" ? "activity" : "log-in"
                                    text: Friends.signedIn ? qsTr("Nobody is online right now. Friends who start playing show up here.")
                                        : step === "noAccount" ? qsTr("Add your Minecraft account to see who is online.")
                                        : step === "stale" ? qsTr("Sign in to Minecraft again and your friends come back.")
                                        : step === "down" ? (Together.downForAll === "portal" ? qsTr("Portal's friends are down for everyone right now. They come back by themselves.")
                                                                                              : qsTr("Minecraft's sign-in is down for everyone right now, so friends are not shown."))
                                        : step === "failed" ? qsTr("Portal could not sign you in, so friends are not shown.")
                                        : step === "connecting" ? qsTr("Signing in to Portal.")
                                        : step === "off" ? (Together.introduced ? qsTr("Your Portal account is switched off. Switch it on to see who is online.")
                                                                               : qsTr("See who is online and join their worlds, with your Minecraft account."))
                                        : qsTr("Sign in to Modrinth to see who is online and what they are playing.")
                                    actionText: Friends.signedIn || step === "connecting" ? ""
                                              : step === "noAccount" ? qsTr("Add an account")
                                              : step === "stale" ? qsTr("Sign in again")
                                              : step === "down" ? qsTr("See status")
                                              : step === "failed" ? qsTr("Try again")
                                              : step === "off" ? (Together.introduced ? qsTr("Switch on") : qsTr("Take a look"))
                                              : qsTr("Open Friends")
                                    onAction: {
                                        if (step === "noAccount")
                                            page.navigate("settings", { section: "accounts" })
                                        else if (step === "stale")
                                            page.navigate("signInAgain", {})
                                        else if (step === "down")
                                            App.openExternal("https://portallauncher.com/status")
                                        else if (step === "failed")
                                            Together.retry()
                                        else if (step === "off" && Together.introduced)
                                            Together.enabled = true
                                        else
                                            page.navigate("friends", {})
                                    }
                                }
                            }
                        }

                        HomeWeek {
                            id: weekBlock
                            x: page.threeColumns && page.friendsOn ? page.sideWidth + page.columnGap : 0
                            y: page.threeColumns || !page.friendsOn ? 0 : friendsBlock.height + 40
                            width: page.friendsOn ? page.sideWidth : page.rightWidth
                            // With nothing played yet the chart shows its own empty state.
                            days: Feed.week
                            total: Feed.weekTotal
                            previous: Feed.lastWeekTotal
                            favorite: Feed.weekTop
                            onOpened: instance => page.openInstance(instance)
                            statsAvailable: App.pages.indexOf("stats") >= 0
                            onStatsRequested: page.navigate("stats", {})
                        }
                    }
                }
            }
        }
    }
}
