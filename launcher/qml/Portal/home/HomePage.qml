import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "../friends"
import "../friends/WorldWords.js" as WorldWords
import "../discover/store"
import "../instance/InstanceWords.js" as InstanceWords
import "Winter.js" as Winter

// Home: one click back into the game, and a glance at what changed since
// last time. The instance you played last leads. Beside it is what else can put
// you in a game: worlds and servers to go straight into, and friends to join.
// Under them what needs a decision, then the packs before it, or some to try
// while there are few. A part with nothing to say is left out.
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
    // Worlds friends keep going together stand among your own, by when somebody last played them; one a friend is in now
    // comes first. The order holds still while the pointer is on it.
    property var entries: inOrder(withShared(Feed.quickPlay), held.order)
    // Inside an object, so that the pointer coming and going does not draw the rows anew.
    readonly property var held: ({ order: null })
    function inOrder(list, order) {
        if (order === null)
            return list
        const at = e => order.indexOf(e.entryId) < 0 ? order.length : order.indexOf(e.entryId)
        return list.slice().sort((a, b) => at(a) - at(b))
    }
    function withShared(own) {
        if (!SharedWorlds.available && SharedWorlds.ids.length === 0 || SharedWorlds.revision < 0)
            return own
        const shared = []
        for (const id of SharedWorlds.ids) {
            const w = SharedWorlds.world(id)
            // Without an instance here there is nothing to start, and an offer is answered on the Friends page.
            if (w.id === undefined || w.state === "offered" || w.state === "over" || !w.instanceId || Library.byId(w.instanceId) === null)
                continue
            shared.push({ entryId: "shared:" + id, kind: "shared", instanceId: w.instanceId, name: w.name, folder: w.folder, icon: String(w.picture),
                          gameMode: "", keptFirst: false, lastPlayed: w.state === "played" ? 8.64e15 : w.lastAt, shared: w })
        }
        if (shared.length === 0)
            return own
        const rest = own.filter(e => !shared.some(s => s.folder.length > 0 && s.folder === e.folder && s.instanceId === e.instanceId))
        const kept = rest.filter(e => e.keptFirst === true)
        return kept.concat(rest.filter(e => e.keptFirst !== true).concat(shared).sort((a, b) => b.lastPlayed - a.lastPlayed))
    }
    // The shared world an entry of your own is while somebody here has it open: it goes the way of the shared one.
    function sharedOf(entry) {
        if (entry.kind === "server" || !entry.folder)
            return null
        for (const id of SharedWorlds.ids) {
            const w = SharedWorlds.world(id)
            if (w.id !== undefined && w.state !== "over" && w.state !== "offered" && w.instanceId === entry.instanceId && w.folder === entry.folder)
                return w
        }
        return null
    }
    // Once a shared world has been played, its folder is taken out of the instance again.
    property string sharedPlaces: ""
    Connections {
        target: SharedWorlds
        function onChanged() {
            const now = []
            for (const id of SharedWorlds.ids) {
                const w = SharedWorlds.world(id)
                if (w.id !== undefined && w.instanceId)
                    now.push([w.instanceId, id, w.folder, w.state].join("\n"))
            }
            const key = now.join("\n\n")
            if (key === page.sharedPlaces)
                return
            page.sharedPlaces = key
            new Set(now.map(p => p.split("\n")[0])).forEach(id => Feed.worldsMoved(id))
        }
    }
    function playEntry(entry) {
        const mine = entry.shared ? null : sharedOf(entry)
        if (mine !== null)
            entry = { shared: mine }
        if (!entry.shared) {
            Feed.play(entry)
            return
        }
        // As it is now, not as it was when the row was drawn.
        const now = SharedWorlds.world(entry.shared.id)
        const next = now.id !== undefined ? WorldWords.action(now, Date.now()) : null
        if (next !== null && (next.key === "play" || next.key === "join"))
            ShareFlow.actOnWorld(now.id, next.key)
        else
            ShareFlow.showWorld(entry.shared.id)
    }
    // Pack invites come from Friends. They sit after the crashes and before the
    // rest, unless the feed already lists them.
    property var attention: {
        // Nothing starts until somebody signs in, so that comes first of all.
        const block = Library.playBlock
        const signIn = block && block.word !== undefined && block.word.length > 0 ? [{ itemId: "account", kind: "account", block: block }] : []
        // Portal itself went down last time: said once, before the games' own crashes, until it is looked at.
        const lastCrash = Diagnostics.lastCrash
        const portalCrash = lastCrash && lastCrash.id ? [{ itemId: "portalCrash", kind: "portalCrash", crash: lastCrash, when: lastCrash.when }] : []
        // The bell has the updates, and the drive while there is still some room on it.
        const own = signIn.concat(portalCrash, Feed.attention.filter(i => i.kind === "crash" || i.kind === "disk" && i.freeBytes < 2e9))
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
    // While something from the Discover row is being put in, the row stays as it was: a new pack in the library
    // would push away what was just pressed. It is let go of when Home is left.
    property var heldIds: null
    property string heldHero: ""
    readonly property var heroInstance: recents.length === 0 ? null : heldHero.length > 0 && Library.byId(heldHero) || recents[0]
    // Without the packs whose worlds stand as pictures in Quick play already.
    readonly property var pictured: quickEntries.slice(0, worldCards).map(e => e.instanceId)
    readonly property var shelfInstances: recents.filter(i => i !== heroInstance && (heldIds === null ? pictured.indexOf(i.instanceId) < 0 : heldIds.indexOf(i.instanceId) >= 0))
    // What the height of the hero goes by. It is known from the start, so Play stands still while worlds are read.
    readonly property bool fewPacks: recents.length <= 3

    readonly property int gutter: 28
    readonly property int gap: 16
    readonly property real usable: Math.max(320, width - gutter * 2)
    // Friends and the week stand beside the hero, or side by side under it, or one under the other.
    readonly property bool beside: usable >= 1100
    readonly property bool paired: !beside && usable >= 620
    readonly property real sideWidth: beside ? Math.round(Math.max(340, Math.min(400, usable * 0.28))) : paired && friendsOn ? Math.floor((usable - gap) / 2) : usable
    readonly property real heroWidth: beside ? usable - gap - sideWidth : usable
    // A panel with its heading and three rows.
    readonly property int rowHeight: 46
    readonly property int panelHeight: 58 + rowHeight * 3
    // What stands under the hero: a heading, a row of pictures with their words, and the room around them.
    // What needs a decision is left out: it can come at any moment, and Play must not move from under the pointer.
    // It goes by the width of the page alone: what is read later (worlds, which packs are left for the row) changes nothing.
    // With a few packs that can be your own screenshots, which are larger; nobody knows yet, so there is room for them.
    readonly property real rowUnder: 32 + 42 + Math.round((fewPacks && beside ? Math.max(shotWidth, placeWidth) : placeWidth) * 9 / 16) + 56 + (fewPacks ? 18 : 0) + 36
    // Beside the panels the hero has what that row leaves of the window; alone it is held lower, so they still show under it.
    readonly property real heroHeight: Math.round(beside ? Math.max(panelHeight * 2 + gap, Math.min(680, height - 24 - rowUnder)) : Math.max(280, Math.min(460, height * 0.41)))

    // A pack without a cover of its own shows its newest screenshot. When that one was taken in a menu, the banner
    // takes the best one from the game instead.
    readonly property var poster: {
        if (heroInstance === null || !shotsKnown || heroInstance.coverChosen)
            return null
        const all = taken.screenshots.all
        const stars = taken.screenshots.favorites
        const cover = decodeURIComponent(String(heroInstance.cover))
        const now = all.find(s => cover.indexOf(s.name) >= 0)
        if (!now || now.placeKey.length > 0 || stars[now.shotId] === true)
            return null
        return all.find(s => stars[s.shotId] === true) || all.find(s => s.placeKey.length > 0) || null
    }

    // Whether the banner of the pack that leads shows this picture already.
    function isCover(shot) {
        if (poster !== null)
            return shot.shotId === poster.shotId
        const cover = decodeURIComponent(String(heroInstance.cover))
        return cover.indexOf(shot.name) >= 0 || cover.indexOf(shot.shotId) >= 0 || taken.screenshots.samePicture(shot.file, heroInstance.cover)
    }

    // Any picture from there, the cover too: small, it is only for knowing the place again.
    function viewOf(entry) {
        const shots = taken.screenshots
        const there = shots.all.filter(s => s.placeKey === shots.worldKey(entry.folder))
        const found = there.find(s => shots.favorites[s.shotId] === true) || there[0]
        return found ? found.thumbnail : ""
    }
    // Pictures from the last visit, for a day and until the screenshots have been opened.
    property var visit: {
        visits
        return heroInstance ? Feed.lastVisit(heroInstance.instanceId) : ({})
    }
    readonly property int newShots: !shotsKnown || !(visit.end > Date.now() - 86400000) || Feed.shotsSeen >= visit.end ? 0
        : taken.screenshots.all.filter(s => s.taken >= visit.start && s.taken <= visit.end + 5000).length

    // The best picture from a world or server of the pack that leads. Only one whose place is certain counts.
    function glimpseOf(entry) {
        if (!entry || heroInstance === null || !shotsKnown)
            return ""
        const shots = taken.screenshots
        const key = entry.kind === "server" ? shots.serverKey(entry.address) : shots.worldKey(entry.folder)
        const there = shots.all.filter(s => s.placeKey === key)
        const found = there.find(s => shots.favorites[s.shotId] === true && !isCover(s)) || there.find(s => !isCover(s))
        return found ? found.file : ""
    }

    // Where a picture was taken. A server goes by the name the player gave it. Nothing when they are all from one
    // place: the same name under every picture says nothing.
    readonly property bool onePlace: bestShots.every(s => s.placeKey === bestShots[0].placeKey)
    function placeOf(shot) {
        if (!shot || onePlace)
            return ""
        const server = entries.find(e => e.kind === "server" && taken.screenshots.serverKey(e.address) === shot.placeKey)
        // What the game calls one that nobody named says nothing.
        const name = server ? server.name.trim() : ""
        return name.length > 0 && name !== "Minecraft Server" ? name : shot.world
    }

    // The world or server the hero already offers beside Play. Quick play is the ones it does not.
    property string heroOffers: ""
    // Worlds shared with friends never take both pictures while there is one of your own.
    readonly property var quickEntries: {
        const list = entries.filter(e => e.entryId !== heroOffers)
        const own = list.findIndex(e => !e.shared)
        if (own > 1)
            list.splice(1, 0, list.splice(own, 1)[0])
        return list
    }

    // Few enough packs that a row of them would be nearly empty: Discover fills the places left.
    readonly property bool smallLibrary: !waiting && heroInstance !== null && shelfInstances.length < 3
    readonly property int places: Math.max(2, Math.min(6, Math.floor((usable + gap) / (232 + gap))))
    readonly property real placeWidth: Math.floor((usable - (places - 1) * gap) / places)
    readonly property real placeStep: placeWidth + (usable - places * placeWidth) / (places - 1)

    readonly property InstanceDetail taken: InstanceDetail {
        view: "newestShot"
        instance: page.heroInstance
    }
    readonly property bool shotsKnown: heroInstance === null || (taken.ready.screenshots === true && !taken.screenshots.loading)
    // Pictures from the pack that leads, without its cover: the ones the player starred, then the ones taken in a world
    // or on a server, newest first. One from nowhere is often a menu, so it counts only when there are no others.
    readonly property var bestShots: {
        if (heroInstance === null || !shotsKnown)
            return []
        const all = taken.screenshots.all
        const stars = taken.screenshots.favorites
        const starred = all.filter(s => stars[s.shotId] === true)
        const placed = all.filter(s => stars[s.shotId] !== true && s.placeKey.length > 0)
        const good = starred.concat(placed)
        const out = []
        // Whether one is the cover can mean a look at the file, so no more are asked about than are shown.
        for (const s of good.length > 0 ? good : all) {
            if (!isCover(s))
                out.push(s)
            if (out.length === 8)
                break
        }
        return out
    }
    // How many of them stand beside the hero; the rest are for the row under it. Four are one and a full row.
    readonly property int sideShots: quickEntries.length > 1 ? 0 : quickEntries.length === 1 || bestShots.length === 4 ? Math.min(1, bestShots.length) : Math.min(2, bestShots.length)
    readonly property var rowShots: bestShots.slice(sideShots)
    readonly property real shotWidth: Math.floor((heroWidth - 2 * gap) / 3)
    // One pack and pictures of your own: they come first, and packs to try are a short list beside them.
    readonly property bool ownFirst: smallLibrary && beside && shelfInstances.length === 0 && rowShots.length >= 3

    // Worlds and servers shown as pictures; the rest are lines under them.
    readonly property int cardHeight: heroHeight >= 540 ? 148 : 116
    // Under the hero with nobody online they have the whole width, side by side.
    readonly property bool spread: paired && (friendsQuiet || !friendsOn) && quickEntries.length > 1
    readonly property int worldCards: Math.min(quickEntries.length, spread || beside && heroHeight >= 418 ? 2 : 1)
    function cardsRoom(count) {
        return count > 0 ? count * (cardHeight + 8) - 8 : 0
    }

    // Nobody online says little, so it takes one line. Not signed in has something to do, and keeps its place.
    readonly property bool friendsQuiet: friendsOn && Friends.signedIn && friends.length === 0
    // One bar says nothing.
    readonly property bool weekWorth: Feed.week.filter(d => d.seconds >= 60).length >= 3

    property int visits: 0
    Connections {
        target: Feed
        function onVisitsChanged() { page.visits++ }
    }

    // Friends in a pack you have come first, then the rest who are playing,
    // then everyone who is just online.
    readonly property var friendRows: {
        const rank = f => f.presence === "playing" ? (f.instanceId && Library.byId(f.instanceId) ? 0 : 1) : 2
        const list = []
        for (let i = 0; i < friends.length; i++)
            list.push({ friend: friends[i], order: rank(friends[i]) * 10000 + i })
        list.sort((a, b) => a.order - b.order)
        return list.map(e => e.friend)
    }

    // The folded rows somebody opened ("crashes"): each thing then has its own row, and its own way out.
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
        const out = []
        for (let n = 0; n < attention.length; n++) {
            const item = attention[n]
            if (item.kind === "invite" && invites.length > 2) {
                if (item === invites[0])
                    out.push({ itemId: "invites", kind: "invites", count: invites.length, names: qsTr("From %1").arg(listNames(invites.map(i => i.invite.from))) })
            } else if (item.kind === "crash" && crashes.length > 2 && !unfolded.crashes) {
                if (item === crashes[0])
                    out.push({ itemId: "crashes", kind: "crashes", count: crashes.length, names: listNames(crashes.map(c => nameOf(c.instanceId))) })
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
        page.reveal(row)
        const more = String(row.Accessible.description || "")
        row.Accessible.announce(row.Accessible.name + (more.length > 0 ? ". " + more : ""))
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
        case "account":
            // Straight into the sign-in the Accounts section already has.
            page.navigate("settings", { section: "accounts" })
            Accounts.beginSignIn(item.block.accountId || "")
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

    // A pack from the Discover row, put in as its own page would: straight away, or there when it needs an answer.
    function installPick(hit) {
        const job = Discover.jobFor(hit.id, "")
        const made = Discover.status(hit.id, "")
        if (made.state === "installed")
            page.openInstance(Library.byId(made.instanceId))
        else if (made.state === "update" || (job && job.phase === "blocked"))
            page.navigate("discover", { projectId: hit.id, type: "modpack" })
        else {
            heldHero = heroInstance.instanceId
            heldIds = shelfInstances.map(i => i.instanceId)
            Discover.install(hit.id, "", "")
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

    // For a world or a server in Quick play.
    function showWorldMenu(entry, anchor, x, y) {
        worldMenu.entry = entry
        worldMenu.popup(anchor, x, y)
    }
    LazyMenu {
        id: worldMenu
        property var entry: null
        readonly property var pack: entry ? Library.byId(entry.instanceId) : null
        prebuild: false
        menu: Menu {
            MenuItem {
                text: !worldMenu.entry ? "" : worldMenu.entry.kind === "server" ? qsTr("Join") : qsTr("Play")
                iconName: "play"
                visible: worldMenu.entry !== null && worldMenu.entry.kind !== "shared"
                onTriggered: page.playEntry(worldMenu.entry)
            }
            MenuItem {
                text: worldMenu.entry && worldMenu.entry.keptFirst === true ? qsTr("Stop keeping it first") : qsTr("Always show it first")
                iconName: worldMenu.entry && worldMenu.entry.keptFirst === true ? "pin-off" : "pin"
                visible: worldMenu.entry !== null && worldMenu.entry.kind !== "shared"
                onTriggered: {
                    page.held.order = null
                    Feed.keepFirst(worldMenu.entry.entryId, worldMenu.entry.keptFirst !== true)
                }
            }
            MenuItem {
                text: qsTr("About this world")
                iconName: "users"
                visible: worldMenu.entry !== null && worldMenu.entry.kind === "shared"
                onTriggered: ShareFlow.showWorld(worldMenu.entry.shared.id)
            }
            MenuItem {
                text: worldMenu.pack ? qsTr("Open %1").arg(worldMenu.pack.name) : ""
                iconName: "package"
                visible: worldMenu.pack !== null
                onTriggered: page.openInstance(worldMenu.pack)
            }
        }
    }

    // Brings an item into view when the keyboard lands on it. A control can
    // ask for room above itself with `revealAbove` (the week chart does, for
    // the card that opens over it).
    function reveal(item) {
        const p = item.mapToItem(flick.contentItem, 0, 0)
        const top = p.y - 20 - (item.revealAbove || 0)
        const bottom = p.y + item.height + (snowing ? 60 : 20)    // above the snow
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
        const out = { snow: snowFront.item ? snowFront.item.probe() : null, scrollY: Math.round(flick.contentY), maxScroll: Math.round(Math.max(0, flick.contentHeight - flick.height)) }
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
    property Item picksRow: null
    // The first of the packs to try stands beside the hero, so their row starts with the second.
    property bool pickLeads: false
    function shelfPage(direction) {
        if (shelf)
            shelf.pageBy(direction)
    }

    function scrollBy(distance) {
        glide.to = Math.max(0, Math.min(Math.max(0, flick.contentHeight - flick.height), flick.contentY + distance))
        glide.restart()
    }

    onVisibleChanged: {
        if (!visible) {
            heldIds = null
            heldHero = ""
            return
        }
        Feed.refresh()
        if (picksRow)
            picksRow.load()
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

    // In winter it snows. Most of it falls behind what is on the page, so it is never in the way of the words.
    // Scripted runs set `watched`, as their window is never the active one, and let it snow for a while (`snowed`).
    property bool watched: Window.active
    function snowed(seconds) {
        snowFront.item.pass(seconds)
    }
    // Looked at again whenever Portal is, so a launcher left open does not snow on after January 15.
    property bool winter: Winter.now()
    onWatchedChanged: winter = Winter.now()
    readonly property bool snowing: Settings.snow && !Theme.reduceMotion && winter
    Loader {
        id: snowBehind
        anchors.fill: parent
        active: snowFront.item !== null
        sourceComponent: SnowField {
            of: snowFront.item
        }
    }

    Flickable {
        id: flick
        objectName: "homeScroll"
        anchors.fill: parent
        contentWidth: width
        contentHeight: (page.empty ? welcome.height : sections.height) + 24 + 44 + (page.snowing ? 40 : 0)    // the last row can be brought up over the snow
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
            active: page.empty
            visible: active
            focus: page.empty
            sourceComponent: HomeWelcome {
                gutter: page.gutter
                room: flick.height
                focus: true
                onRequested: how => page.create(how)
            }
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

                // The hero, the two panels and what waits belong together, so they stand closer.
                Column {
                    x: page.gutter
                    width: page.usable
                    spacing: page.gap

                    Item {
                        id: top
                        width: parent.width
                        height: page.beside ? hero.height : hero.height + page.gap + panels.height

                        HomeHero {
                            id: hero
                            objectName: "homeHero"
                            width: page.heroWidth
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
                            glimpse: page.glimpseOf(chipTarget)
                            visit: page.visit
                            poster: page.poster !== null ? page.poster.file : ""
                            onOpened: page.openInstance(page.heroInstance)
                            onQuickPlay: entry => page.playEntry(entry)
                            chipView: {
                                if (!chipTarget || chipTarget.kind === "server" || !page.shotsKnown)
                                    return ""
                                const own = String(page.taken.screenshots.worldPictures[chipTarget.folder] || "")
                                return own.length > 0 ? own : page.viewOf(chipTarget)
                            }
                            newShots: page.newShots
                            onShotsRequested: {
                                Feed.shotsSeen = Date.now()
                                page.navigate("instance", { id: page.heroInstance.instanceId, tab: "screenshots" })
                            }
                            onMenuRequested: (anchor, x, y) => page.showMenu(page.heroInstance, anchor, x, y)

                            Binding {
                                target: page
                                property: "heroOffers"
                                value: hero.offered
                            }
                        }

                        Item {
                            id: panels
                            // Tab goes through the banner first, then what stands beside it, then the rows below, each as a whole.
                            readonly property bool keysAfterPage: true
                            readonly property int keysAfterPageOrder: 1
                            // Worlds and servers first and friends at the foot: a friend coming online then never moves a
                            // world from under the pointer. Friends take what their rows or their one line need, and what is
                            // left goes to pictures from your own game, or to the worlds when it is too little for that.
                            readonly property int worlds: page.quickEntries.length
                            readonly property int cards: page.worldCards
                            readonly property real cardsNeed: 58 + page.cardsRoom(cards)
                            readonly property real worldsNeed: worlds > 0 ? cardsNeed + (worlds > cards ? 6 + (worlds - cards) * page.rowHeight : 0) : 0
                            readonly property int friendsShown: {
                                const rows = page.beside ? Math.floor((hero.height - (worlds > 0 ? cardsNeed + page.gap : 0) - 58) / page.rowHeight) : 3
                                return Math.min(page.friends.length, 5, Math.max(1, rows))
                            }
                            readonly property real friendsHeight: !page.friendsOn ? 0
                                : page.friendsQuiet ? 40
                                : !page.beside ? page.panelHeight
                                : page.friends.length > 0 ? 58 + friendsShown * page.rowHeight : friendsPanel.item ? friendsPanel.item.emptyHeight : 116
                            // Two places when they do not stand beside the hero: the worlds or what fills in for them, and friends.
                            readonly property bool friendsBoxed: page.friendsOn && !page.friendsQuiet
                            readonly property real room: page.beside ? hero.height - (page.friendsOn ? friendsHeight + page.gap : 0) : page.panelHeight
                            readonly property bool filled: filler.kind.length > 0 && (worlds === 0 || (page.beside ? room - worldsNeed - page.gap >= 150 : page.paired && !page.spread && !friendsBoxed))
                            readonly property real worldsHeight: worlds === 0 ? 0 : page.beside && filled ? worldsNeed : room
                            readonly property real friendsX: !page.beside && page.paired && friendsBoxed && (worlds > 0 || filled) ? page.sideWidth + page.gap : 0
                            readonly property real friendsY: page.beside ? hero.height - friendsHeight
                                : page.friendsQuiet ? (worlds > 0 || filled ? page.panelHeight + page.gap : 0)
                                : page.paired || worlds === 0 && !filled ? 0 : page.panelHeight + page.gap
                            readonly property real fillX: !page.beside && worlds > 0 ? page.sideWidth + page.gap : 0
                            readonly property real fillY: page.beside && worlds > 0 ? worldsHeight + page.gap : 0

                            x: page.beside ? page.heroWidth + page.gap : 0
                            y: page.beside ? 0 : hero.height + page.gap
                            width: page.beside ? page.sideWidth : page.usable
                            height: page.beside ? hero.height
                                : page.friendsQuiet ? friendsY + friendsHeight
                                : page.paired || !friendsBoxed || worlds === 0 && !filled ? page.panelHeight : page.panelHeight * 2 + page.gap

                            // Worlds and servers to go straight into, without the one the hero has.
                            HomePanel {
                                id: worldsBox
                                visible: panels.worlds > 0
                                width: page.spread ? panels.width : page.sideWidth
                                height: panels.worldsHeight

                                HoverHandler {
                                    onHoveredChanged: page.held.order = hovered ? page.entries.map(e => e.entryId) : null
                                }
                                SectionHeading {
                                    minor: true
                                    width: parent.width
                                    title: qsTr("Quick play")
                                }
                                // The first ones as pictures, and under them as many lines as there is room for.
                                ListView {
                                    id: worldList
                                    objectName: "homeWorlds"
                                    readonly property var rows: page.quickEntries.slice(0, panels.cards)
                                    // What the lines leave, up to the shape of the pictures themselves.
                                    readonly property real each: Math.floor(Math.min(width * 9 / 16, (worldsBox.height - 58 - (count - 1) * 8 - (quickList.count > 0 ? 6 + quickList.count * page.rowHeight : 0)) / Math.max(1, count)))
                                    y: 34
                                    width: parent.width
                                    height: page.spread ? worldsBox.height - 66 : contentHeight
                                    orientation: page.spread ? ListView.Horizontal : ListView.Vertical
                                    spacing: page.spread ? 12 : 8
                                    interactive: false
                                    keyNavigationEnabled: true
                                    activeFocusOnTab: true
                                    // A number and not the rows, so that a server answering changes a row and does not draw them all anew.
                                    model: rows.length

                                    Accessible.role: Accessible.List
                                    Accessible.name: qsTr("Quick play")
                                    Accessible.description: qsTr("Starts the game inside a world or server")

                                    onCurrentIndexChanged: if (activeFocus && currentItem) page.arrive(currentItem)
                                    // Held down is one press.
                                    function play(event) {
                                        if (!event.isAutoRepeat && currentIndex >= 0)
                                            page.playEntry(rows[currentIndex])
                                    }
                                    Keys.onReturnPressed: event => play(event)
                                    Keys.onEnterPressed: event => play(event)
                                    Keys.onSpacePressed: event => play(event)
                                    Keys.onMenuPressed: if (currentItem) page.showWorldMenu(currentItem.entry, currentItem, 24, 24)

                                    delegate: HomeWorldCard {
                                        id: worldCard
                                        required property int index
                                        readonly property var modelData: worldList.rows[index] || null
                                        objectName: "homeWorldCard" + index
                                        width: page.spread ? (worldList.width - worldList.spacing) / 2 : worldList.width
                                        height: page.spread ? worldList.height : worldList.each
                                        entry: modelData
                                        known: page.heroInstance !== null && modelData !== null && modelData.instanceId === page.heroInstance.instanceId ? page.taken : null
                                        current: worldList.activeFocus && ListView.isCurrentItem
                                        onActivated: page.playEntry(modelData)

                                        TapHandler {
                                            acceptedButtons: Qt.RightButton
                                            onTapped: eventPoint => page.showWorldMenu(worldCard.modelData, worldCard, eventPoint.position.x, eventPoint.position.y)
                                        }
                                    }
                                }
                                ListView {
                                    id: quickList
                                    objectName: "homeQuick"
                                    readonly property real room: worldsBox.height - panels.cardsNeed - 6
                                    readonly property var rows: page.quickEntries.slice(panels.cards, panels.cards + Math.max(0, Math.floor(room / page.rowHeight)))
                                    x: -10
                                    y: worldList.y + worldList.height + 6
                                    width: parent.width + 20
                                    height: contentHeight
                                    visible: count > 0
                                    interactive: false
                                    keyNavigationEnabled: true
                                    activeFocusOnTab: true
                                    // A number and not the rows, so that a server answering changes a row and does not draw them all anew.
                                    model: rows.length

                                    Accessible.role: Accessible.List
                                    Accessible.name: qsTr("Quick play")
                                    Accessible.description: qsTr("Starts the game inside a world or server")

                                    onCurrentIndexChanged: if (activeFocus && currentItem) page.arrive(currentItem)
                                    // Held down is one press.
                                    function play(event) {
                                        if (!event.isAutoRepeat && currentIndex >= 0)
                                            page.playEntry(rows[currentIndex])
                                    }
                                    Keys.onReturnPressed: event => play(event)
                                    Keys.onEnterPressed: event => play(event)
                                    Keys.onSpacePressed: event => play(event)

                                    Keys.onMenuPressed: if (currentItem) page.showWorldMenu(currentItem.entry, currentItem, 24, 24)

                                    delegate: HomeQuickRow {
                                        id: worldRow
                                        required property int index
                                        readonly property var modelData: quickList.rows[index] || null
                                        objectName: "homeQuickRow" + index

                                        TapHandler {
                                            acceptedButtons: Qt.RightButton
                                            onTapped: eventPoint => page.showWorldMenu(worldRow.modelData, worldRow, eventPoint.position.x, eventPoint.position.y)
                                        }
                                        width: quickList.width
                                        entry: modelData
                                        current: quickList.activeFocus && ListView.isCurrentItem
                                        onActivated: page.playEntry(modelData)
                                    }
                                }
                            }

                            Loader {
                                id: friendsPanel
                                active: page.friendsOn
                                x: panels.friendsX
                                y: panels.friendsY
                                width: page.friendsQuiet ? panels.width : page.sideWidth
                                height: panels.friendsHeight

                                sourceComponent: HomePanel {
                                    id: friendsBox
                                    color: page.friendsQuiet ? "transparent" : Theme.surface
                                    border.width: page.friendsQuiet ? 0 : 1
                                    // The heading, the sentence with its button, and the room around them.
                                    readonly property real emptyHeight: pad * 2 + 28 + nobody.implicitHeight

                                    SectionHeading {
                                        id: friendsHeading
                                        minor: true
                                        visible: !page.friendsQuiet
                                        width: parent.width
                                        title: qsTr("Friends online")
                                        count: page.friends.length > 0 ? page.friends.length : -1

                                        Button {
                                            objectName: "homeFriendsLink"
                                            size: "sm"
                                            variant: "ghost"
                                            text: qsTr("All friends")
                                            trailingIconName: "arrow-right"
                                            onClicked: page.navigate("friends", {})
                                            Keys.onReturnPressed: clicked()
                                            Keys.onEnterPressed: clicked()
                                            Accessible.onPressAction: clicked()
                                        }
                                    }
                                    // Nobody online: one line, level with the foot of the hero.
                                    Item {
                                        visible: page.friendsQuiet
                                        y: -friendsBox.pad
                                        width: parent.width
                                        height: friendsBox.height

                                        Icon {
                                            id: friendsMark
                                            anchors.verticalCenter: parent.verticalCenter
                                            name: "users"
                                            size: 16
                                            color: Theme.textDim
                                        }
                                        Label {
                                            anchors.left: friendsMark.right
                                            anchors.leftMargin: 10
                                            anchors.right: friendsWay.left
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: qsTr("No friends online")
                                            color: Theme.textMuted
                                        }
                                        Button {
                                            id: friendsWay
                                            objectName: "homeFriendsWay"
                                            anchors.right: parent.right
                                            anchors.rightMargin: -rightPadding
                                            anchors.verticalCenter: parent.verticalCenter
                                            size: "sm"
                                            variant: "ghost"
                                            text: qsTr("All friends")
                                            trailingIconName: "arrow-right"
                                            onClicked: page.navigate("friends", {})
                                            Keys.onReturnPressed: clicked()
                                            Keys.onEnterPressed: clicked()
                                            Accessible.onPressAction: clicked()
                                        }
                                    }
                                    ListView {
                                        id: friendList
                                        objectName: "homeFriends"
                                        readonly property var rows: page.friendRows.slice(0, panels.friendsShown)
                                        x: -10
                                        y: 34
                                        width: parent.width + 20
                                        height: contentHeight
                                        visible: count > 0
                                        interactive: false
                                        keyNavigationEnabled: true
                                        activeFocusOnTab: true
                                        model: rows

                                        Accessible.role: Accessible.List
                                        Accessible.name: qsTr("Friends online")

                                        // Join when the row offers it, the friend's page otherwise.
                                        function enter(event) {
                                            if (event.isAutoRepeat || !currentItem)
                                                return
                                            const f = rows[currentIndex]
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
                                                page.navigate("friends", { userId: rows[currentIndex].userId })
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
                                    HomeEmpty {
                                        id: nobody
                                        objectName: "homeFriendsEmpty"
                                        visible: page.friends.length === 0 && !page.friendsQuiet
                                        y: 34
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
                                        text: Friends.signedIn ? qsTr("No friends online")
                                            : step === "noAccount" ? qsTr("Add your Minecraft account to see who is online.")
                                            : step === "stale" ? qsTr("Sign in to Minecraft again and your friends come back.")
                                            : step === "down" ? (Together.downForAll === "portal" ? qsTr("Portal's friends service is down for everyone right now. Portal reconnects automatically.")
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
                                                  : step === "off" ? (Together.introduced ? qsTr("Turn on") : qsTr("Take a look"))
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

                            // Room left: pictures from your own game. Before there are any, your week, or a pack to try
                            // while the library is small.
                            Loader {
                                id: filler
                                readonly property bool trying: kind === "pick"
                                // Not before the worlds have been read, or it would come and go.
                                readonly property string kind: Feed.scanned === false || !page.shotsKnown ? "" : page.bestShots.length > 0 && page.quickEntries.length < 2 ? "shots" : page.weekWorth ? "week"
                                    : page.smallLibrary && page.picksRow !== null && page.picksRow.shown && !page.picksRow.missed ? "pick" : page.quickEntries.length === 0 ? "week" : ""
                                active: panels.filled
                                visible: active
                                x: panels.fillX
                                y: panels.fillY
                                // Alone under the hero, it has the whole width.
                                width: page.beside || page.paired && (panels.worlds > 0 || panels.friendsBoxed) ? page.sideWidth : page.usable
                                height: panels.room - y
                                sourceComponent: kind === "shots" ? shotTiles : kind === "pick" ? pickTile : weekPanel

                                Component {
                                    id: shotTiles
                                    Item {
                                        id: tiles
                                        // Two when both can be seen whole.
                                        readonly property bool wide: width > height * 2.6
                                        readonly property int shown: page.sideShots > 1 && (wide || height >= 330) ? 2 : 1

                                        Repeater {
                                            model: page.bestShots.slice(0, tiles.shown)

                                            HomeShot {
                                                id: tile
                                                required property var modelData
                                                required property int index
                                                objectName: "homeShot" + (index > 0 ? index : "")
                                                x: tiles.wide ? index * (width + page.gap) : 0
                                                y: tiles.wide ? 0 : index * (height + page.gap)
                                                width: tiles.wide ? (tiles.width - (tiles.shown - 1) * page.gap) / tiles.shown : tiles.width
                                                height: tiles.wide ? tiles.height : (tiles.height - (tiles.shown - 1) * page.gap) / tiles.shown
                                                shot: modelData
                                                place: page.placeOf(modelData)
                                                onOpened: page.navigate("instance", { id: page.heroInstance.instanceId, tab: "screenshots" })
                                                onActiveFocusChanged: if (activeFocus) page.reveal(tile)
                                            }
                                        }
                                    }
                                }

                                Component {
                                    id: pickTile
                                    StoreTile {
                                        id: pick
                                        objectName: "homePickTile"
                                        entry: page.picksRow && page.picksRow.lead ? Object.assign({}, page.picksRow.lead, { short: qsTr("A pack to try") }) : null
                                        onOpened: page.navigate("discover", { projectId: hit.id, type: "modpack" })
                                        onInstallRequested: page.installPick(hit)
                                        onInstanceRequested: id => page.openInstance(Library.byId(id))
                                        onActiveFocusChanged: if (activeFocus) page.reveal(pick)
                                    }
                                }
                                Component {
                                    id: weekPanel
                                    HomeWeek {
                                        days: Feed.week
                                        total: Feed.weekTotal
                                        previous: Feed.lastWeekTotal
                                        statsAvailable: App.pages.indexOf("stats") >= 0
                                        onStatsRequested: page.navigate("stats", {})
                                    }
                                }
                            }
                            Binding {
                                target: page
                                property: "pickLeads"
                                value: filler.active && filler.trying
                            }
                        }
                    }

                    // What needs a decision: the first thing with its way out, and the rest a press away.
                    Rectangle {
                        id: strip
                        readonly property bool keysAfterPage: true
                        readonly property int keysAfterPageOrder: 2
                        property bool open: false
                        readonly property var rows: open ? page.attentionRows : page.attentionRows.slice(0, 1)
                        readonly property int others: page.attentionRows.length - 1

                        width: parent.width
                        height: attentionList.height + 4
                        visible: page.attentionRows.length > 0
                        radius: Theme.radiusLg
                        color: Theme.surface
                        border.width: 1
                        border.color: Theme.line

                        GridView {
                            id: attentionList
                            objectName: "homeAttention"
                            x: 6
                            y: 2
                            width: parent.width - 12 - (othersButton.visible ? othersButton.width + 4 : 0)
                            height: count * cellHeight
                            cellWidth: width
                            // How many rows hold a sentence of two lines.
                            property int tallRows: 0
                            cellHeight: tallRows > 0 ? 78 : 60
                            interactive: false
                            keyNavigationEnabled: true
                            activeFocusOnTab: true
                            model: strip.rows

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
                        Button {
                            id: othersButton
                            objectName: "homeAttentionMore"
                            visible: strip.others > 0
                            anchors.right: parent.right
                            anchors.rightMargin: 12
                            y: 2 + Math.round((attentionList.cellHeight - height) / 2)
                            size: "sm"
                            variant: "ghost"
                            text: strip.open ? qsTr("Show less") : qsTr("%1 more").arg(strip.others)
                            onClicked: strip.open = !strip.open
                            Keys.onReturnPressed: clicked()
                            Keys.onEnterPressed: clicked()
                            Accessible.onPressAction: clicked()
                        }
                    }
                }

                HomeShelf {
                    readonly property bool keysAfterPage: true
                    readonly property int keysAfterPageOrder: 3
                    objectName: "homeShelfRoot"
                    Component.onCompleted: page.shelf = this
                    width: parent.width
                    visible: page.shelfInstances.length > 0 && !page.smallLibrary
                    // Which packs it has is known once the worlds have been read.
                    opacity: Feed.scanned === false ? 0 : 1
                    gutter: page.gutter
                    instances: page.shelfInstances
                    friends: page.friends
                    menuInstance: menuSlot.shownFor
                    onOpened: instance => page.openInstance(instance)
                    onMenuRequested: (instance, anchor, x, y) => page.showMenu(instance, anchor, x, y)
                    onLibraryRequested: page.navigate("library", {})
                }

                // One row of pictures for a library of a few: your own packs first, and packs to try in the places left.
                Item {
                    id: few
                    readonly property bool keysAfterPage: true
                    readonly property int keysAfterPageOrder: 4
                    readonly property var own: page.smallLibrary ? page.shelfInstances : []
                    x: page.gutter
                    width: page.usable
                    height: Math.max(ownRow.visible ? 42 + Math.round(page.placeWidth * 9 / 16) + 56 : 0, picksRow.visible || shotsRow.active ? picksRow.height : 0, page.ownFirst ? ownShots.height : 0)
                    visible: page.smallLibrary && (own.length > 0 || picksRow.shown || shotsRow.active || page.ownFirst)
                    opacity: Feed.scanned === false || !page.shotsKnown ? 0 : 1
                    // The keyboard stays here until there is something to go to.
                    function waitForPicks() {
                        few.forceActiveFocus()
                        if (picksRow.section !== null)
                            Qt.callLater(picksRow.enter)
                    }

                    HomeSection {
                        visible: few.own.length > 0
                        width: few.own.length * page.placeStep - (page.placeStep - page.placeWidth)
                        title: qsTr("Keep playing")
                    }
                    Item {
                        id: ownRow
                        y: 42
                        visible: few.own.length > 0

                        Repeater {
                            model: few.own

                            InstanceCard {
                                id: ownCard
                                required property var modelData
                                required property int index
                                objectName: "homeOwnCard" + index
                                x: index * page.placeStep
                                width: page.placeWidth
                                height: implicitHeight
                                instance: modelData
                                activeFocusOnTab: true
                                selected: activeFocus
                                focusRing: true
                                menuOpen: menuSlot.shownFor !== null && menuSlot.shownFor === modelData
                                onActiveFocusChanged: if (activeFocus) page.reveal(ownCard)
                                onClicked: page.openInstance(modelData)
                                onMenuRequested: (x, y) => page.showMenu(modelData, ownCard, x, y)
                                Keys.onReturnPressed: event => { if (!event.isAutoRepeat) event.modifiers & Qt.ControlModifier ? page.openInstance(modelData) : Library.press(modelData) }
                                Keys.onEnterPressed: event => { if (!event.isAutoRepeat) Library.press(modelData) }
                                Keys.onSpacePressed: page.openInstance(modelData)
                                Keys.onMenuPressed: page.showMenu(modelData, ownCard, 24, 24)
                            }
                        }
                    }
                    Loader {
                        id: ownShots
                        active: page.ownFirst
                        height: active ? 42 + Math.round(page.shotWidth * 9 / 16) + 56 : 0
                        width: page.heroWidth
                        sourceComponent: HomeShots {
                            objectName: "homeOwnShots"
                            shots: page.rowShots
                            across: 3
                            cardWidth: page.shotWidth
                            between: page.gap
                            placeOf: shot => page.placeOf(shot)
                            onOpened: page.navigate("instance", { id: page.heroInstance.instanceId, tab: "screenshots" })
                            onArrived: card => page.reveal(card)
                        }
                    }
                    HomePicks {
                        id: picksRow
                        objectName: "homePicksRoot"
                        Component.onCompleted: page.picksRow = this
                        x: page.ownFirst ? page.heroWidth + page.gap : few.own.length * page.placeStep
                        width: page.usable - x
                        listed: page.ownFirst
                        listHeight: Math.round(page.shotWidth * 9 / 16) + 52
                        onArrived: line => page.reveal(line)
                        height: implicitHeight
                        visible: shown
                        across: page.ownFirst ? 4 : page.places - few.own.length
                        leads: page.pickLeads
                        cardWidth: page.placeWidth
                        between: page.placeStep - page.placeWidth
                        // Beside packs of your own they are as high as those; alone there is room to say what each is.
                        lines: few.own.length > 0 ? 1 : 2
                        on: page.smallLibrary && across > 0 && App.pages.indexOf("discover") >= 0
                        onOpened: hit => page.navigate("discover", { projectId: hit.id, type: "modpack" })
                        onInstallRequested: hit => page.installPick(hit)
                        onInstanceRequested: id => page.openInstance(Library.byId(id))
                        onDiscoverRequested: page.navigate("discover", { type: "modpack" })
                        onSectionChanged: if (section !== null && few.activeFocus) Qt.callLater(enter)
                        onLeaving: if (shotsRow.item && shotsRow.item.keyed) few.waitForPicks()
                    }
                    Loader {
                        id: shotsRow
                        active: picksRow.none && page.shotsKnown
                        x: picksRow.x
                        width: picksRow.width
                        height: picksRow.height
                        onLoaded: if (few.activeFocus) item.enter()
                        sourceComponent: HomeShots {
                            objectName: "homeShots"
                            // Without the one that has a place of its own beside the hero, and the cover.
                            shots: page.ownFirst ? [] : page.rowShots
                            across: page.ownFirst ? 1 : picksRow.across
                            cardWidth: page.ownFirst ? picksRow.width : picksRow.cardWidth
                            noteHeight: page.ownFirst ? Math.round(page.shotWidth * 9 / 16) : 0
                            between: picksRow.between
                            placeOf: shot => page.placeOf(shot)
                            Component.onCompleted: Qt.callLater(() => { if (shotsRow.active) picksRow.aside = true })
                            onOpened: page.navigate("instance", { id: page.heroInstance.instanceId, tab: "screenshots" })
                            lost: picksRow.lost
                            onHeldChanged: picksRow.held = held
                            Component.onDestruction: if (picksRow) picksRow.held = false
                            onRetried: keyed => {
                                // The button goes away while it is looked for. The keyboard waits here for what comes.
                                if (keyed)
                                    few.waitForPicks()
                                picksRow.again()
                            }
                            onArrived: card => page.reveal(card)
                        }
                    }
                }

            }
        }
    }
    // It rests while nobody looks: with a game or another window in front, and when the pointer has been still for a while.
    Loader {
        id: snowFront
        anchors.fill: parent
        active: page.snowing
        sourceComponent: SnowField {
            objectName: "homeSnow"
            enabled: false
            dark: Theme.dark
            running: page.visible && page.watched && !Pace.asleep && !rest.quiet
        }
    }
    Timer {
        id: rest
        property bool quiet: false
        property double from: 0
        interval: 5000
        repeat: true
        running: snowFront.active && page.visible && !quiet
        onRunningChanged: from = Date.now()
        onTriggered: quiet = Pace.quiet(120000) && Date.now() - from > 120000
    }
    Connections {
        target: Pace
        enabled: rest.quiet
        function onLastInputChanged() {
            rest.quiet = false
            page.winter = Winter.now()
        }
    }
}
