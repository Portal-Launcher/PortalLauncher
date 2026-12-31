import QtQuick
import Portal
import Portal.Backend

import "SettingsLayout.js" as Layout
import "SettingsSections.js" as SettingsSections
import "SettingsText.js" as SettingsText

// The settings page proper: a section list on the left, the open section on the
// right. Changes apply as they are made. The search field and the Changed filter
// look through all sections and list what they find one section after another.
//
// A section is built when it is first opened: until then it holds its place with
// an estimated height and a skeleton. Built sections stay built. Nothing is built
// in idle time, so a page the shell warms costs only what is in view. A search
// reads what each section holds from an index of their files (Settings.paneIndex)
// and builds only the sections that have something it is looking for.
FocusScope {
    id: page

    // The SettingsPage that loaded this body.
    required property Item host

    signal navigate(string page, var args)
    signal backRequested()

    // Where the page was asked for last: a section key, or text for the search field.
    readonly property string section: host.section
    readonly property string query: host.query

    // Scripted lab runs poke backend state through this. The launcher never sets it.
    readonly property var labCommand: host.labCommand

    readonly property int gutter: Layout.gutter
    readonly property bool narrow: Layout.narrow(width)
    readonly property int railWidth: Layout.railWidth(width, rail.wanted)
    readonly property int railGap: Layout.railGap(width)
    readonly property real columnX: Layout.columnX(width, rail.wanted)
    readonly property real columnWidth: Layout.columnWidth(width, rail.wanted)
    // The capitals of a section's name start level with those of the page's own.
    readonly property int topPad: 20

    // estimate is the height of the section at the widest column, used until it is built.
    // Performance is all about the runtime boost, Sync about settings sync and Portal account about the account service. Each is left out
    // while its backend is not part of the build; both answers are fixed for the run, so the list is made once.
    readonly property var sections: allSections.filter(s => (s.key !== "performance" || Runtime.available === true) && (s.key !== "sync" || Settings.syncAvailable))
    readonly property var allSections: SettingsSections.all()

    // One entry per section: the slot that holds it, built or not.
    property var panes: []
    // The open section, and while a filter is on, the one at the top of the results.
    property int open: 0
    property int seen: 0
    readonly property int current: SettingsUi.filtering ? seen : open
    property int pinned: -1
    // Set by anything that needs every section: a search, a filter, a jump.
    property bool eager: false
    property int builtCount: 0
    property int slotCount: 0
    // Nothing near the view is left to build, so the builder waits for the view to move. Without
    // this it looked for work 33 times a second for as long as Settings was open.
    property bool buildIdle: false
    property double lastScrollAt: 0
    // Where the rail jump started, and how far along it is.
    property real jumpFrom: 0
    property real jumpT: 0

    readonly property bool allLoaded: builtCount >= sections.length
    // A section the filter wants that is still being built.
    readonly property bool pending: panes.some(slot => slot && slot.wanted && !slot.built)

    // What each section holds, by index into `sections`: { text, keys }, or null where it could not be read.
    property var paneWords: null
    readonly property var changedAll: Settings.changedKeys.concat(Settings.more ? Settings.more.changedKeys : [])

    function ensureIndex() {
        if (paneWords !== null)
            return
        const urls = sections.map(s => String(Qt.resolvedUrl(s.source)))
        const raw = Settings.paneIndex(urls)
        paneWords = urls.map(url => raw[url] ?? null)
    }

    // Whether a section that is not built yet has anything the filter wants. A section
    // the index knows nothing about is built to find out.
    function mayShow(i) {
        const entry = paneWords ? paneWords[i] : null
        if (!entry)
            return true
        if (SettingsUi.searching) {
            // What the ranking over every pane's rows found here, the rows below the cut left out.
            const best = (SettingsUi.rank.sections ?? {})[sections[i].key] ?? 0
            if (best <= 0 || best < SettingsUi.floor)
                return false
        }
        if (SettingsUi.changedOnly && !entry.keys.some(key => changedAll.indexOf(key) >= 0))
            return false
        return true
    }

    // How many values differ from the default in a section that is not built yet.
    function changedIn(i) {
        const entry = paneWords ? paneWords[i] : null
        return entry ? entry.keys.filter(key => changedAll.indexOf(key) >= 0).length : 0
    }
    readonly property int totalShown: panes.reduce((sum, pane) => sum + (pane && pane.item ? pane.item.shownCount : 0), 0)
    readonly property int totalChanged: panes.reduce((sum, pane, i) => sum + (pane && pane.item ? pane.item.changedCount : changedIn(i)), 0)

    function focusSearch() {
        search.forceActiveFocus()
        search.selectAll()
    }

    // LB and RB on a controller: the page goes to the section before or after the open
    // one, and the keyboard with it. On the section list it stays on the list; in the
    // column it lands on the first control of that section, once the section is built.
    property int padWants: -1
    property bool padJump: false

    // The section the keyboard is in, else the one in view.
    function sectionOfFocus() {
        // LB or RB is still on its way to a section: the next press goes on from there.
        if (padWants >= 0)
            return padWants
        for (let p = Window.activeFocusItem; p; p = p.parent) {
            const i = panes.indexOf(p)
            if (i >= 0)
                return i
            const entry = rail.entryIndex(p)
            if (entry >= 0)
                return entry
        }
        return current
    }

    function padShoulder(step) {
        const at = order.indexOf(sectionOfFocus())
        let to = -1
        for (let i = at + step; i >= 0 && i < order.length; i += step) {
            // Every section is there to go to unless a search hides it.
            const slot = panes[order[i]]
            if (!SettingsUi.filtering || (slot && slot.wanted)) {
                to = order[i]
                break
            }
        }
        if (to < 0)
            return true
        const item = Window.activeFocusItem
        let onRail = false
        for (let p = item; p; p = p.parent) {
            if (p === rail) {
                onRail = true
                break
            }
        }
        jumpTo(to, true)
        padJump = jumpAnim.running
        if (onRail) {
            rail.focusAt(to, step)
            return true
        }
        // The keyboard goes once the page has landed: on the way, a section far from the view
        // draws nothing and nothing in it can take the keyboard.
        padWants = to
        if (!jumpAnim.running)
            Qt.callLater(focusSection, to)
        return true
    }

    // The first control in a section, in the order the section lays them out.
    function firstStop(node) {
        if (!node || !node.visible || !node.enabled)
            return null
        if (node.activeFocusOnTab === true && node.width > 0 && node.height > 0)
            return node
        const kids = node.children
        for (let i = 0; i < kids.length; i++) {
            const found = firstStop(kids[i])
            if (found)
                return found
        }
        return null
    }

    function focusSection(index) {
        const slot = panes[index]
        // Not made or built yet: it takes the keyboard once it is (onBuiltChanged).
        if (!slot || !slot.built) {
            padWants = index
            return
        }
        const first = firstStop(slot)
        if (first) {
            padWants = -1
            padTries = 0
            first.forceActiveFocus(Qt.TabFocusReason)
            return
        }
        if (padTries < 8) {
            padWants = index
            padTries++
            padRetry.restart()
            return
        }
        // Nothing in it takes the keyboard: the section list does, on that section.
        padWants = -1
        padTries = 0
        rail.focusAt(index, 1)
    }
    property int padTries: 0
    property Timer padRetry: Timer {
        interval: 32
        onTriggered: if (page.padWants >= 0) page.focusSection(page.padWants)
    }

    function indexOfKey(key) {
        for (let i = 0; i < sections.length; i++) {
            if (sections[i].key === SettingsSections.now(key))
                return i
        }
        return -1
    }

    // Where a section starts, worked out from the heights above it so it is right
    // before the column has laid itself out.
    function slotTop(index) {
        let y = 0
        for (const i of order) {
            if (i === index)
                break
            const slot = panes[i]
            if (slot && slot.wanted)
                y += slot.height + stack.spacing
        }
        return y
    }

    // The sections in the order they stand on the page: as written, or best answer first while
    // a search is on. Indexes into `sections`.
    property var order: sections.map((s, i) => i)
    // Where the page was before a search began, to go back to when it is cleared.
    property real scrollBeforeSearch: 0
    // Set while the page grows back after a search, so the place it was at is kept as it does.
    property real restoring: -1
    Timer {
        id: restoreDone
        interval: 400
        onTriggered: page.restoring = -1
    }

    function arrangeSections() {
        const natural = sections.map((s, i) => i)
        const scores = SettingsUi.rank.sections ?? {}
        const next = SettingsUi.searching ? SettingsUi.ranked(natural, i => scores[sections[i].key] ?? -1) : natural
        const slots = []
        for (const child of stack.children) {
            if (child.isPaneSlot)
                slots.push(child)
        }
        if (slots.length === next.length)
            SettingsUi.restack(slots, next.map(i => panes[i]))
        order = next
    }

    // Every row a search shows, in the order it shows them: the sections in their order,
    // the rows of each in theirs.
    function resultRows() {
        let out = []
        for (const i of order) {
            const slot = panes[i]
            if (slot && slot.built && slot.wanted)
                out = out.concat(slot.item.shownRows())
        }
        return out
    }

    // Enter in the search field: the keyboard goes to the best answer.
    function openTop() {
        const rows = resultRows()
        if (rows.length > 0)
            rows[0].takeResultFocus()
    }

    Connections {
        target: SettingsUi
        function onRankSerialChanged() {
            // The best answer goes to the top, and the page with it.
            Qt.callLater(() => {
                page.arrangeSections()
                jump.stop()
                jumpAnim.stop()
                scroller.contentY = 0
                page.pinned = -1
                page.updateCurrent()
            })
        }
        // The Changed filter begins at its top, and leaving it goes back to where the page was.
        function onChangedOnlyChanged() {
            if (SettingsUi.searching)
                return
            if (SettingsUi.changedOnly) {
                page.scrollBeforeSearch = scroller.contentY
                scroller.contentY = 0
                page.updateCurrent()
            } else {
                page.backToPlace()
            }
        }
        function onSearchingChanged() {
            if (SettingsUi.searching)
                return
            // Back to the page as it was before the search, where it was. The rows come back in
            // the same moment, but the column measures itself only before the next frame, so the
            // place is set now, before it is long enough to hold it, and once more after.
            page.arrangeSections()
            if (SettingsUi.changedOnly)
                scroller.contentY = 0
            else
                page.backToPlace()
        }
        function onStepResult(from, step) {
            const rows = page.resultRows()
            const at = rows.indexOf(from)
            const to = at + step
            if (to < 0)
                search.forceActiveFocus()
            else if (to < rows.length)
                rows[to].takeResultFocus()
        }
        function onLeaveResults() {
            search.forceActiveFocus()
        }
    }

    // To where the page was before a search or the Changed filter began.
    function backToPlace() {
        jump.stop()
        jumpAnim.stop()
        scroller.contentY = scrollBeforeSearch
        restoring = scrollBeforeSearch
        restoreDone.restart()
    }

    function jumpTarget() {
        if (!panes[pinned])
            return scroller.contentY
        return Math.max(0, slotTop(pinned))
    }

    function jumpTo(index, animated) {
        const pane = panes[index]
        if (!pane)
            return
        jump.stop()
        jumpAnim.stop()
        wheel.glide.stop()
        padJump = false
        padWants = -1
        pane.load = true
        // One section at a time: the page turns to it, at its top.
        if (!SettingsUi.filtering) {
            const turns = open !== index
            open = index
            restoring = -1
            pinned = -1
            scroller.contentY = 0
            if (turns && animated && !Theme.reduceMotion)
                arrive.restart()
            return
        }
        pinned = index
        seen = index
        const target = jumpTarget()
        if (!animated || Theme.reduceMotion || Math.abs(target - scroller.contentY) < 2) {
            scroller.contentY = target
            pinned = -1
            return
        }
        jumpFrom = scroller.contentY
        jumpT = 0
        jumpAnim.restart()
    }

    onJumpTChanged: {
        if (pinned >= 0 && jumpAnim.running)
            scroller.contentY = jumpFrom + (jumpTarget() - jumpFrom) * jumpT
    }

    // Builds the next section that is wanted: the open one, and while a filter is
    // on, every section it wants, the ones in view first.
    // One at a time, so no frame has more than a slice of a section to build.
    function buildNext() {
        const top = scroller.contentY
        const h = scroller.height
        const calm = SettingsUi.filtering
        let best = null
        let bestScore = Infinity
        for (const slot of panes) {
            if (!slot)
                continue
            if (slot.loading)
                return
            if (slot.load || !slot.wanted)
                continue
            const near = slot.y < top + h * 1.25 && slot.y + slot.height > top - h * 0.25
            if (!near && !calm)
                continue
            const score = Math.abs(slot.y + slot.height / 2 - (top + h / 2)) + (near ? 0 : 100000)
            if (score < bestScore) {
                bestScore = score
                best = slot
            }
        }
        if (best)
            best.load = true
        else
            buildIdle = true
    }

    // Called whenever what is wanted or in view can have changed: the builder looks again.
    function lookAgain() {
        buildIdle = false
    }
    onOpenChanged: lookAgain()

    function updateCurrent() {
        if (pinned >= 0 || !SettingsUi.filtering)
            return
        const line = scroller.contentY + 96
        let found = -1
        for (const i of order) {
            const pane = panes[i]
            if (!pane || !pane.wanted)
                continue
            if (found < 0 || pane.y <= line)
                found = i
        }
        if (found >= 0)
            seen = found
    }

    // A row that a search found while Advanced settings was off: switch it on,
    // drop the filter, and bring the row into view where it lives.
    property Item rowToShow: null

    function showRow(row) {
        rowToShow = row
        SettingsUi.setAdvanced(true)
        for (let p = row.parent; p; p = p.parent) {
            const at = panes.indexOf(p)
            if (at >= 0)
                open = at
        }
        search.clear()
        SettingsUi.changedOnly = false
        showTimer.restart()
    }

    function scrollToRow() {
        const row = rowToShow
        rowToShow = null
        if (!row)
            return
        const top = row.mapToItem(stack, 0, 0).y + stack.y
        const limit = Math.max(0, scroller.contentHeight - scroller.height)
        const to = Math.max(0, Math.min(limit, top - Math.round(scroller.height * 0.3)))
        jump.stop()
        jumpAnim.stop()
        wheel.glide.stop()
        pinned = -1
        if (Theme.reduceMotion || Math.abs(to - scroller.contentY) < 2) {
            scroller.contentY = to
        } else {
            jump.from = scroller.contentY
            jump.to = to
            jump.start()
        }
        row.flash()
        updateCurrent()
    }

    // Keeps the control that has keyboard focus on screen. Anything that draws a
    // focus ring says so through `visualFocus`, lists inside a row included.
    function followFocus() {
        const item = Window.activeFocusItem
        if (!item || item.visualFocus !== true)
            return
        let target = item
        let inside = false
        for (let p = item; p; p = p.parent) {
            if (p.isSettingRow)
                target = p
            if (p === stack) {
                inside = true
                break
            }
        }
        if (!inside)
            return
        // A jump to a section is on its way there; it looks again when it lands.
        if (jumpAnim.running)
            return
        // A row that fills most of the view (a list of instances): follow the control itself.
        if (target !== item && target.height > scroller.height * 0.6)
            target = item
        const top = target.mapToItem(stack, 0, 0).y + stack.y
        const bottom = top + target.height
        const limit = Math.max(0, scroller.contentHeight - scroller.height)
        let to = scroller.contentY
        if (top < scroller.contentY + 20)
            to = top - 40
        else if (bottom > scroller.contentY + scroller.height - 20)
            to = bottom - scroller.height + 40
        to = Math.max(0, Math.min(limit, to))
        if (Math.abs(to - scroller.contentY) < 1)
            return
        jump.stop()
        wheel.glide.stop()
        if (Theme.reduceMotion) {
            scroller.contentY = to
            return
        }
        jump.from = scroller.contentY
        jump.to = to
        jump.start()
    }

    // The values behind the page as text, so a scripted run can change one, start the
    // launcher again and see that it is still there, and what the window was handed.
    function probeValues() {
        const keys = ["language", "updateChannel", "doubleClickAction", "closeWhenGameStarts", "theme", "accent", "uiScale", "appliedUiScale",
                      "reduceMotion", "snow", "libraryView", "sidebarCollapsed", "memoryMb", "windowMode", "windowWidth", "windowHeight", "javaAutomatic",
                      "javaOverride", "consoleMode", "discordPresence", "discordApplicationId", "discordDetail", "showPlaying", "tellWorldMods", "followServers", "optimizeResourcePacks",
                      "updateState", "updateVersion", "updateError", "autoUpdate", "systemMemoryMb", "recommendedMinMb", "recommendedMaxMb"]
        const values = {}
        for (const key of keys)
            values[key] = String(Settings[key])
        values.changedKeys = Settings.changedKeys.join(",")
        values.moreChanged = Settings.more ? Settings.more.changedKeys.join(",") : ""
        values.folders = Settings.instanceFolders.map(f => f.path + (f.primary ? " (default)" : "") + " " + f.instanceCount).join(" | ")
        values.languages = Settings.languages.length
        values.overrides = Object.keys(Settings.overrides).map(key => key + "=" + Settings.overrides[key].length).join(" ")
        values.has = Object.keys(Settings.has).filter(key => Settings.has[key] === true).join(",")
        return {
            settings: values,
            look: { dark: Theme.dark, accent: String(Theme.accent), reduceMotion: Theme.reduceMotion, devicePixelRatio: Screen.devicePixelRatio },
            accounts: { count: Accounts.count, signInState: Accounts.signInState, signInCode: Accounts.signInCode, signInError: Accounts.signInError,
                        modrinth: Accounts.modrinthSignedIn },
            storage: { scanning: Storage.scanning, scannedAt: Storage.scannedAt, totalBytes: Storage.totalBytes,
                       parts: Storage.parts.map(p => p.key + "=" + p.bytes).join(" "),
                       caches: Storage.caches.map(c => c.key + "=" + c.bytes).join(" "),
                       instances: Storage.instances.length, pending: Storage.instances.filter(r => r.pending).length,
                       biggest: Storage.instances.length > 0 ? Storage.instances[0].name + "=" + Storage.instances[0].bytes : "",
                       stale: Storage.staleInstances.length, archives: Storage.archives.map(a => a.archiveId + "=" + a.bytes).join(" "),
                       backups: Storage.backupCount + "/" + Storage.backupsBytes, working: Object.keys(Storage.working).join(","),
                       storeState: Storage.storeState, sharing: JSON.stringify(Storage.sharing), fileCheck: JSON.stringify(Storage.fileCheck) }
        }
    }

    // What the page says about itself, for scripted runs: where it is scrolled,
    // what has the keyboard and whether that is in view, and how tall each
    // section really is next to its estimate.
    function probe() {
        const item = Window.activeFocusItem
        let focus = null
        if (item) {
            let inside = false
            for (let p = item; p; p = p.parent) {
                if (p === stack) {
                    inside = true
                    break
                }
            }
            const y = item.mapToItem(scroller, 0, 0).y
            focus = { name: item.objectName, kind: String(item).split("_")[0].split("(")[0], inside: inside, y: Math.round(y),
                      bottom: Math.round(y + item.height), inView: y >= -1 && y + item.height <= scroller.height + 1 }
        }
        return {
            backend: probeValues(),
            asked: { section: section, waiting: wantedSection, slots: slotCount, built: builtCount, contentHeight: Math.round(scroller.contentHeight) },
            contentY: Math.round(scroller.contentY),
            viewHeight: Math.round(scroller.height),
            current: sections[current] ? sections[current].key : "",
            advanced: SettingsUi.advanced,
            shown: totalShown,
            focus: focus,
            sections: panes.map((slot, i) => ({ key: sections[i].key, height: Math.round(slot ? slot.height : 0), estimate: sections[i].estimate, built: slot ? slot.built : false }))
        }
    }

    // The page may have been asked for a section or a search before this existed.
    // The sections arrive a moment after the body, so a jump waits for all of them.
    property string wantedSection: ""
    property string wantedRow: ""

    Component.onCompleted: {
        // The section list marks sections with changed values before they are built.
        Qt.callLater(ensureIndex)
        if (query.length > 0)
            search.text = query
        wantedSection = section
        wantedRow = host.row
        // The slots can all be there before this runs; then nothing else would start the jump.
        goToWanted()
    }

    onSlotCountChanged: goToWanted()

    function goToWanted() {
        if (slotCount === sections.length && wantedSection.length > 0) {
            const index = indexOfKey(wantedSection)
            wantedSection = ""
            if (index >= 0)
                jumpTo(index, false)
            rowWait.at = wantedRow.length > 0 && !landing.running ? index : -1
            rowWait.tries = 0
        }
    }

    function arrive() {
        leadTo(section, query, host.row)
    }

    // A search or the Changed filter that is still on would keep the section off the page. It goes first,
    // and with it the wish to be back where the page was before that search.
    function leadTo(section, query, row) {
        const filtered = SettingsUi.filtering
        landing.stop()
        rowWait.at = -1
        SettingsUi.changedOnly = false
        search.text = query
        if (section.length === 0)
            return
        wantedSection = section
        wantedRow = row
        restoring = -1
        restoreDone.stop()
        if (!filtered || SettingsUi.filtering) {
            goToWanted()
            return
        }
        landing.section = section
        landing.restart()
        // After the page has put itself back in order (onRankSerialChanged), and once more when the rows have settled.
        Qt.callLater(goToWanted)
    }

    Timer {
        id: landing
        property string section: ""
        interval: Theme.normal + 140
        onTriggered: {
            // Somebody is looking for something by now.
            if (SettingsUi.filtering)
                return
            page.wantedSection = section
            page.goToWanted()
        }
    }

    // A row can be shown once its section is built and nothing near it is being built any more.
    Timer {
        id: rowWait
        property int at: -1
        property int tries: 0
        interval: 60
        repeat: true
        running: at >= 0
        onTriggered: {
            const slot = page.panes[at]
            // On a slow PC the section itself can take many seconds; what is near it is not waited for that long.
            const there = slot && slot.built
            if (!(there && (page.buildIdle || page.allLoaded)) && ++tries < (there ? 60 : 500))
                return
            const row = slot && slot.built && slot.item.rowOf ? slot.item.rowOf(page.wantedRow) : null
            at = -1
            if (!row)
                return
            page.rowToShow = row
            page.scrollToRow()
        }
    }

    // Text typed while the page was still being built.
    function startSearch(text) {
        search.forceActiveFocus()
        search.text = text
        search.cursorPosition = text.length
    }
    onLabCommandChanged: {
        const c = labCommand
        if (!c)
            return
        // Looked up when asked for: the sync backend is not part of every build.
        const targets = { settings: () => Settings, more: () => Settings.more, sync: () => SettingsSync, storage: () => Storage, runtime: () => Runtime, accounts: () => Accounts, ui: () => SettingsUi }
        const target = targets[c.target]()
        if (c.call)
            target[c.call].apply(target, c.args || [])
        else
            target[c.name] = c.value
    }

    Component.onDestruction: {
        SettingsUi.query = ""
        SettingsUi.changedOnly = false
    }

    // Ctrl+F belongs to this page while it is open; elsewhere it goes to the library.
    Keys.onShortcutOverride: event => {
        event.accepted = (event.key === Qt.Key_F && (event.modifiers & Qt.ControlModifier))
            || (event.matches(StandardKey.Undo) && SettingsUi.undoAction !== null)
    }
    Keys.onPressed: event => {
        if (event.key === Qt.Key_F && (event.modifiers & Qt.ControlModifier)) {
            focusSearch()
            event.accepted = true
        } else if (event.matches(StandardKey.Undo) && SettingsUi.undoAction !== null) {
            SettingsUi.takeUndo()
            event.accepted = true
        } else if (event.key === Qt.Key_Escape && event.modifiers === Qt.NoModifier) {
            // A search or the Changed filter goes first; with neither, Escape leaves the page.
            if (search.text.length > 0 || SettingsUi.changedOnly) {
                search.clear()
                SettingsUi.changedOnly = false
                search.forceActiveFocus()
            } else {
                page.backRequested()
            }
            event.accepted = true
        } else if (event.text.length === 1 && event.text.charCodeAt(0) > 32 && event.text.charCodeAt(0) !== 127 && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) {
            // Typing anywhere on the page starts a search.
            search.forceActiveFocus()
            search.insert(search.length, event.text)
            event.accepted = true
        }
    }

    Connections {
        target: SettingsUi
        function onFilteringChanged() {
            page.lookAgain()
        }
    }

    Connections {
        target: page.Window.window
        function onActiveFocusItemChanged() {
            Qt.callLater(page.followFocus)
        }
    }

    Connections {
        target: SettingsUi
        function onOpenInstance(instanceId) {
            // From a list of instances that set their own value: land on that row of the instance's Settings tab.
            page.navigate("instance", SettingsUi.landKey.length > 0 ? { id: instanceId, tab: "settings" } : { id: instanceId })
        }
        function onOpenSection(key) {
            const index = page.indexOfKey(key)
            if (index < 0)
                return
            if (SettingsUi.filtering)
                page.leadTo(key, "", "")
            else
                page.jumpTo(index, true)
        }
    }

    // Left: search and sections. The page title belongs to SettingsPage.
    SearchField {
        id: search
        objectName: "settingsSearch"
        x: page.gutter
        y: 86
        width: page.railWidth
        // The short word where the long one would be cut.
        placeholderText: rail.lengthOf(qsTr("Search settings")) > width - 64 ? qsTr("Search") : qsTr("Search settings")
        onTextChanged: {
            page.ensureIndex()
            if (!SettingsUi.changedOnly && SettingsUi.query.trim().length === 0 && text.trim().length > 0)
                page.scrollBeforeSearch = scroller.contentY
            Together.searched("settings", SettingsUi.query, text)
            SettingsUi.query = text
        }
        // Enter goes to the best answer, Down to the first of the results; with no search, Down goes to the sections.
        Keys.onReturnPressed: {
            SettingsUi.settleNow()
            Qt.callLater(page.openTop)
        }
        Keys.onEnterPressed: {
            SettingsUi.settleNow()
            Qt.callLater(page.openTop)
        }
        Keys.onDownPressed: {
            if (SettingsUi.searching)
                page.openTop()
            else
                rail.focusCurrent()
        }
    }

    SettingsRail {
        id: rail
        x: page.gutter
        y: 136
        width: page.railWidth
        sections: page.sections
        panes: page.panes
        current: page.current
        best: SettingsUi.bestSection
        // Room is kept under the list for the Changed chip and the Advanced settings switch.
        room: Layout.railRoom(page.height)
        changedIn: i => page.changedIn(i)
        onPicked: index => page.jumpTo(index, true)
    }

    Loader {
        id: changedChip
        x: page.gutter
        y: rail.y + rail.height + 14
        active: page.totalChanged > 0 || SettingsUi.changedOnly
        source: active ? "SettingsChangedChip.qml" : ""
        onLoaded: {
            item.total = Qt.binding(() => page.totalChanged)
            item.clicked.connect(page.ensureIndex)
        }
    }

    // The one switch for the rows only a guide asks for. It keeps to the bottom of
    // the window, and gives way when the window is too short for the list above it.
    Rectangle {
        x: page.gutter
        y: advancedSwitch.y - 9
        width: page.railWidth
        height: 1
        color: Theme.line
    }
    SettingsAdvancedSwitch {
        id: advancedSwitch
        // A short window keeps the switch to one line, so the list above it still fits.
        explain: page.height >= 640
        x: page.gutter
        y: Math.max(rail.y + rail.height + (changedChip.active ? 56 : 18), page.height - height - (explain ? 18 : 10))
        width: page.railWidth
    }

    Connections {
        target: SettingsUi
        function onShowRow(row) {
            page.showRow(row)
        }
        function onFollowRow(row) {
            follow.row = row
            follow.restart()
        }
    }
    Timer {
        id: follow
        property Item row: null
        interval: Theme.normal + 140
        onTriggered: {
            const it = row
            row = null
            if (!it || !it.visible)
                return
            const top = it.mapToItem(scroller, 0, 0).y
            if (top >= 0 && top + it.height <= scroller.height)
                return
            page.rowToShow = it
            page.scrollToRow()
        }
    }

    // After the filter has gone and the rows have settled where they belong.
    Timer {
        id: showTimer
        interval: Theme.normal + 140
        onTriggered: page.scrollToRow()
    }

    // Right: the open section, or what a filter found, section after section
    Flickable {
        id: scroller
        objectName: "settingsScroll"
        x: page.columnX - 16
        width: page.width - x
        height: page.height
        clip: true
        contentWidth: width
        contentHeight: stack.y + stack.height + 48
        boundsBehavior: Flickable.StopAtBounds
        onContentYChanged: {
            page.lastScrollAt = Date.now()
            page.updateCurrent()
            page.lookAgain()
        }
        onHeightChanged: page.lookAgain()
        onContentHeightChanged: {
            if (page.restoring >= 0)
                contentY = Math.max(0, Math.min(page.restoring, contentHeight - height))
            page.updateCurrent()
        }

        SmoothWheel {
            id: wheel
            flickable: scroller
            onGlidingChanged: {
                if (gliding) {
                    landing.stop()
                    jump.stop()
                    jumpAnim.stop()
                    page.pinned = -1
                }
            }
        }

        ScrollBar.vertical: ScrollBar {}

        NumberAnimation {
            id: jump
            target: scroller
            property: "contentY"
            duration: Theme.glide
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Theme.emphasized
            onStopped: {
                page.pinned = -1
                page.updateCurrent()
            }
        }

        NumberAnimation {
            id: jumpAnim
            target: page
            property: "jumpT"
            from: 0
            to: 1
            duration: Theme.glide
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Theme.emphasized
            onFinished: {
                if (page.pinned >= 0)
                    scroller.contentY = page.jumpTarget()
                page.pinned = -1
                page.updateCurrent()
                // LB or RB: the keyboard goes to the section the page landed on.
                if (page.padWants >= 0)
                    page.focusSection(page.padWants)
                if (page.padJump) {
                    page.padJump = false
                    page.followFocus()
                }
            }
        }

        NumberAnimation {
            id: arrive
            target: stack
            property: "opacity"
            from: 0.2
            to: 1
            duration: Theme.normal
            easing.type: Easing.OutCubic
        }

        Column {
            id: stack
            x: 16
            y: page.topPad
            width: page.columnWidth
            spacing: 44

            // What the filter found, in place of a page header.
            Loader {
                active: SettingsUi.filtering
                visible: active && page.totalShown > 0
                width: parent.width
                height: visible ? 22 : 0
                source: active ? "SettingsFilterHeader.qml" : ""
                onLoaded: {
                    item.shown = Qt.binding(() => page.totalShown)
                    item.clearRequested.connect(() => {
                        search.clear()
                        SettingsUi.changedOnly = false
                    })
                }
            }

            // A search that is still waiting for sections to be built.
            Label {
                visible: SettingsUi.filtering && page.pending && page.totalShown === 0
                width: parent.width
                text: qsTr("Looking through every section")
                color: Theme.textMuted
            }

            Repeater {
                id: paneRepeater
                model: page.sections

                Item {
                    id: slot

                    readonly property bool isPaneSlot: true
                    required property var modelData
                    required property int index

                    // Set to start building the section.
                    property bool load: false
                    readonly property alias item: pane.item
                    readonly property bool built: pane.status === Loader.Ready
                    readonly property bool loading: pane.status === Loader.Loading
                    property real lastHeight: -1
                    readonly property bool near: y < scroller.contentY + scroller.height * 1.5 && y + height > scroller.contentY - scroller.height * 0.5

                    width: stack.width
                    height: built ? pane.item.height : modelData.estimate
                    // Whether the section has a place on the page. `visible` cannot be asked that:
                    // it is false for everything while the page itself is out of sight, and a
                    // jump that is asked for before the page is shown would land at the top.
                    readonly property bool wanted: !SettingsUi.filtering ? page.open === index : built ? pane.item.wanted : page.mayShow(index)
                    visible: wanted

                    onBuiltChanged: {
                        if (built) {
                            page.builtCount++
                            if (item.navigate)
                                item.navigate.connect(page.navigate)
                        }
                        // LB or RB asked for this section before it was built.
                        if (built && page.padWants === index)
                            Qt.callLater(page.focusSection, index)
                    }
                    onYChanged: {
                        page.updateCurrent()
                        page.lookAgain()
                    }
                    // A section above the view that changes height must not push what is in view.
                    onHeightChanged: {
                        const delta = lastHeight < 0 ? 0 : height - lastHeight
                        lastHeight = height
                        if (delta !== 0 && wanted && SettingsUi.filtering && !jumpAnim.running && y + height - delta <= scroller.contentY)
                            scroller.contentY += delta
                        page.updateCurrent()
                    }

                    Loader {
                        id: pane
                        width: parent.width
                        active: slot.load
                        asynchronous: true
                        source: slot.modelData.source
                        // Half built, its rows still lie anywhere: a press on the placeholder must not reach one.
                        enabled: status === Loader.Ready
                        onLoaded: page.lookAgain()
                    }

                    // Holds the place until the section is built.
                    Loader {
                        width: parent.width
                        height: parent.height
                        active: !slot.built && slot.wanted && slot.near
                        source: active ? "SettingsSkeleton.qml" : ""
                        onLoaded: item.title = slot.modelData.title
                    }
                }

                // The slots arrive one by one while the body is being built.
                onItemAdded: (index, item) => {
                    const next = page.panes.slice()
                    next[index] = item
                    page.panes = next
                    page.slotCount++
                }
            }

            Timer {
                interval: 30
                repeat: true
                running: page.slotCount === page.sections.length && page.builtCount < page.sections.length && page.visible && !page.buildIdle
                onTriggered: page.buildNext()
            }
        }
    }

    // The search reads every pane's file and takes each row's words apart the first time it
    // runs. Done once in a quiet moment after the page opens, so the first letter typed
    // only has to rank.
    Timer {
        property bool done: false
        interval: 900
        running: page.visible && !done && Settings.searchRank !== undefined
        onTriggered: {
            done = true
            Settings.searchRank(SettingsUi.searchSections, "warm")
        }
    }

    // Only built once a search or filter comes up empty.
    Loader {
        x: scroller.x + 16
        width: page.columnWidth
        height: page.height
        active: SettingsUi.filtering && !page.pending && page.totalShown === 0
        source: active ? "SettingsNoResults.qml" : ""
        onLoaded: {
            item.clearRequested.connect(() => {
                search.clear()
                SettingsUi.changedOnly = false
            })
            // The nearest setting is searched for by its name, so it shows in its place with the others.
            item.nearestRequested.connect(label => {
                search.text = label
                search.forceActiveFocus()
                search.cursorPosition = label.length
            })
        }
    }

    // While something changed here waits for Portal's next start: at the foot of the
    // column on every section, so it is seen wherever the change was made, and lifted
    // above the Undo bar while that is open.
    Loader {
        id: restartNotice
        x: scroller.x + 16 + page.columnWidth - width
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 22 + (SettingsUi.undoText.length > 0 ? 58 : 0)
        z: 4
        active: SettingsUi.restartKeys.length > 0
        source: active ? "SettingsRestartNotice.qml" : ""
        onLoaded: item.maxWidth = Qt.binding(() => page.columnWidth)

        Behavior on anchors.bottomMargin {
            NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }

    // Built when the first undo is offered.
    Loader {
        x: scroller.x + 16 + Math.round((page.columnWidth - width) / 2)
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 22
        z: 5
        active: SettingsUi.undoSerial > 0
        source: active ? "SettingsUndoBar.qml" : ""
    }
}
