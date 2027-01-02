import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../Format.js" as Format
import "PaletteData.js" as PaletteData
import "../settings/SettingsSections.js" as SettingsSections

// Ctrl+K: type to find an instance, a world, a server, a mod, a page, a setting,
// a friend or an action, Enter to run it. Call summon() to open it; warm() builds
// it ahead of time.
T.Popup {
    id: commander

    signal navigate(string page, var args)
    signal openInstance(var instance)
    signal newInstanceRequested()
    // New instance from a pack file, an address or a share code (the create dialog's file source).
    signal importRequested()
    signal accountsRequested()
    signal sidebarToggled()
    signal backRequested()

    property var results: []
    property real listHeight: 0
    property bool pasted: false        // what is written came in one piece, and was not typed

    // The library, read once per opening: lower-cased text to match against and
    // the order of the last time each was played. Typing only filters it.
    property var index: []
    property int indexRevision: -1

    // True while it is being shown once, off screen, to get everything built.
    property bool warming: false
    property bool warmed: false

    // The settings page, when it has been built: its rows are what the palette
    // searches, so every row is found, the advanced ones too. The shell hands it over.
    property Item settingsPage: null
    property var settingsRows: []
    property Item settingsRead: null

    readonly property bool canUpdate: available("settings") && (Settings.has.updates === true || SourceUpdate.offered)

    readonly property var commands: [
        { title: qsTr("New instance"), hint: qsTr("Create from scratch"), icon: "plus", keys: "Ctrl N", more: qsTr("add make", "search words, never shown; any number of them"), run: () => commander.newInstanceRequested() },
        { title: qsTr("Browse modpacks"), hint: qsTr("Modrinth and CurseForge"), icon: "compass", keys: "", more: qsTr("install pack discover", "search words, never shown; any number of them"), run: () => available("discover") ? commander.navigate("discover", { type: "modpack" }) : App.openLegacy("browse") },
        { title: qsTr("Browse mods"), hint: qsTr("Modrinth and CurseForge"), icon: "puzzle", keys: "", more: qsTr("install discover", "search words, never shown; any number of them"), shown: available("discover"), run: () => commander.navigate("discover", { type: "mod" }) },
        { title: qsTr("Favorites"), hint: qsTr("What you starred, in Discover"), icon: "star", keys: "", more: qsTr("favourites starred bookmarks lists every instance", "search words, never shown; any number of them"), shown: available("discover"), run: () => commander.navigate("discover", { type: "favorites" }) },
        { title: qsTr("Import a file or link"), hint: qsTr(".mrpack, .zip, share code"), icon: "download", keys: "", more: qsTr("add open url curseforge modrinth mrpack zip", "search words, never shown; any number of them"), run: () => commander.importRequested() },
        { title: qsTr("Import from another launcher"), hint: qsTr("Prism, MultiMC, CurseForge, Modrinth and more"), icon: "arrow-right-left", keys: "", more: qsTr("import migrate copy", "search words, never shown; any number of them"), run: () => available("onboarding") ? Setup.begin("import") : App.openLegacy("launchers") },
        { title: qsTr("Manage accounts"), hint: qsTr("Sign in, switch or remove"), icon: "user-round", keys: "", more: qsTr("microsoft login profile", "search words, never shown; any number of them"), run: () => commander.accountsRequested() },
        { title: qsTr("Your profile"), hint: qsTr("What friends and others see of you"), icon: "user-round", keys: "", more: qsTr("me badge hours lifetime capes names followers", "search words, never shown; any number of them"), shown: People.available, run: () => People.open(People.myId, People.myName) },
        { title: qsTr("Find a player"), hint: qsTr("Any Minecraft name: their skin, cape and profile"), icon: "search", keys: "", more: qsTr("look up lookup somebody username profile skin friend follow", "search words, never shown; any number of them"), run: () => People.findPlayer() },
        { title: qsTr("Badges"), hint: qsTr("Every badge, and which of yours you show"), icon: "award", keys: "", more: qsTr("profile staff early supporter earn", "search words, never shown; any number of them"), run: () => People.showBadges() },
        { title: qsTr("Add a friend"), hint: Friends.source === "portal" ? qsTr("By their Minecraft name") : qsTr("By their Modrinth name"), icon: "user-round-plus", keys: "", more: qsTr("invite request", "search words, never shown; any number of them"), shown: available("friends"), run: () => commander.navigate("friends", { add: true }) },
        { title: qsTr("Messages"), hint: qsTr("Write to your friends"), icon: "message-circle", keys: "Ctrl M", more: qsTr("chat write message talk dm friend", "search words, never shown; any number of them"), shown: Chat.on, run: () => Chat.open("") },
        { title: qsTr("Join a friend's shared pack"), hint: qsTr("Paste the invite link they sent"), icon: "users", keys: "", more: qsTr("code invite link", "search words, never shown; any number of them"), shown: available("friends"), run: () => commander.navigate("friends", { invite: true }) },
        { title: qsTr("Change skin"), hint: qsTr("Open the wardrobe"), icon: "shirt", keys: available("wardrobe") ? "Ctrl 4" : "", more: qsTr("cape", "search words, never shown; any number of them"), run: () => available("wardrobe") ? commander.navigate("wardrobe", {}) : App.openLegacy("skins") },
        { title: Theme.dark ? qsTr("Switch to light appearance") : qsTr("Switch to dark appearance"), hint: "", icon: Theme.dark ? "sun" : "moon", keys: "", more: qsTr("theme mode look", "search words, never shown; any number of them"), run: () => Theme.dark = !Theme.dark },
        { title: Theme.reduceMotion ? qsTr("Turn motion back on") : qsTr("Reduce motion"), hint: qsTr("Animations in Portal"), icon: "zap", keys: "", more: qsTr("animation accessibility", "search words, never shown; any number of them"), shown: available("settings"), run: () => Settings.reduceMotion = !Settings.reduceMotion },
        { title: qsTr("Show or hide the sidebar"), hint: "", icon: "panel-left-close", keys: "Ctrl B", more: qsTr("collapse expand hide navigation", "search words, never shown; any number of them"), run: () => commander.sidebarToggled() },
        { title: qsTr("Go back"), hint: "", icon: "arrow-left", keys: "Alt Left", more: qsTr("previous page history", "search words, never shown; any number of them"), run: () => commander.backRequested() },
        { title: qsTr("Open the instances folder"), hint: "", icon: "folder-open", keys: "", more: qsTr("explorer files directory", "search words, never shown; any number of them"), run: () => App.openLegacy("instancesFolder") },
        { title: qsTr("Open the logs folder"), hint: qsTr("Portal's own logs"), icon: "folder-open", keys: "", more: qsTr("explorer files directory launcher log", "search words, never shown; any number of them"), run: () => App.openLegacy("logsFolder") },
        { title: qsTr("Check for a newer Portal"), hint: qsTr("In Settings, General"), icon: "refresh-cw", keys: "", more: qsTr("update launcher version upgrade", "search words, never shown; any number of them"), shown: canUpdate, run: () => commander.navigate("settings", { query: qsTr("Check for") }) },
        { title: qsTr("What's new in Portal"), hint: qsTr("What the last versions brought"), icon: "sparkles", keys: "", more: qsTr("changelog release notes changes features version", "search words, never shown; any number of them"), run: () => PortalUpdate.showNews() },
        { title: qsTr("Check the connection"), hint: qsTr("Find out why a download or a sign-in fails"), icon: "wifi", keys: "", more: qsTr("internet network offline test diagnose dns proxy slow", "search words, never shown; any number of them"), shown: available("settings"), run: () => { Connection.check(); commander.navigate("settings", { section: "network" }) } },
        { title: qsTr("Free up disk space"), hint: qsTr("Storage, in Settings"), icon: "hard-drive", keys: "", more: qsTr("clean cache reclaim delete size", "search words, never shown; any number of them"), shown: available("settings"), run: () => commander.navigate("settings", { section: "storage" }) },
        { title: Settings.advanced ? qsTr("Hide advanced settings") : qsTr("Show advanced settings"), hint: qsTr("The options a guide or a pack author may ask for"), icon: "wrench", keys: "", more: qsTr("expert developer", "search words, never shown; any number of them"), run: () => Settings.advanced = !Settings.advanced },
        { title: qsTr("Portal help"), hint: qsTr("Guides and answers on portallauncher.com"), icon: "book-open", keys: "", more: qsTr("help guide guides documentation docs wiki how faq support", "search words, never shown; any number of them"), run: () => App.openExternal(App.helpUrl()) },
        { title: qsTr("Report a problem"), hint: qsTr("Opens the issue tracker in your browser"), icon: "bug", keys: "", more: qsTr("bug feedback issue github", "search words, never shown; any number of them"), run: () => App.openLegacy("reportBug") },
        { title: qsTr("Ask in Portal's Discord"), hint: qsTr("Quick questions and people to play with"), icon: "message-circle", keys: "", more: qsTr("discord community chat server help support question friends", "search words, never shown; any number of them"), shown: App.discordUrl.length > 0, run: () => App.openExternal(App.discordUrl) },
        { title: qsTr("About Portal"), hint: qsTr("Version and credits"), icon: "info", keys: "", more: qsTr("license", "search words, never shown; any number of them"), shown: available("settings"), run: () => commander.navigate("settings", { section: "about" }) },
        { title: qsTr("Run first-time setup again"), hint: qsTr("Sign in, import instances, appearance"), icon: "sparkles", keys: "", more: qsTr("onboarding wizard", "search words, never shown; any number of them"), run: () => Setup.begin("fresh") },
        { title: qsTr("Show the welcome screen again"), hint: qsTr("What changed in the new Portal"), icon: "door-open", keys: "", more: qsTr("intro", "search words, never shown; any number of them"), run: () => Setup.begin("returning") }
    ].filter(c => c.shown !== false)

    // What can be done with an instance, asked for by the word for it and the instance's name: "export atm",
    // "logs". Each does what the instance's own menu or page does. Deleting is not among them on purpose.
    readonly property var verbs: [
        { title: qsTr("Open %1's folder"), icon: "folder-open", more: qsTr("folder files explorer directory"), run: i => App.openLegacy("folder", i.instanceId) },
        { title: qsTr("Mods and packs of %1"), icon: "puzzle", more: qsTr("content mods resource packs shaders update"), run: i => commander.navigate("instance", { id: i.instanceId, tab: "content" }) },
        { title: qsTr("Worlds of %1"), icon: "earth", more: qsTr("worlds saves backup"), run: i => commander.navigate("instance", { id: i.instanceId, tab: "worlds" }) },
        { title: qsTr("Servers of %1"), icon: "server", more: qsTr("servers"), run: i => commander.navigate("instance", { id: i.instanceId, tab: "servers" }) },
        { title: qsTr("Screenshots of %1"), icon: "image", more: qsTr("screenshots pictures"), run: i => commander.navigate("instance", { id: i.instanceId, tab: "screenshots" }) },
        { title: qsTr("Logs of %1"), icon: "scroll-text", more: qsTr("logs crash report"), run: i => commander.navigate("instance", { id: i.instanceId, tab: "logs" }) },
        { title: qsTr("Settings of %1"), icon: "settings", more: qsTr("settings memory java options"), run: i => commander.navigate("instance", { id: i.instanceId, tab: "settings" }) },
        { title: qsTr("Change the version of %1"), icon: "arrow-up-down", more: qsTr("version minecraft loader fabric forge neoforge quilt change"), run: i => commander.navigate("instance", { id: i.instanceId, tab: "settings", changeGame: true }) },
        { title: qsTr("Desktop shortcut to %1"), icon: "monitor", more: qsTr("shortcut desktop icon"), run: i => App.makeShortcut({ instanceId: i.instanceId }) },
        { title: qsTr("Export %1"), icon: "package", more: qsTr("export zip mrpack"), run: i => LibraryFlow.exportInstance(i) },
        { title: qsTr("Duplicate %1"), icon: "copy", more: qsTr("duplicate copy clone"), run: i => LibraryFlow.duplicate(i) },
        { title: qsTr("Share %1 with friends"), icon: "send", more: qsTr("share friends send"), shown: available("friends"), run: i => ShareFlow.share(i) }
    ].filter(v => v.shown !== false).map(v => Object.assign(v, { words: v.more.toLowerCase().split(/\s+/) }))

    // The rows for that: the words that name the action, and the rest, which name the instance. No instance named:
    // the ones played last.
    function verbRows(words) {
        const rows = []
        for (const v of verbs) {
            const rest = words.filter(w => w.length < 3 || !v.words.some(k => k.startsWith(w)))
            if (rest.length === words.length)
                continue
            for (const b of topInstances(rest, rest.length > 0 ? 2 : 3)) {
                const inst = b.e.inst
                rows.push({ s: rest.length > 0 ? b.s + 60 : 70 + b.s, title: v.title.arg(inst.name), hint: inst.mcVersion + "  " + inst.loader, icon: v.icon, image: "",
                            keys: "", verb: verbOpen, altVerb: "", run: () => v.run(inst), alt: null, key: inst.instanceId + "/" + v.title })
            }
        }
        return rows
    }

    // Which row it is, however often the list is made again. Two instances can both hold a world called
    // "New World", so what sits inside an instance carries a key of its own.
    function rowKey(row) {
        return row.section + "/" + (row.key !== undefined ? row.key : row.title + "/" + row.hint)
    }

    readonly property var pageEntries: [
        { page: "home", title: qsTr("Home"), icon: "house", keys: "Ctrl 1" },
        { page: "library", title: qsTr("Library"), icon: "library-big", keys: "Ctrl 2" },
        { page: "discover", title: qsTr("Discover"), icon: "compass", keys: "Ctrl 3" },
        { page: "wardrobe", title: qsTr("Wardrobe"), icon: "shirt", keys: "Ctrl 4" },
        { page: "friends", title: qsTr("Friends"), icon: "users", keys: "Ctrl 5" },
        { page: "stats", title: qsTr("Statistics"), icon: "chart-column", keys: "Ctrl 6" },
        { page: "settings", title: qsTr("Settings"), icon: "settings", keys: "Ctrl ," }
    ]
    // Until the settings page has been built, a short list of its sections and main rows stands in.
    readonly property var settingsFallback: PaletteData.settingsEntries().map(e => ({ title: e.title, hint: e.hint, section: e.section, query: "", hay: e.title.toLowerCase(), more: e.text.toLowerCase() }))
    // Every row of every settings section, read from the section files once, so a row is found before the page was ever opened.
    property var settingsIndex: []
    // Two of the rows come and go with it.
    readonly property bool driveOffered: SharedWorlds.drive.offered === true
    readonly property bool worldsEnded: (SharedWorlds.drive.resting || []).length > 0
    onDriveOfferedChanged: readSettingsAgain()
    onWorldsEndedChanged: readSettingsAgain()
    function readSettingsAgain() {
        if (settingsIndex.length > 0) {
            settingsIndex = []
            readSettingsIndex()
        }
    }
    // Read in the language before; the next search reads them in the new one.
    Connections {
        target: Settings
        function onRetranslated() {
            commander.settingsIndex = []
        }
    }
    readonly property var settingsList: settingsIndex.length > 0 ? settingsIndex : settingsRows.length > 0 ? settingsRows : settingsFallback
    // The same for what is searched on every key: made when the commands change, not per key.
    readonly property var commandHay: commands.map(c => c.title.toLowerCase())
    readonly property var commandMore: commands.map(c => (c.hint + " " + c.more).toLowerCase())
    // What friends are looked for by: the name given to them here, their own, Minecraft's and their labels.
    readonly property var friendHay: Friends.all.map(f => [f.nick || "", f.name, f.minecraftName || ""].filter((n, i, all) => n.length > 0 && all.indexOf(n) === i).join(" ").toLowerCase())
    readonly property var pageHay: pageEntries.map(p => p.title.toLowerCase())

    // What Enter does on each kind of result, said beside the row that has the keyboard.
    readonly property string verbPlay: qsTr("Play")
    readonly property string verbOpen: qsTr("Open")
    readonly property string verbRun: qsTr("Run")
    readonly property string verbSearch: qsTr("Search")

    // Pages without a backend yet (App.pages) are not offered here.
    function available(page) {
        return App.pages.indexOf(page) >= 0
    }

    // An ID as the list of players keeps it.
    function dashed(id) {
        return id.replace(/^(.{8})(.{4})(.{4})(.{4})(.{12})$/, "$1-$2-$3-$4-$5")
    }

    // How well `hay` answers the words typed, or -1 when a word is not in it at all.
    // A name that starts with the word beats a later word that does, which beats the
    // word turning up inside one; "atm" finds "All the Mods" by its initials. `more`
    // is the small print (a hint, keywords): a match there counts, but for less.
    // Both are already lower case, and so are the words.
    function rank(hay, words, more) {
        let total = 0
        for (let k = 0; k < words.length; k++) {
            const w = words[k]
            const at = hay.indexOf(w)
            if (at === 0) {
                total += 100
            } else if (at > 0) {
                const before = hay.charCodeAt(at - 1)
                total += before === 32 || before === 45 || before === 95 || before === 46 ? 60 : 25
            } else if (w.length >= 2 && initials(hay).indexOf(w) === 0) {
                total += 50
            } else if (more !== undefined && more.length > 0 && more.indexOf(w) >= 0) {
                total += 12
            } else {
                return -1
            }
        }
        // The whole of what was typed being the whole name is as good as it gets; a
        // shorter name is a tighter answer than a long one that happens to contain it.
        if (words.length === 1 && hay === words[0])
            total += 60
        return total + Math.max(0, 16 - (hay.length >> 2))
    }

    function initials(hay) {
        let out = ""
        let start = true
        for (let i = 0; i < hay.length; i++) {
            const c = hay.charCodeAt(i)
            const gap = c === 32 || c === 45 || c === 95
            if (start && !gap)
                out += hay.charAt(i)
            start = gap
        }
        return out
    }

    // Reads the library once and puts it in the order it was last played.
    function buildIndex() {
        if (indexRevision === Library.revision && index.length === Library.count)
            return
        const all = Library.all
        const entries = []
        for (let i = 0; i < all.length; i++) {
            const inst = all[i]
            entries.push({ inst: inst, hay: inst.name.toLowerCase(), more: (inst.mcVersion + " " + inst.loader + " " + (inst.group || "")).toLowerCase(), last: inst.lastPlayed })
        }
        entries.sort((a, b) => b.last - a.last)
        index = entries
        indexRevision = Library.revision
    }

    // Walks the settings page that is there and notes every row: what it is called,
    // the words it answers to, the section it is in. Done once per page.
    function readSettings() {
        if (settingsPage === null || settingsPage === settingsRead)
            return
        const rows = []
        const seen = {}
        const walk = (item, section) => {
            if (!item)
                return
            if (item.intro !== undefined && item.title !== undefined && String(item.title).length > 0)
                section = String(item.title)
            if (item.isSettingRow === true) {
                const label = String(item.label || "")
                if (label.length > 0 && item.present !== false && seen[section + "/" + label] !== true) {
                    seen[section + "/" + label] = true
                    rows.push({
                        title: label,
                        hint: item.advanced === true ? qsTr("Advanced, in %1").arg(section) : qsTr("Settings, %1").arg(section),
                        section: "",
                        query: label,
                        hay: label.toLowerCase(),
                        more: (String(item.keywords || "") + " " + section + " " + String(item.description || "")).toLowerCase()
                    })
                }
                return
            }
            const kids = item.children
            if (!kids)
                return
            for (let i = 0; i < kids.length; i++)
                walk(kids[i], section)
        }
        walk(settingsPage, "")
        if (rows.length === 0)
            return
        // The sections themselves stay findable by name.
        const sections = settingsFallback.filter(e => e.section.length > 0 && e.more.endsWith("settings"))
        settingsRows = sections.concat(rows)
        settingsRead = settingsPage
    }

    function readSettingsIndex() {
        if (settingsIndex.length > 0 || Settings.searchRows === undefined)
            return
        const sections = SettingsSections.all().filter(s => (s.key !== "performance" || Runtime.available === true) && (s.key !== "sync" || Settings.syncAvailable))
            .map(s => ({ key: s.key, title: s.title, url: String(Qt.resolvedUrl("../settings/" + s.source)) }))
        const rows = Settings.searchRows(sections).map(r => ({
            title: r.label, hint: r.advanced ? qsTr("Advanced, in %1").arg(r.section) : qsTr("Settings, %1").arg(r.section), section: "", query: r.label,
            hay: r.label.toLowerCase(), more: (r.keywords + " " + r.group + " " + r.section + " " + r.description).toLowerCase(), row: r
        }))
        if (rows.length > 0)
            settingsIndex = sections.map(s => ({ title: s.title, hint: qsTr("Settings"), section: s.key, query: "", hay: s.title.toLowerCase(), more: (s.title + " " + qsTr("settings")).toLowerCase() })).concat(rows)
    }

    // The best few matches in the index. It is already in recency order, so a
    // tie goes to whatever was played last.
    function topInstances(words, limit) {
        if (words.length === 0)
            return index.slice(0, limit).map((e, i) => ({ s: -i, e: e }))
        const best = []
        for (let i = 0; i < index.length; i++) {
            const entry = index[i]
            const s = rank(entry.hay, words, entry.more)
            if (s < 0 || (best.length === limit && s <= best[best.length - 1].s))
                continue
            let place = best.length
            while (place > 0 && best[place - 1].s < s)
                place--
            best.splice(place, 0, { s: s, e: entry })
            if (best.length > limit)
                best.pop()
        }
        return best
    }

    function refresh() {
        const text = input.text.trim()
        const words = text.toLowerCase().split(/\s+/).filter(w => w.length > 0)
        const typed = words.length > 0
        // One list per kind of thing, each with the score of its best row. With something
        // typed the kinds are shown best first, so the likeliest answer is under the cursor.
        const groups = []
        const add = (order, name, limit, rows) => {
            if (rows.length === 0)
                return
            rows.sort((a, b) => b.s - a.s)
            const kept = rows.slice(0, limit)
            for (const r of kept)
                r.section = name
            groups.push({ order: order, best: kept[0].s, rows: kept })
        }

        add(0, typed ? qsTr("Instances") : qsTr("Recent"), typed ? 6 : 4, topInstances(words, typed ? 6 : 4).map(b => {
            const inst = b.e.inst
            // One that is up already is not started again: Enter goes to it, and stopping it has a row of its own.
            const up = inst.running || inst.launching
            return {
                s: b.s, title: inst.name,
                hint: inst.asideState === "aside" ? qsTr("Set aside") : inst.running ? qsTr("Playing now") : inst.launching ? qsTr("Starting") : inst.mcVersion + "  " + inst.loader + "  " + Format.ago(inst.lastPlayed), icon: "", image: inst.icon,
                keys: "", verb: up ? verbOpen : verbPlay, altVerb: qsTr("Open its page"),
                run: () => inst.asideState !== "aside" && (inst.running || inst.launching) ? commander.openInstance(inst) : Library.launch(inst),
                alt: () => commander.openInstance(inst), key: inst.instanceId
            }
        }))

        // Inside the instances: worlds and servers start the game there, a mod opens where it lives.
        if (typed) {
            const worlds = []
            const servers = []
            const mods = []
            const packs = []
            for (const hit of Palette.find(text, 5)) {
                const inst = Library.byId(hit.instanceId)
                if (!inst)
                    continue
                const s = Math.max(0, rank(hit.name.toLowerCase(), words, hit.key.toLowerCase()))
                const key = hit.instanceId + "/" + hit.key
                if (hit.kind === "world") {
                    worlds.push({
                        s: s, title: hit.name, hint: qsTr("in %1").arg(hit.instanceName), icon: "earth", image: "", keys: "", verb: verbPlay, altVerb: qsTr("Show in its instance"),
                        run: () => Feed.play({ instanceId: hit.instanceId, kind: "world", name: hit.name, folder: hit.key }),
                        alt: () => commander.navigate("instance", { id: hit.instanceId, tab: "worlds" }), key: key
                    })
                } else if (hit.kind === "server") {
                    servers.push({
                        s: s, title: hit.name, hint: hit.name === hit.key ? qsTr("in %1").arg(hit.instanceName) : qsTr("%1, in %2").arg(hit.key).arg(hit.instanceName),
                        icon: "server", image: "", keys: "", verb: qsTr("Join"), altVerb: qsTr("Show in its instance"),
                        run: () => Feed.play({ instanceId: hit.instanceId, kind: "server", name: hit.name, address: hit.key }),
                        alt: () => commander.navigate("instance", { id: hit.instanceId, tab: "servers" }), key: key
                    })
                } else {
                    // A notch under an instance, a page or an action of the same name: a word like
                    // "create" is more often one of those. It opens where it was played last, at itself.
                    const mod = hit.kind === "mod"
                    const kindOf = mod ? "" : hit.kind === "shaderpack" ? qsTr("Shader") : qsTr("Resource pack")
                    const where = hit.instances > 1 ? qsTr("in %1 and %Ln more", "", hit.instances - 1).arg(hit.instanceName) : hit.off ? qsTr("switched off, in %1").arg(hit.instanceName) : qsTr("in %1").arg(hit.instanceName);
                    (mod ? mods : packs).push({
                        s: s - 8, title: hit.name, hint: mod ? where : kindOf + ", " + where,
                        icon: mod ? "package" : hit.kind === "shaderpack" ? "sun" : "image", image: "", keys: "", verb: verbOpen, altVerb: "",
                        run: () => commander.navigate("instance", { id: hit.instanceId, tab: "content", find: { kind: hit.kind, text: hit.name } }),
                        alt: null, key: key
                    })
                }
            }
            add(1, qsTr("Worlds"), 4, worlds)
            add(2, qsTr("Servers"), 4, servers)
            add(6, qsTr("Mods"), 5, mods)
            add(6, qsTr("Packs and shaders"), 4, packs)
        }

        // What was starred, by name or the name it had before a rename: its page, or the Favorites place.
        if (typed && available("discover")) {
            const kindWords = { mod: qsTr("Mod"), resourcepack: qsTr("Resource pack"), shader: qsTr("Shader"), datapack: qsTr("Data pack"), modpack: qsTr("Modpack") }
            const favs = Favorites.find(text, 5).map(f => ({
                // Scored the way every other row here is; a match on an old name only by the store's own measure.
                s: (rank(f.title.toLowerCase(), words) >= 0 ? rank(f.title.toLowerCase(), words) : f.score) - 6, title: f.title, hint: f.gone ? qsTr("No longer listed, in Favorites") : qsTr("%1, in Favorites").arg(kindWords[f.type] || kindWords.mod),
                icon: f.icon === "" ? "star" : "", image: f.icon, keys: "", verb: verbOpen, altVerb: qsTr("Show in Favorites"),
                run: () => {
                    const hit = Favorites.hitFor(f.key)
                    commander.navigate("discover", hit ? { projectId: hit.id } : { type: "favorites", query: f.title })
                },
                alt: () => commander.navigate("discover", { type: "favorites", query: f.title })
            }))
            add(6, qsTr("Favorites"), 5, favs)
        }

        if (typed)
            add(4, qsTr("With an instance"), 5, verbRows(words))

        const pageRows = []
        for (let pi = 0; pi < pageEntries.length; pi++) {
            const p = pageEntries[pi]
            // Settings can always be asked for: until it is rebuilt the shell opens the older dialog.
            if (!available(p.page) && p.page !== "settings")
                continue
            const s = typed ? rank(pageHay[pi], words) : 0
            if (s < 0)
                continue
            pageRows.push({ s: s + (typed ? 6 : -pi), title: p.title, hint: "", icon: p.icon, image: "", keys: p.keys, verb: verbOpen, altVerb: "", run: () => commander.navigate(p.page, {}), alt: null })
        }
        add(3, qsTr("Pages"), typed ? 4 : pageEntries.length, pageRows)

        const actionRows = []
        for (let ci = 0; ci < commands.length; ci++) {
            const c = commands[ci]
            const s = typed ? rank(commandHay[ci], words, commandMore[ci]) : 0
            if (s < 0)
                continue
            actionRows.push({ s: s - (typed ? 0 : ci), title: c.title, hint: c.hint, icon: c.icon, image: "", keys: c.keys, verb: verbRun, altVerb: "", run: c.run, alt: null })
        }
        // A game that is up can be stopped from here. With nothing typed it leads the actions.
        for (const inst of Library.running) {
            const title = qsTr("Stop %1").arg(inst.name)
            const s = typed ? rank(title.toLowerCase(), words, "quit kill end close exit game running") : 1
            if (s < 0)
                continue
            actionRows.push({
                s: s, title: title, hint: inst.asideState === "aside" ? qsTr("Set aside") : inst.running ? qsTr("Playing now") : qsTr("Starting"), icon: "stop", image: "", keys: "", verb: qsTr("Stop"), altVerb: "",
                run: () => Library.stop(inst), alt: null
            })
        }
        add(4, qsTr("Actions"), typed ? 6 : 5, actionRows)

        // A row read from the panes is scored by the Settings page's own scorer, so a question asked
        // here and asked there gets the same first answer. That one says 0 for no answer.
        const settingRows = slips => {
            readSettingsIndex()
            // Read the way the settings search reads them: "where are my instances" looks for "instance".
            const read = Settings.searchWords !== undefined ? Settings.searchWords(text) : []
            const settingWords = read.length > 0 ? read : words
            const rows = []
            const list = settingsList
            for (let si = 0; si < list.length; si++) {
                const e = list[si]
                const asked = e.row !== undefined && Settings.searchScore !== undefined
                if (slips && !asked)
                    continue
                const s = asked ? Settings.searchScore(e.row.answers, e.row.label, e.row.keywords, e.row.group, e.row.description, text, slips)
                    : rank(e.hay, settingWords, e.more)
                if (s < 0 || (asked && s === 0))
                    continue
                // The action of the same name goes there too, and does it.
                if (actionRows.some(a => a.title === e.title))
                    continue
                rows.push({
                    s: s - 4, title: e.title, hint: e.hint, icon: "settings", image: "", keys: "", verb: verbOpen, altVerb: "",
                    run: () => commander.navigate("settings", e.query.length > 0 ? { query: e.query } : { section: e.section }), alt: null
                })
            }
            return rows
        }
        if (typed && available("settings"))
            add(5, qsTr("Settings"), 6, settingRows(false))

        // The guides, for a question. A single short word is rarely one, and names a thing in Portal first.
        if (typed && Guides.revision >= 0 && text.length >= 3) {
            const guides = Guides.find(text, 3)
            add(6, qsTr("Guides"), 3, guides.map(g => ({
                s: Math.min(g.score, 100) - 8, title: g.part.length > 0 ? g.part : g.title,
                hint: !Connection.offline ? (g.part.length > 0 ? g.title : g.answer) : qsTr("Opens in your browser, and needs the internet"),
                icon: "book-open", image: "", keys: "", verb: verbOpen, altVerb: "", run: () => Guides.open(g.slug, g.at), alt: null
            })))
        }

        if (typed && available("friends")) {
            const rows = []
            for (let fi = 0; fi < Friends.all.length; fi++) {
                const f = Friends.all[fi]
                const s = rank(friendHay[fi] || "", words, (f.labels || []).join(" ").toLowerCase())
                if (s < 0)
                    continue
                const shown = f.nick || f.name
                // A friend on Portal has a profile; one from Modrinth is found in the list.
                const profile = () => People.available && Friends.source === "portal" ? People.open(f.userId, f.name) : commander.navigate("friends", { userId: f.userId })
                const world = (f.world || "").length > 0 && Friends.canJoin(f)
                const chats = Chat.on && Friends.source === "portal"
                const pack = f.presence === "playing" && !f.instanceId && f.publicPack ? f.publicPack : ""
                rows.push({
                    s: s, title: shown,
                    hint: (shown !== f.name ? f.name + ", " : "") + (world ? qsTr("Their world is open to you") : f.presence === "playing" ? (f.playing ? qsTr("Playing %1").arg(f.playing) : qsTr("Playing now")) : f.presence === "offline" ? qsTr("Offline") : qsTr("Online")),
                    icon: "user-round", image: f.avatar, keys: "", verb: world ? qsTr("Join") : verbOpen, altVerb: world ? qsTr("Show their profile") : pack ? qsTr("See the pack they play") : chats ? qsTr("Message") : "",
                    run: world ? () => Friends.join(f.userId) : profile, alt: world ? profile : pack ? () => Together.openPack({ pack: pack }) : chats ? () => Chat.open(f.userId) : null
                })
            }
            add(7, qsTr("Friends"), 4, rows)
        }

        // Others this PC knows: met in a game, also by the name they had then, or followed. From three letters on.
        const met = typed && People.available && text.length >= 3 && words.length === 1
            ? People.known(text, 8).filter(p => !Friends.all.some(f => String(f.userId).replace(/-/g, "") === p.id) && !Friends.hidesPlayer(dashed(p.id))).slice(0, 4) : []
        add(8, qsTr("Players"), 4, met.map((p, i) => ({
            s: Math.max(0, rank(p.name.toLowerCase(), words, p.was.toLowerCase())) - 10 - i, title: p.name,
            hint: p.was.length > 0 ? qsTr("Was called %1, played with you %2").arg(p.was).arg(Format.agoInside(p.met)) : p.follows ? qsTr("You follow them") : qsTr("Played with you %1").arg(Format.agoInside(p.met)),
            icon: "user-round", image: "", keys: "", verb: verbOpen, altVerb: "", run: () => People.open(p.id, p.name), alt: null
        })))

        // A slip of one letter is forgiven only when nothing at all was found as typed: "folers"
        // has no other reading, but "cozy" with a cozy modpack in the library is not "copy".
        if (typed && groups.length === 0 && available("settings"))
            add(5, qsTr("Settings"), 6, settingRows(true))

        groups.sort((a, b) => typed && a.best !== b.best ? b.best - a.best : a.order - b.order)
        const out = []
        // A pasted link, file or code: what it is for comes first, before anything it happens to match.
        const offers = typed ? WayIn.offers(text) : []
        const offered = offers.map(o => ({ s: 1000, section: pasted ? qsTr("Pasted") : qsTr("Import"), title: o.title, hint: o.hint, icon: o.icon, image: "", keys: "", verb: verbRun, altVerb: "",
                       run: () => WayIn.act(text, o.key), alt: null }))
        // One word that could be a player's name: found when it is chosen, never while it is typed. "Basalt_Bee" is also
        // what a share code looks like, so both are offered, and what comes first is how it got here: codes are pasted.
        const player = typed && /^[A-Za-z0-9_]{3,16}$/.test(text.trim()) && ![...Friends.all, ...met].some(f => f.name.toLowerCase() === text.trim().toLowerCase())
        const wayInLast = player && !pasted
        if (!wayInLast)
            offered.forEach(o => out.push(o))
        for (const g of groups) {
            for (const r of g.rows)
                out.push(r)
        }

        if (player)
            out.push({ s: 0, section: qsTr("Players"), title: qsTr("Find the player %1").arg(text.trim()), hint: qsTr("In all of Minecraft"), icon: "user-round", image: "", keys: "", verb: verbSearch, altVerb: "", run: () => People.lookUp(text.trim()), alt: null })
        if (wayInLast)
            offered.forEach(o => out.push(o))

        // Always last, whatever else matched: the same words, looked for among what can be installed.
        if (typed && available("discover") && offers.length === 0) {
            const shown = text.length > 28 ? text.slice(0, 27) + "\u2026" : text
            out.push({ s: 0, section: qsTr("Discover"), title: qsTr("Find mods called \"%1\"").arg(shown), hint: "", icon: "puzzle", image: "", keys: "", verb: verbSearch, altVerb: "", run: () => commander.navigate("discover", { type: "mod", query: text }), alt: null })
            out.push({ s: 0, section: qsTr("Discover"), title: qsTr("Find modpacks called \"%1\"").arg(shown), hint: "", icon: "compass", image: "", keys: "", verb: verbSearch, altVerb: "", run: () => commander.navigate("discover", { type: "modpack", query: text }), alt: null })
        }

        let h = 12
        for (let i = 0; i < out.length; i++)
            h += i === 0 || out[i - 1].section !== out[i].section ? 70 : 44
        listHeight = out.length > 0 ? h : 220
        results = out
        list.currentIndex = 0
        list.positionViewAtBeginning()
    }

    // Up and Down go round the ends; Tab jumps to the first row of the next kind.
    function step(by) {
        const n = results.length
        if (n === 0)
            return
        list.currentIndex = (list.currentIndex + by + n) % n
    }

    function stepGroup(by) {
        const n = results.length
        if (n === 0)
            return
        let i = list.currentIndex
        const here = results[i].section
        if (by > 0) {
            while (i < n && results[i].section === here)
                i++
            if (i >= n)
                i = 0
        } else {
            // To the top of this kind, or from there to the top of the one before.
            let top = i
            while (top > 0 && results[top - 1].section === here)
                top--
            if (top < i) {
                i = top
            } else {
                i = top === 0 ? n - 1 : top - 1
                const before = results[i].section
                while (i > 0 && results[i - 1].section === before)
                    i--
            }
        }
        list.currentIndex = i
    }
    // For scripted runs: the average cost, in milliseconds, of working out the results for each
    // of `texts`, `runs` times over. The list that shows them is not part of it.
    function bench(texts, runs) {
        buildIndex()
        const saved = input.text
        const per = []
        for (const text of texts) {
            input.text = text
            const t0 = Date.now()
            for (let i = 0; i < runs; i++)
                refresh()
            per.push({ text: text, ms: (Date.now() - t0) / runs })
        }
        input.text = saved
        refresh()
        return per
    }

    function runCurrent(alternate) {
        const r = results[list.currentIndex]
        if (!r)
            return
        // Something found by typing counts as a search for the play statistics.
        Together.searched("palette", "", input.text)
        close()
        if (alternate && r.alt)
            r.alt()
        else
            r.run()
    }

    // Opens it. A warm-up in progress is cut short first.
    function summon() {
        if (warming) {
            warming = false
            close()
            Qt.callLater(open)
            return
        }
        open()
    }

    // Shows it once where nobody can see it, so the first real opening finds the
    // items built and the shadow drawn. Meant for a quiet moment after start.
    function warm() {
        if (warmed || visible)
            return
        warmed = true
        buildIndex()
        readSettings()
        Palette.refresh()
        input.clear()
        refresh()
        warming = true
        open()
        warmDone.restart()
    }

    Timer {
        id: warmDone
        interval: 140
        onTriggered: {
            if (commander.warming)
                commander.close()
        }
    }
    // The warm-up ends only once the popup is really gone. Ending it at close()
    // put the fading popup and its scrim in the middle of the window for a moment.
    onClosed: warming = false

    parent: T.Overlay.overlay
    readonly property real top: Math.max(48, Math.round(parent.height * 0.14))
    x: warming ? -width - 100 : Math.round((parent.width - width) / 2)
    y: top
    width: Math.min(620, parent.width - 48)
    // Never taller than the room under it, however many results there are.
    implicitHeight: Math.max(160, Math.min(63 + listHeight + 8, parent.height - top - 24))
    modal: !warming
    focus: !warming
    padding: 0
    closePolicy: warming ? T.Popup.NoAutoClose : T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside

    onAboutToShow: {
        if (warming)
            return
        input.clear()
        buildIndex()
        readSettings()
        Palette.refresh()
        refresh()
        input.forceActiveFocus()
    }

    // What is inside the instances is read off the main thread when the palette opens.
    // When that brings something new, an open palette with text in it looks again. Nothing was
    // typed for that, so a row somebody has already gone down to stays the one in hand.
    Connections {
        target: Palette
        function onChanged() {
            if (!commander.visible || commander.warming || input.text.length === 0)
                return
            const held = list.currentIndex > 0 ? commander.rowKey(commander.results[list.currentIndex]) : ""
            commander.refresh()
            const at = held.length > 0 ? commander.results.findIndex(r => commander.rowKey(r) === held) : -1
            if (at > 0) {
                list.currentIndex = at
                list.positionViewAtIndex(at, ListView.Contain)
            }
        }
    }

    enter: PopupEnter {}
    exit: DialogExit {}

    T.Overlay.modal: Rectangle {
        color: Theme.scrim

        Behavior on opacity {
            NumberAnimation { duration: Theme.fast }
        }
    }

    background: Item {
        SoftShadow {
            anchors.fill: panel
            offset.y: 24
            radius: panel.radius
            blur: 60
            color: Theme.shadowHigh
        }
        Rectangle {
            id: panel
            anchors.fill: parent
            radius: Theme.radiusXl
            color: Theme.surface
            border.width: 1
            border.color: Theme.lineStrong
        }
    }

    contentItem: Item {
        Icon {
            x: 20
            y: 22
            name: "search"
            size: 18
            color: Theme.textMuted
        }
        TextInput {
            id: input
            objectName: "paletteInput"
            x: 52
            y: 0
            width: parent.width - 72
            height: 62
            verticalAlignment: TextInput.AlignVCenter
            color: Theme.text
            selectionColor: Theme.alpha(Theme.accent, 0.4)
            selectedTextColor: Theme.text
            font.family: Theme.fontUi
            font.pixelSize: 16
            clip: true
            onTextEdited: commander.refresh()
            property int before: 0
            onTextChanged: {
                if (length > before + 2)
                    commander.pasted = true
                else if (length <= 2)
                    commander.pasted = false
                before = length
            }

            Accessible.role: Accessible.EditableText
            Accessible.name: qsTr("Search or run a command")

            // With a controller: A runs the lit row, up and down move it, LB and RB go a group
            // at a time, and X brings up the keyboard to type.
            property bool padPicks: true
            function padShoulder(step) {
                commander.stepGroup(step)
                return true
            }

            Keys.onDownPressed: commander.step(1)
            Keys.onUpPressed: commander.step(-1)
            Keys.onTabPressed: commander.stepGroup(1)
            Keys.onBacktabPressed: commander.stepGroup(-1)
            Keys.onReturnPressed: event => commander.runCurrent(event.modifiers & Qt.ControlModifier)
            Keys.onEnterPressed: event => commander.runCurrent(event.modifiers & Qt.ControlModifier)
            Keys.onPressed: event => {
                // A page at a time, and straight to either end. Home and End stay with
                // the text while there is any.
                const page = Math.max(1, Math.floor(list.height / 44) - 1)
                if (event.key === Qt.Key_PageDown)
                    list.currentIndex = Math.min(commander.results.length - 1, list.currentIndex + page)
                else if (event.key === Qt.Key_PageUp)
                    list.currentIndex = Math.max(0, list.currentIndex - page)
                else if (event.key === Qt.Key_Home && input.text.length === 0)
                    list.currentIndex = 0
                else if (event.key === Qt.Key_End && input.text.length === 0)
                    list.currentIndex = Math.max(0, commander.results.length - 1)
                else
                    return
                event.accepted = true
            }

            Label {
                visible: input.text.length === 0
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                text: qsTr("Search instances, worlds, servers, mods, settings and actions")
                font.pixelSize: 16
                color: Theme.textDim
            }
        }
        Rectangle {
            y: 62
            width: parent.width
            height: 1
            color: Theme.line
        }

        ListView {
            id: list
            y: 63
            width: parent.width
            height: parent.height - 63
            clip: true
            model: commander.results
            topMargin: 6
            bottomMargin: 6
            highlightMoveDuration: 0
            boundsBehavior: Flickable.StopAtBounds

            Accessible.role: Accessible.List
            Accessible.name: qsTr("Results")

            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: row

                required property var modelData
                required property int index

                readonly property bool current: ListView.isCurrentItem
                readonly property bool firstOfSection: index === 0 || commander.results[index - 1].section !== modelData.section

                width: list.width
                height: firstOfSection ? 70 : 44

                Label {
                    visible: row.firstOfSection
                    x: 20
                    y: 8
                    text: row.modelData.section
                    role: "group"
                    color: Theme.textMuted
                }

                Rectangle {
                    x: 8
                    y: row.firstOfSection ? 26 : 0
                    width: parent.width - 16
                    height: 44
                    radius: Theme.radius
                    color: row.current ? Theme.hover : "transparent"

                    Accessible.role: Accessible.ListItem
                    Accessible.name: row.modelData.title
                    Accessible.description: row.modelData.hint
                    Accessible.selected: row.current
                    Accessible.onPressAction: {
                        list.currentIndex = row.index
                        commander.runCurrent(false)
                    }

                    HoverHandler {
                        onPointChanged: if (hovered) list.currentIndex = row.index
                    }
                    TapHandler {
                        onTapped: {
                            list.currentIndex = row.index
                            commander.runCurrent(false)
                        }
                    }

                    Rectangle {
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: 28
                        height: 28
                        radius: 7
                        color: row.modelData.image !== "" ? Theme.sunken : "transparent"

                        Image {
                            visible: row.modelData.image !== ""
                            anchors.fill: parent
                            anchors.margins: 3
                            source: row.modelData.image
                            sourceSize: Qt.size(48, 48)
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                        }
                        Icon {
                            visible: row.modelData.image === ""
                            anchors.centerIn: parent
                            name: row.modelData.icon
                            size: 16
                            color: row.current ? Theme.text : Theme.textMuted
                        }
                    }
                    Label {
                        id: titleLabel
                        x: 50
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, parent.width - 190)
                        text: row.modelData.title
                        role: "strong"
                    }
                    Label {
                        anchors.left: titleLabel.right
                        anchors.leftMargin: 10
                        anchors.right: keysLabel.left
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.modelData.hint
                        role: "small"
                        color: Theme.textDim
                    }
                    Label {
                        id: keysLabel
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        // The row in hand says what choosing it does. No key names: shortcuts are not printed anywhere.
                        text: row.current ? row.modelData.verb : ""
                        role: "small"
                        color: row.current ? Theme.textMuted : Theme.textDim
                    }
                }
            }
        }

        EmptyState {
            visible: commander.results.length === 0
            y: 63
            width: parent.width
            height: parent.height - 63
            iconName: "search-x"
            quiet: true
            title: qsTr("No matches")
            detail: qsTr("No results. Try fewer letters, or the start of a word.")
        }
    }
}
