import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords
import "../discover/reviews"

// Mods, resource packs, shader packs and data packs in one list.
FocusScope {
    id: tab

    property var host: null
    readonly property var inst: host.instance
    readonly property var content: host.detail.content
    // What a crash on this PC says about a mod, by its file. Read once for the whole list.
    readonly property var stopped: host.detail.health.modCrashes
    readonly property real scrollY: list.visible ? list.contentY - list.originY + list.topMargin : 0

    // The toolbar grows by a strip while updates are waiting, and the list starts below it.
    readonly property int barHeight: 102 + (updates.shown ? (updates.plain ? 40 : 54) : 0)
    // How tall a row is: the two densities, kept between runs like the way of grouping.
    property bool compact: Library.pref("content.compact", false) === true
    readonly property int rowHeight: compact ? 34 : 64
    // The file whose details are open under its row; one at a time.
    property string openId: ""
    // What the sort is by decides which fact gets the spare column.
    readonly property string metric: view.sort === "added" || view.sort === "size" || view.sort === "updated" ? view.sort : ""
    readonly property var kindWords: ({
        "mod": { count: n => qsTr("%Ln mods", "", n), search: qsTr("Search mods") },
        "resourcepack": { count: n => qsTr("%Ln resource packs", "", n), search: qsTr("Search resource packs") },
        "shaderpack": { count: n => qsTr("%Ln shader packs", "", n), search: qsTr("Search shader packs") },
        "datapack": { count: n => qsTr("%Ln data packs", "", n), search: qsTr("Search data packs") }
    })

    // Set by the page once the tab is finished. A tab is built in the background, a little at a
    // time; the list gets its rows only after that, because rows that leave while one of them is
    // half made (the page moved to another instance) would be torn out from under it.
    property bool built: false

    // Selection is by file, so it survives sorting and filtering.
    property var selection: ({})
    property int selectionCount: 0
    property int cursor: -1
    property int anchorIndex: -1
    // A controller has no Ctrl or Shift. "Select more" in a row's menu starts picking: from then
    // until the selection is cleared, the arrows move without changing it and Return adds or
    // takes away the row, the way a plain click does while something is picked.
    property bool picking: false
    // The files the cursor and the anchor are on. Rows come and go under them while files are
    // added, removed or swapped by an update; the indexes are found again from these.
    property string cursorId: ""
    property string anchorId: ""
    onCursorChanged: cursorId = cursor >= 0 && cursor < view.count ? view.itemAt(cursor).fileId : ""
    onAnchorIndexChanged: anchorId = anchorIndex >= 0 && anchorIndex < view.count ? view.itemAt(anchorIndex).fileId : ""

    function selectedItems() {
        return content.items.filter(it => selection[it.fileId] === true)
    }

    // What a key or a menu acts on: the selection, or the row the cursor is on when nothing is selected.
    function actionItems() {
        if (selectionCount > 0)
            return selectedItems()
        const at = view.itemAt(cursor)
        return at ? [at] : []
    }

    // The files the row menu, and the tag dialog opened from a menu, are for. Kept by id from the moment
    // the menu opens: the list goes on changing under it, and the cursor with it.
    property var acting: []

    function actingItems() {
        return acting.map(id => content.byId(id)).filter(it => it !== null)
    }

    function setCompact(on) {
        compact = on
        Library.setPref("content.compact", on)
    }

    function setGrouping(key) {
        view.groupBy = key
        Library.setPref("content.groupBy." + view.kind, key)
    }

    function setSort(key) {
        view.sort = key
        Library.setPref("content.sort." + view.kind, key)
    }

    // Each kind keeps its own order and headings: resource packs are read in the game's order, mods by name.
    function recallView() {
        const kind = view.kind
        view.sort = Library.pref("content.sort." + kind, kind === "resourcepack" && content.orderKnown ? "order" : "name")
        // On and off is a heading any kind can go under; the others only make sense for mods.
        const grouping = Library.pref("content.groupBy." + kind, "")
        view.groupBy = grouping === "enabled" || (kind === "mod" && (grouping !== "origin" || content.originKnown)) ? grouping : ""
    }

    function toggleOpen(index) {
        const it = view.itemAt(index)
        if (!it)
            return
        list.forceActiveFocus()
        cursor = index
        anchorIndex = index
        openId = openId === it.fileId ? "" : it.fileId
    }

    // Goes to another file of the list (a mod this one needs, say) and opens it.
    function reveal(fileId) {
        const target = content.byId(fileId)
        if (!target)
            return
        if (view.rowOf(target) < 0) {
            search.clear()
            view.filter = "all"
        }
        Qt.callLater(() => {
            const at = view.rowOf(target)
            if (at < 0)
                return
            cursor = at
            anchorIndex = at
            openId = fileId
            list.positionViewAtIndex(at, ListView.Center)
        })
    }

    // A change to many files at once is announced with a way to take it back. `message` is asked once
    // it is made: a file another program has open stays as it was, which the backend says itself.
    function withUndo(action, message) {
        const before = content.history.length > 0 ? content.history[0].changeId : ""
        action()
        const after = content.history.length > 0 ? content.history[0].changeId : ""
        if (after !== "" && after !== before)
            host.offerUndo(message(), () => keepScroll(() => content.undo(after)))
    }

    function switchMany(items, on) {
        const asked = items.filter(it => it.enabled !== on)
        if (asked.length === 0)
            return
        withUndo(() => content.setEnabled(asked, on), () => {
            const moved = asked.filter(it => it.enabled === on)
            const what = moved.length === 1 ? moved[0].name : qsTr("%Ln files", "", moved.length)
            return on ? qsTr("Turned on %1").arg(what) : qsTr("Turned off %1").arg(what)
        })
    }

    function addDropped(urls) {
        // The backend says so itself then, and one message is enough.
        const refused = inst !== null && (inst.running || inst.launching)
        const taken = content.addFiles(urls, view.kind)
        if (taken > 0) {
            const changeId = content.history[0].changeId
            host.offerUndo(qsTr("Added %Ln files", "", taken), () => keepScroll(() => content.undo(changeId)))
        } else if (!refused) {
            App.toast("info", qsTr("Nothing was added"), view.kind === "mod" ? qsTr("Mods are .jar files. Files that are already here are left as they are.")
                                                                             : qsTr("Packs are .zip files. Files that are already here are left as they are."))
        }
    }

    function setSelection(next) {
        selection = next
        selectionCount = Object.keys(next).length
        if (selectionCount === 0)
            picking = false
    }

    function pickMore(index) {
        const key = view.itemAt(index).fileId
        if (selection[key] !== true)
            toggle(index)
        picking = true
    }

    function clearSelection() {
        setSelection({})
    }

    function selectOnly(index) {
        const next = {}
        next[view.itemAt(index).fileId] = true
        setSelection(next)
        cursor = index
        anchorIndex = index
    }

    function toggle(index) {
        const next = Object.assign({}, selection)
        const key = view.itemAt(index).fileId
        if (next[key])
            delete next[key]
        else
            next[key] = true
        setSelection(next)
        cursor = index
        anchorIndex = index
    }

    function selectRange(from, to) {
        const next = {}
        for (let i = Math.min(from, to); i <= Math.max(from, to); i++)
            next[view.itemAt(i).fileId] = true
        setSelection(next)
        cursor = to
    }

    function selectAll() {
        const next = {}
        for (let i = 0; i < view.count; i++)
            next[view.itemAt(i).fileId] = true
        setSelection(next)
    }

    function pick(index, modifiers) {
        list.forceActiveFocus()
        if (modifiers & Qt.ShiftModifier)
            selectRange(anchorIndex >= 0 ? anchorIndex : index, index)
        else if (modifiers & Qt.ControlModifier)
            toggle(index)
        else
            selectOnly(index)
    }

    function moveCursor(delta, extend) {
        if (view.count === 0)
            return
        const to = Math.max(0, Math.min(view.count - 1, (cursor < 0 ? (delta > 0 ? -1 : 0) : cursor) + delta))
        if (extend)
            selectRange(anchorIndex >= 0 ? anchorIndex : to, to)
        else if (picking)
            cursor = to
        else
            selectOnly(to)
        list.positionViewAtIndex(to, ListView.Contain)
        // Rows hide under the pinned toolbar; nudge so the cursor clears it.
        const at = list.itemAtIndex(to)
        const top = list.contentY + tab.host.inset + tab.barHeight
        if (at && at.y < top)
            list.contentY = at.y - tab.host.inset - tab.barHeight
    }

    // Changes that add or remove rows rebuild the list; keep the scroll position.
    function keepScroll(action) {
        const y = list.contentY
        action()
        list.contentY = Math.max(list.originY - list.topMargin, Math.min(y, list.originY + list.contentHeight - list.height + list.bottomMargin))
    }

    function removeSelected() {
        removeFiles(actionItems())
    }

    function removeFiles(items) {
        if (items.length === 0)
            return
        const asked = items.map(it => ({ id: it.fileId, name: it.name }))
        const about = items.length === 1 ? worthAsking(items[0]) : null
        // Nothing went (the game is open, or no file could be moved): the selection stays and nothing is offered.
        withUndo(() => keepScroll(() => content.remove(items)), () => {
            const gone = asked.filter(f => content.byId(f.id) === null)
            clearSelection()
            if (about && gone.length === 1)
                host.askAfterUndo(about)
            return gone.length === 1 ? qsTr("Removed %1").arg(gone[0].name) : qsTr("Removed %Ln files", "", gone.length)
        })
    }

    // Somebody who takes out one mod they played with has an opinion about it, and knows it best right now. Not about a
    // helper, not about one they rated, and once a day at most.
    function worthAsking(it) {
        if (!Reviews.thumbs || !it.favoriteKey || !it.enabled || it.neededByCount > 0 || !Library.mayAsk("removed"))
            return null
        const hit = { id: it.favoriteKey, type: it.kind === "shaderpack" ? "shader" : it.kind }
        return hit.type !== "datapack" && !(Reviews.mine(hit).answer > 0) && Reviews.played(hit).left === 0 ? { hit: hit, name: it.name } : null
    }

    // The keyboard inside the open row's details (its links, chips and buttons): Up and Down walk
    // through them in the order Tab takes and out at either end (see walk in
    // InstanceContentDetail); Escape goes back to the row.
    function backToRow(from) {
        if (from)
            from.focus = false
        list.forceActiveFocus(Qt.TabFocusReason)
    }
    function leaveDetails(down) {
        backToRow(list.Window.activeFocusItem)
        if (down && cursor < view.count - 1)
            moveCursor(1, false)
    }
    function detailKey(event, from) {
        if (event.key !== Qt.Key_Escape)
            return false
        backToRow(from)
        return true
    }
    // Keeps an item of a row in sight, clear of the pinned toolbar and the selection bar.
    function bringIntoView(item) {
        const p = item.mapToItem(list.contentItem, 0, 0)
        const top = list.contentY + tab.host.inset + tab.barHeight + 8
        const bottom = list.contentY + list.height - (bulk.shown ? 80 : 12)
        let y = list.contentY
        if (p.y < top)
            y -= top - p.y
        else if (p.y + item.height > bottom)
            y += p.y + item.height - bottom
        list.contentY = Math.max(list.originY - list.topMargin, Math.min(y, list.originY + list.contentHeight + list.bottomMargin - list.height))
    }

    function showMenu(index, item, x, y) {
        // The menu speaks for the selection when the row is part of one, and for the row alone otherwise.
        if (selection[view.itemAt(index).fileId] !== true)
            clearSelection()
        cursor = index
        rowMenu.target = view.itemAt(index)
        rowMenu.targetId = rowMenu.target.fileId
        acting = actionItems().map(it => it.fileId)
        rowMenu.popup(item, x, y)
    }

    // A Repeater inside a Menu cannot follow a list that changes while the menu exists,
    // so menus that list loadouts or groups are filled each time they open.
    // make(entry) gives the properties of one item.
    function addFavorites() {
        if (tab.inst)
            tab.host.navigate("discover", { type: "favorites", instanceId: tab.inst.instanceId, addFavorites: true })
    }

    function fillMenu(menu, list, make, whenEmpty) {
        while (menu.dynamic > 0) {
            menu.takeItem(0).destroy()
            menu.dynamic--
        }
        for (let i = 0; i < list.length; i++)
            menu.insertItem(i, menuEntry.createObject(null, make(list[i])))
        menu.dynamic = list.length
        if (list.length === 0 && whenEmpty) {
            menu.insertItem(0, menuEntry.createObject(null, whenEmpty))
            menu.dynamic = 1
        }
    }

    function changeVersion(item) {
        versionDialog.show(item)
    }

    function openModSettings(modId) {
        modSettingsDialog.active = true
        modSettingsDialog.item.show(tab.inst.name, modId)
    }

    function sectionTitle(key) {
        switch (view.groupBy) {
        case "origin": return key === "pack" ? qsTr("From the pack") : qsTr("Added by you")
        case "source": return key === "modrinth" ? "Modrinth" : key === "curseforge" ? "CurseForge" : qsTr("Files added by hand")
        case "enabled": return key === "on" ? qsTr("On") : qsTr("Off")
        default: return key.length > 0 ? key : qsTr("No tag")
        }
    }

    function showUpdates() {
        view.kind = "mod"
        view.filter = "updates"
    }

    // Every newer version in one view, the one for `key` in hand.
    function reviewUpdates(key) {
        review.openFor(key)
    }

    function showRun() {
        runView.job = Qt.binding(() => updates.job)
        runView.open()
    }

    // The pack decides its own mods' versions; its update is Discover's, on the pack's own page.
    function updatePack() {
        if (App.pages.indexOf("discover") >= 0 && packNotes.projectKey.length > 0)
            tab.host.navigate("discover", { projectId: packNotes.projectKey, type: "modpack", projectTab: "versions", packInstanceId: tab.inst.instanceId })
        else
            App.openLegacy("updatePack", tab.inst.instanceId)
    }

    // Typing with the list in hand starts a search: no need to find the field first.
    function typeAhead(event) {
        if (event.text.length !== 1 || event.text.charCodeAt(0) <= 32 || event.text.charCodeAt(0) === 127 || (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)))
            return false
        search.forceActiveFocus()
        search.text = search.text + event.text
        return true
    }

    function focusSearch() {
        search.forceActiveFocus()
        search.selectAll()
    }

    function clearFilters() {
        search.clear()
        view.filter = "all"
    }

    function probe() {
        const first = view.itemAt(0)
        const open = openId.length > 0 ? content.byId(openId) : null
        return {
            kind: view.kind,
            shown: view.count,
            all: view.filterCounts.all,
            trouble: view.filterCounts.trouble,
            selected: selectionCount,
            picked: selectedItems().map(it => it.name),
            cursorOn: cursor >= 0 && cursor < view.count ? view.itemAt(cursor).name : "",
            sort: view.sort,
            groupBy: view.groupBy,
            sections: view.sections,
            compact: compact,
            originKnown: content.originKnown,
            orderKnown: content.orderKnown,
            updates: { mode: updates.mode, count: content.updateCount, held: content.heldCount, backend: updates.state.count, state: updates.state.state,
                       job: updates.job ? { phase: updates.job.phase, done: updates.job.doneFiles, failed: updates.job.failedFiles, files: updates.job.files.map(f => f.title + ":" + f.state + (f.problem ? ":" + f.problem : "")) } : null,
                       review: review.visible ? { rows: review.rows.length, chosen: review.chosenKeys.length } : null },
            open: open ? { name: open.name, state: open.state, source: open.source, origin: open.origin, side: open.side, needs: open.needsCount, neededBy: open.neededByCount,
                           elsewhere: open.elsewhere, description: open.description, order: open.order, inUse: open.inUse } : null,
            first: first ? { name: first.name, author: first.author, version: first.version, enabled: first.enabled, fileName: first.fileName } : null
        }
    }

    function lab(c) {
        if (c.what === "select") {
            const next = {}
            for (let i = 0; i < Math.min(c.count, view.count); i++)
                next[view.itemAt(i * (c.step || 1)).fileId] = true
            setSelection(next)
        } else if (c.what === "filter") {
            view.filter = c.name
        } else if (c.what === "group") {
            setGrouping(c.name || "")
        } else if (c.what === "sort") {
            setSort(c.name)
        } else if (c.what === "compact") {
            setCompact(c.on !== false)
        } else if (c.what === "open") {
            const target = c.name ? content.find(c.name) : view.itemAt(c.index || 0)
            if (target)
                reveal(target.fileId)
        } else if (c.what === "close") {
            openId = ""
        } else if (c.what === "drop") {
            addDropped(c.files.map(f => Qt.resolvedUrl("file:///" + f)))
        } else if (c.what === "use") {
            const pack = c.name ? content.find(c.name) : view.itemAt(c.index || 0)
            if (pack)
                content.setInUse(pack, c.on !== false)
        } else if (c.what === "move") {
            const pack = c.name ? content.find(c.name) : view.itemAt(c.index || 0)
            if (pack)
                content.moveInOrder(pack, pack.order + (c.by || 1))
        } else if (c.what === "kind") {
            view.kind = c.name
        } else if (c.what === "history") {
            history.open()
        } else if (c.what === "versions") {
            const target = view.itemAt(c.index || 0)
            if (target)
                versionDialog.show(target)
        } else if (c.what === "menu") {
            const row = view.itemAt(c.index || 0)
            if (row)
                showMenu(c.index || 0, list, tab.host.gutter + 200, tab.host.fullInset + tab.barHeight + 20 + (c.index || 0) * tab.rowHeight)
        } else if (c.what === "pin") {
            // The version list has to have been asked for and answered first (the "versions" step).
            const held = c.name ? content.find(c.name) : view.itemAt(c.index || 0)
            const known = held ? content.versionsFor(held) : []
            const pick = c.current ? known.find(v => v.current) : known[c.depth || 0]
            if (held && pick)
                content.pinTo(held, pick.id)
        } else if (c.what === "enable") {
            const row = view.itemAt(c.index || 0)
            if (row)
                content.setEnabled([row], c.on !== false)
        } else if (c.what === "unpin") {
            const held = c.name ? content.find(c.name) : view.itemAt(c.index || 0)
            if (held)
                content.unpin([held])
        } else if (c.what === "updates") {
            // Straight to the backend, for states a script cannot reach by clicking.
            Updates.lab(c.args || {})
        } else if (c.what === "review") {
            const one = c.name ? content.find(c.name) : null
            reviewUpdates(one ? content.updateKey(one) : "")
        } else if (c.what === "closeReview") {
            review.close()
        } else if (c.what === "reviewKey") {
            if (c.key === "space" && review.current)
                review.toggle(review.current.key)
            else if (c.key === "down")
                review.cursor = Math.min(review.rows.length - 1, review.cursor + 1)
        } else if (c.what === "run") {
            showRun()
        } else if (c.what === "closeRun") {
            runView.close()
        } else if (c.what === "hold") {
            const one = content.find(c.name)
            if (one)
                content.hold([one], c.reason || "")
        } else if (c.what === "skip") {
            const one = content.find(c.name)
            if (one)
                content.skipVersion(one)
        } else if (c.what === "updateNamed") {
            content.update(c.names.map(n => content.find(n)).filter(x => x))
        }
    }

    Component {
        id: menuEntry

        MenuItem {
            property var run: null
            onTriggered: if (run) run()
        }
    }

    // { kind, text }: only what goes by this name, whatever was filtered before.
    function find(what) {
        view.kind = what.kind || "mod"
        view.filter = "all"
        search.text = what.text || ""
    }

    InstanceContentView {
        id: view
        source: tab.content
        search: search.text
        // The cursor stays on its file wherever the file went. One that left the list (a filter
        // let it go) hands the cursor to the row that took its place, as a deletion does.
        onArranged: {
            const at = id => {
                const item = id.length > 0 ? tab.content.byId(id) : null
                return item ? view.rowOf(item) : -1
            }
            // A picked file that went for good is not picked any more, so the count says what is.
            const kept = Object.keys(tab.selection).filter(id => tab.content.byId(id) !== null)
            if (kept.length !== tab.selectionCount) {
                const next = {}
                for (const id of kept)
                    next[id] = true
                tab.setSelection(next)
            }
            const was = tab.cursor
            const cursorAt = at(tab.cursorId)
            tab.anchorIndex = at(tab.anchorId)
            tab.cursor = cursorAt >= 0 || was < 0 || view.count === 0 ? cursorAt : Math.min(was, view.count - 1)
            // The open menu's file may have been swapped for its newer one, or be gone.
            if (rowMenu.visible) {
                rowMenu.target = tab.content.byId(rowMenu.targetId)
                if (rowMenu.target === null)
                    rowMenu.close()
            }
        }
        onKindChanged: {
            tab.openId = ""
            tab.cursor = -1
            tab.anchorIndex = -1
            tab.recallView()
        }
    }
    // Whether the pack's list or the game's order can be read is known a moment after the instance is.
    Connections {
        target: tab.content
        function onFactsChanged() {
            tab.recallView()
        }
        function onInstanceChanged() {
            tab.openId = ""
            tab.cursorId = ""
            tab.anchorId = ""
        }
        // An update swapped a file for its newer one: it is still the same row to whoever had it.
        function onReplaced(from, to) {
            if (tab.selection[from] === true) {
                const next = Object.assign({}, tab.selection)
                delete next[from]
                next[to] = true
                tab.setSelection(next)
            }
            if (tab.acting.indexOf(from) >= 0)
                tab.acting = tab.acting.map(id => id === from ? to : id)
            if (rowMenu.targetId === from)
                rowMenu.targetId = to
            if (tab.openId === from)
                tab.openId = to
            if (tab.cursorId === from)
                tab.cursorId = to
            if (tab.anchorId === from)
                tab.anchorId = to
        }
    }
    Component.onCompleted: recallView()

    Keys.onShortcutOverride: event => event.accepted = (event.key === Qt.Key_F && (event.modifiers & Qt.ControlModifier))
    Keys.onPressed: event => {
        if (event.key === Qt.Key_F && (event.modifiers & Qt.ControlModifier)) {
            focusSearch()
            event.accepted = true
        }
    }

    ListView {
        id: list
        objectName: "contentList"
        anchors.fill: parent
        visible: !tab.content.loading && view.count > 0
        topMargin: tab.host.fullInset + tab.barHeight
        bottomMargin: 28 + (bulk.shown ? 60 : 0)
        model: tab.built ? view : null
        reuseItems: true
        // No rows made ahead of the edge: those are made in the background too, with the same problem.
        // Reused rows keep scrolling cheap without them.
        cacheBuffer: 0
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        keyNavigationEnabled: false
        focus: true

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Content")

        // Coming to the list with the keyboard puts the cursor on the first row in sight, so
        // there is always a row that shows where the keyboard is.
        onActiveFocusChanged: {
            if (!activeFocus || tab.cursor >= 0 || view.count === 0)
                return
            const at = indexAt(tab.host.gutter + 20, contentY + tab.host.inset + tab.barHeight + 20)
            tab.cursor = at >= 0 ? at : 0
            tab.anchorIndex = tab.cursor
        }

        SmoothWheel {
            flickable: list
        }
        ScrollBar.vertical: ScrollBar {
            topPadding: tab.host.inset + tab.barHeight + 3
        }

        Keys.onPressed: event => {
            // From something inside a row (the open details), not the list itself.
            const from = list.Window.activeFocusItem
            if (from && from !== list) {
                event.accepted = tab.detailKey(event, from)
                return
            }
            const shift = event.modifiers & Qt.ShiftModifier
            const page = Math.max(1, Math.floor((list.height - tab.host.inset - tab.barHeight) / tab.rowHeight) - 1)
            switch (event.key) {
            case Qt.Key_Down: {
                // An open row's details come before the next row.
                const slot = !shift && tab.cursor >= 0 ? list.itemAtIndex(tab.cursor) : null
                const first = slot && slot.details ? slot.details.step(null, true) : null
                if (first) {
                    tab.bringIntoView(first)
                    break
                }
                // Off the last row the keyboard moves on, past the list.
                if (tab.cursor >= view.count - 1 && !shift)
                    return
                tab.moveCursor(1, shift)
                break
            }
            case Qt.Key_Up:
                // Off the first row it goes up to the toolbar.
                if (tab.cursor <= 0 && !shift)
                    return
                tab.moveCursor(-1, shift)
                break
            case Qt.Key_PageDown: tab.moveCursor(page, shift); break
            case Qt.Key_PageUp: tab.moveCursor(-page, shift); break
            case Qt.Key_Home: tab.moveCursor(-view.count, shift); break
            case Qt.Key_End: tab.moveCursor(view.count, shift); break
            case Qt.Key_Space: {
                const picked = tab.actionItems()
                if (picked.length > 0)
                    tab.switchMany(picked, !picked.every(it => it.enabled))
                break
            }
            case Qt.Key_Return:
            case Qt.Key_Enter:
                if (tab.cursor < 0)
                    return
                if (event.isAutoRepeat)
                    break
                if (tab.picking)
                    tab.toggle(tab.cursor)
                else
                    tab.toggleOpen(tab.cursor)
                break
            case Qt.Key_Right:
                if (tab.cursor < 0)
                    return
                tab.openId = view.itemAt(tab.cursor).fileId
                break
            case Qt.Key_Left:
                // With nothing open the key goes on to whatever is beside the list.
                if (tab.openId.length === 0)
                    return
                tab.openId = ""
                break
            case Qt.Key_D:
                // Into Favorites, or out of it: the file under the keyboard, when a site lists it.
                if ((event.modifiers & Qt.ControlModifier) && tab.cursor >= 0)
                    Favorites.toggleContent(view.itemAt(tab.cursor))
                else if (!tab.typeAhead(event))
                    return
                break
            case Qt.Key_A:
                if (event.modifiers & Qt.ControlModifier)
                    tab.selectAll()
                else if (!tab.typeAhead(event))
                    return
                break
            case Qt.Key_Delete:
                if (tab.selectionCount === 0 && tab.cursor < 0)
                    return
                tab.removeSelected()
                break
            case Qt.Key_Escape:
                if (tab.selectionCount > 0)
                    tab.clearSelection()
                else if (tab.openId.length > 0)
                    tab.openId = ""
                else
                    return
                break
            case Qt.Key_Menu: {
                if (tab.cursor < 0)
                    return
                // Beside the row the cursor is on, as a right click there would put it.
                const slot = list.itemAtIndex(tab.cursor)
                rowMenu.byKeys = true
                if (slot)
                    tab.showMenu(tab.cursor, slot, tab.host.gutter + 60, Math.min(slot.height, tab.rowHeight))
                else
                    tab.showMenu(tab.cursor, list, tab.host.gutter + 60, tab.host.inset + tab.barHeight + 20)
                break
            }
            default:
                if (!tab.typeAhead(event))
                    return
            }
            event.accepted = true
        }

        section.property: view.groupBy.length > 0 ? "section" : ""
        section.criteria: ViewSection.FullString
        section.delegate: Item {
            id: heading

            required property string section
            // Asked again when the headings change, since the count belongs to them.
            readonly property int size: {
                const all = view.sections
                for (let i = 0; i < all.length; i++) {
                    if (all[i].key === heading.section)
                        return all[i].count
                }
                return 0
            }

            width: list.width
            height: 38

            Row {
                x: tab.host.gutter
                y: 14
                spacing: 8

                Label {
                    text: tab.sectionTitle(heading.section)
                    role: "strong"
                    font.weight: Font.DemiBold
                    color: Theme.textMuted
                }
                Label {
                    text: InstanceWords.count(heading.size)
                    role: "small"
                    tabular: true
                    color: Theme.textDim
                }
            }
            Rectangle {
                x: tab.host.gutter
                y: parent.height - 1
                width: tab.host.usable
                height: 1
                color: Theme.line
            }
        }

        // A list gives its rows no x of their own, so the row sits inside a full width slot.
        delegate: Item {
            id: slot

            required property var modelData
            required property int index
            // The open row's details, for the keyboard to walk into.
            readonly property var details: rowItem.details

            width: list.width
            height: rowItem.implicitHeight

            InstanceContentRow {
                id: rowItem
                x: tab.host.gutter - 10
                width: tab.host.usable + 20
                height: parent.height
                item: slot.modelData
                content: tab.content
                stopped: tab.stopped[slot.modelData.fileId] || ""
                tint: tab.host.tint
                compact: tab.compact
                metric: tab.metric
                showOrigin: view.originVaries && view.groupBy !== "origin"
                expanded: tab.openId === slot.modelData.fileId
                selected: tab.selection[slot.modelData.fileId] === true
                selecting: tab.selectionCount > 0
                current: tab.cursor === slot.index && list.activeFocus
                menuOpen: rowMenu.opened && rowMenu.target === slot.modelData
                onPicked: modifiers => tab.pick(slot.index, modifiers)
                onToggled: tab.toggle(slot.index)
                onExpandRequested: tab.toggleOpen(slot.index)
                onJumpRequested: fileId => tab.reveal(fileId)
                onVersionRequested: tab.changeVersion(slot.modelData)
                modSettings: tab.host.detail.modSettings
                onSettingsRequested: tab.openModSettings(slot.modelData.modId)
                onRemoveRequested: {
                    tab.clearSelection()
                    tab.cursor = slot.index
                    tab.removeSelected()
                }
                onMenuRequested: (x, y) => tab.showMenu(slot.index, rowItem, x, y)
                onDetailsWalked: to => tab.bringIntoView(to)
                onDetailsLeft: down => tab.leaveDetails(down)
                onUpdateRequested: tab.content.update([slot.modelData])
                onSwitched: on => tab.content.setEnabled([slot.modelData], on)
            }
        }
    }

    // Files dragged in from a folder are added to the kind that is showing.
    DropArea {
        id: drop
        anchors.fill: parent
        anchors.topMargin: tab.host.inset
        keys: ["text/uri-list"]
        onDropped: event => {
            if (event.hasUrls) {
                tab.addDropped(event.urls)
                event.accept(Qt.CopyAction)
            }
        }

        Rectangle {
            anchors.fill: parent
            anchors.margins: 16
            anchors.topMargin: tab.barHeight + 8
            visible: drop.containsDrag
            radius: Theme.radiusLg
            color: Theme.alpha(Theme.window, 0.92)
            border.width: 2
            border.color: Theme.alpha(tab.host.tint, 0.7)

            Column {
                anchors.centerIn: parent
                spacing: 8

                Icon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    name: "download"
                    size: 26
                    color: tab.host.tint
                }
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: view.kind === "mod" ? qsTr("Drop to add to the mods") : view.kind === "resourcepack" ? qsTr("Drop to add to the resource packs")
                        : view.kind === "shaderpack" ? qsTr("Drop to add to the shader packs") : qsTr("Drop to add to the data packs")
                    role: "title"
                }
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: view.kind === "mod" ? qsTr(".jar files are copied into this instance") : qsTr(".zip files are copied into this instance")
                    role: "small"
                    color: Theme.textMuted
                }
            }
        }
    }

    // Loading: rows that hold the place of the real ones.
    Column {
        visible: tab.content.loading
        x: tab.host.gutter
        y: tab.host.fullInset + tab.barHeight + 8
        spacing: tab.compact ? 12 : 20

        Repeater {
            model: tab.compact ? 14 : 9

            Row {
                required property int index
                x: 2
                spacing: tab.compact ? 10 : 12
                Skeleton { width: tab.compact ? 22 : 36; height: width; radius: tab.compact ? 6 : 8 }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 7
                    Skeleton { width: 150 + (index * 53) % 130; height: 10 }
                    Skeleton { visible: !tab.compact; width: 220 + (index * 71) % 180; height: 8 }
                }
            }
        }
    }

    // Where the first row goes. A vanilla instance is told why there can be no mods
    // rather than that it has none.
    EmptyList {
        id: noContent
        objectName: "noContent"
        visible: !tab.content.loading && view.count === 0 && view.filterCounts.all === 0
        x: tab.host.gutter
        y: tab.host.fullInset + tab.barHeight + 8
        width: tab.host.usable
        height: stacked ? 150 : 88
        readonly property bool vanilla: view.kind === "mod" && tab.inst !== null && tab.inst.loader === "Vanilla"
        text: {
            if (vanilla)
                return qsTr("Vanilla Minecraft runs no mods")
            return view.kind === "mod" ? qsTr("No mods in this instance") : view.kind === "resourcepack" ? qsTr("No resource packs in this instance")
                 : view.kind === "shaderpack" ? qsTr("No shader packs in this instance") : qsTr("No data packs in this instance")
        }
        detail: {
            if (vanilla)
                return qsTr("Install Fabric, NeoForge, Forge or Quilt first. The worlds stay as they are.")
            if (view.kind === "mod")
                return qsTr("Drop .jar files here, or add them from Modrinth and CurseForge.")
            if (view.kind === "shaderpack")
                return qsTr("Drop a .zip here. Shaders need Iris or OptiFine installed as a mod.")
            return qsTr("Drop a .zip here, or add one from Modrinth and CurseForge.")
        }

        // Add content is already in the bar above. A new instance is where the usual mods go first.
        Button {
            objectName: "emptyAddFavorites"
            visible: !noContent.vanilla && Favorites.count > 0 && App.pages.indexOf("discover") >= 0
            variant: "primary"
            size: "sm"
            iconName: "star-plus"
            text: qsTr("Add your favorites")
            onClicked: tab.addFavorites()
        }
        Button {
            visible: noContent.vanilla
            objectName: "installLoader"
            variant: "primary"
            size: "sm"
            iconName: "puzzle"
            text: qsTr("Install a mod loader")
            onClicked: tab.host.changeGame("loader")
        }
    }

    EmptyState {
        anchors.fill: parent
        anchors.topMargin: tab.host.inset + tab.barHeight
        visible: !tab.content.loading && view.count === 0 && view.filterCounts.all > 0
        quiet: true
        title: search.text.length > 0 ? qsTr("Nothing matches \"%1\"").arg(search.text) : qsTr("Nothing fits this filter")
        detail: search.text.length > 0 ? qsTr("Search looks at names, descriptions, authors, file names and tags.") : ""

        Button {
            iconName: "x"
            text: qsTr("Clear filters")
            onClicked: tab.clearFilters()
        }
    }

    // Pinned toolbar
    Rectangle {
        id: bar
        y: tab.host.inset
        width: parent.width
        height: tab.barHeight
        color: Theme.window

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
            opacity: tab.scrollY > 2 ? 1 : 0

            Behavior on opacity {
                NumberAnimation { duration: Theme.fast }
            }
        }

        // What the line can hold is worked out from the words themselves, in whatever language they are: first the
        // buttons keep only their pictures, the ones used least before Add content, then the tabs lose theirs.
        FontMetrics {
            id: lineMetrics
            font: lineSample.font
        }
        Label {
            id: lineSample
            visible: false
            role: "strong"
            font.weight: Font.DemiBold
        }
        readonly property real kindsWidth: kinds.tabs.reduce((sum, t) => sum + lineMetrics.advanceWidth(t.label) + lineMetrics.advanceWidth(String(t.count ?? "")) + 24 + 15 + 14 + 4, 0)
        // Loadout with its name, and the other buttons as pictures.
        readonly property real buttonsWidth: 38 + (loadoutButton.visible ? loadoutButton.width + 8 : 0) + (favoritesButton.visible ? 38 + 8 : 0) + (rateButton.visible ? 38 + 8 : 0) + 38 + 8
        readonly property real spare: width - 2 * tab.host.gutter + 12 - kindsWidth - buttonsWidth - 20
        readonly property real rateWord: rateButton.visible ? lineMetrics.advanceWidth(qsTr("Rate mods")) + 14 : 0
        readonly property real addWord: lineMetrics.advanceWidth(qsTr("Add content")) + 14
        readonly property real favoritesWord: favoritesButton.visible ? lineMetrics.advanceWidth(qsTr("Add favorites")) + 14 : 0
        readonly property real historyWord: lineMetrics.advanceWidth(qsTr("History")) + 14

        Tabs {
            id: kinds
            pictures: bar.spare >= 0
            ruled: false
            accent: tab.host.tint
            objectName: "contentKinds"
            x: tab.host.gutter
            y: 6
            width: parent.width - 2 * tab.host.gutter
            current: view.kind
            tabs: [
                { key: "mod", label: qsTr("Mods"), icon: "puzzle", count: InstanceWords.count(tab.content.counts.mod) },
                { key: "resourcepack", label: qsTr("Resource packs"), icon: "brush", count: InstanceWords.count(tab.content.counts.resourcepack) },
                { key: "shaderpack", label: qsTr("Shaders"), icon: "sun", count: InstanceWords.count(tab.content.counts.shaderpack) },
                { key: "datapack", label: qsTr("Data packs"), icon: "braces", count: InstanceWords.count(tab.content.counts.datapack) }
            ]
            onPicked: key => {
                tab.clearSelection()
                view.kind = key
                current = Qt.binding(() => view.kind)
            }
        }

        Row {
            anchors.right: parent.right
            anchors.rightMargin: tab.host.gutter
            y: 9
            spacing: 8

            Button {
                id: historyButton
                objectName: "contentHistory"
                variant: "ghost"
                iconName: "history"
                text: bar.spare >= bar.addWord + bar.favoritesWord + bar.rateWord + bar.historyWord ? qsTr("History") : ""
                tip: qsTr("Changes you can undo")
                onClicked: history.open()

                InstanceHistoryPopup {
                    id: history
                    x: historyButton.width - width
                    y: historyButton.height + 6
                    content: tab.content
                    onUndoRequested: changeId => tab.keepScroll(() => tab.content.undo(changeId))
                    onGoBackRequested: snapshot => tab.keepScroll(() => tab.host.goBackToGood(snapshot))
                }
            }
            Button {
                id: loadoutButton
                objectName: "contentLoadout"
                width: Math.min(implicitWidth, 220)
                visible: view.kind === "mod"
                iconName: "layers"
                trailingIconName: "chevron-down"
                text: {
                    const active = tab.content.loadouts.find(l => l.loadoutId === tab.content.activeLoadout)
                    return active ? active.name : qsTr("Custom set")
                }
                tip: qsTr("Loadouts: saved sets of enabled mods")
                onClicked: loadoutMenu.popup(loadoutButton, loadoutButton.width - loadoutMenu.width, loadoutButton.height + 6)

                Menu {
                    id: loadoutMenu
                    property int dynamic: 0
                    width: 280
                    onAboutToShow: tab.fillMenu(loadoutMenu, tab.content.loadouts, l => ({
                        text: l.name,
                        checkable: true,
                        checked: tab.content.activeLoadout === l.loadoutId,
                        run: () => tab.content.applyLoadout(l.loadoutId)
                    }))

                    MenuSeparator {
                        visible: tab.content.loadouts.length > 0
                        height: visible ? implicitHeight : 0
                    }
                    MenuItem {
                        text: qsTr("Save what is on now as a loadout")
                        iconName: "plus"
                        onTriggered: saveLoadout.open()
                    }
                }
            }
            // Every mod on one page, a thumb each. Portal's own answers, so not without the account.
            Button {
                id: rateButton
                objectName: "rateMods"
                visible: Reviews.thumbs && tab.inst !== null && (view.kind === "mod" || view.kind === "") && (tab.content.counts.mod || 0) > 0
                iconName: "thumbs-up"
                text: bar.spare >= bar.addWord + bar.favoritesWord + bar.rateWord ? qsTr("Rate mods") : ""
                tip: qsTr("Say which mods you recommend")
                onClicked: {
                    const pack = tab.inst.pack
                    const key = InstanceWords.packProjectKey(pack)
                    rateDialog.build().begin(key.length > 0 ? { id: key, type: "modpack", title: tab.inst.name, icon: String(tab.inst.icon) } : null, tab.content.items.filter(it => it.kind === "mod"))
                }

                LazyDialog {
                    id: rateDialog
                    dialog: RateModsDialog {}
                }
                // Refused after all: the thumb goes back by itself, and this says why.
                Connections {
                    target: Reviews
                    enabled: tab.visible
                    function onRefused(code, message) { App.toast("error", qsTr("That did not work"), message) }
                }
            }
            // The usual mods in one go: Favorites aimed at this instance, with what fits already worked out.
            Button {
                id: favoritesButton
                objectName: "addFavorites"
                visible: Favorites.count > 0 && App.pages.indexOf("discover") >= 0 && tab.inst !== null
                // A plain star would read as starring this instance; the plus says it adds.
                iconName: "star-plus"
                text: bar.spare >= bar.addWord + bar.favoritesWord ? qsTr("Add favorites") : ""
                tip: qsTr("Add favorites to this instance in one go")
                onClicked: tab.addFavorites()
            }
            Button {
                objectName: "addContent"
                iconName: "plus"
                text: bar.spare >= bar.addWord ? qsTr("Add content") : ""
                tip: qsTr("Browse Modrinth and CurseForge for this instance")
                onClicked: tab.host.addContent(view.kind)
            }
        }

        Row {
            id: filters
            x: tab.host.gutter
            y: 56
            height: 34
            spacing: 8

            SearchField {
                id: search
                objectName: "contentSearch"
                width: tab.width > 940 ? 240 : 190
                placeholderText: tab.kindWords[view.kind].search
                Keys.onDownPressed: {
                    list.forceActiveFocus()
                    tab.moveCursor(1, false)
                }
            }
            Item {
                width: 4
                height: 1
            }
            Repeater {
                model: [
                    { key: "all", label: qsTr("All") },
                    { key: "enabled", label: qsTr("Enabled") },
                    { key: "disabled", label: qsTr("Disabled") },
                    { key: "updates", label: qsTr("Updates") },
                    { key: "trouble", label: qsTr("Problems") }
                ]

                InstanceFilterChip {
                    required property var modelData
                    anchors.verticalCenter: parent.verticalCenter
                    // Nothing wrong, nothing to filter by. It stays while it is the filter that is on.
                    visible: modelData.key !== "trouble" || view.filterCounts.trouble > 0 || view.filter === "trouble"
                    text: modelData.label
                    count: modelData.key === "all" ? -1 : view.filterCounts[modelData.key]
                    checked: view.filter === modelData.key
                    onClicked: {
                        view.filter = modelData.key
                        checked = Qt.binding(() => view.filter === modelData.key)
                    }
                }
            }
        }

        Row {
            anchors.right: parent.right
            anchors.rightMargin: tab.host.gutter
            anchors.verticalCenter: filters.verticalCenter
            spacing: 10

            Label {
                anchors.verticalCenter: parent.verticalCenter
                visible: tab.width > 860 && !tab.content.loading
                text: view.matchCount === view.filterCounts.all ? tab.kindWords[view.kind].count(view.matchCount)
                                                               : qsTr("%1 of %2").arg(InstanceWords.count(view.matchCount)).arg(InstanceWords.count(view.filterCounts.all))
                role: "small"
                tabular: true
                color: Theme.textDim
            }
            Button {
                id: sortButton
                objectName: "contentSort"
                variant: "ghost"
                iconName: "arrow-down-up"
                text: sortMenu.labels[view.sort] || sortMenu.labels.name
                tip: qsTr("Sort by")
                onClicked: sortMenu.popup(sortButton, sortButton.width - sortMenu.width, sortButton.height + 6)

                Menu {
                    id: sortMenu
                    readonly property var labels: ({
                        "name": qsTr("Name"),
                        "order": qsTr("Game order"),
                        "added": qsTr("Recently added"),
                        "updated": qsTr("Recently updated"),
                        "source": qsTr("Source"),
                        "origin": qsTr("Pack or added"),
                        "enabled": qsTr("On first"),
                        "author": qsTr("Author"),
                        "size": qsTr("File size"),
                        "group": qsTr("Tag")
                    })
                    // Only the orders this kind of file can be put in: the game keeps an order for resource
                    // packs alone, and only mods have a site, a pack and tags to go by.
                    readonly property var keys: {
                        const mod = view.kind === "mod"
                        const out = ["name"]
                        if (view.kind === "resourcepack" && tab.content.orderKnown)
                            out.push("order")
                        out.push("added")
                        if (mod)
                            out.push("updated", "source")
                        if (mod && tab.content.originKnown)
                            out.push("origin")
                        out.push("enabled", "author", "size")
                        if (mod)
                            out.push("group")
                        return out
                    }
                    Instantiator {
                        model: sortMenu.keys
                        delegate: MenuItem {
                            required property string modelData
                            text: sortMenu.labels[modelData]
                            checkable: true
                            checked: view.sort === modelData
                            onTriggered: tab.setSort(modelData)
                        }
                        onObjectAdded: (index, object) => sortMenu.insertItem(index, object)
                        onObjectRemoved: (index, object) => sortMenu.removeItem(object)
                    }
                }
            }
            IconButton {
                id: viewButton
                objectName: "contentView"
                iconName: "sliders-horizontal"
                tip: qsTr("Headings and row height")
                active: view.groupBy.length > 0 || tab.compact
                quiet: true
                onClicked: viewMenu.popup(viewButton, viewButton.width - viewMenu.width, viewButton.height + 6)

                Menu {
                    id: viewMenu
                    width: 232

                    MenuItem {
                        text: qsTr("No headings")
                        checkable: true
                        checked: view.groupBy === ""
                        onTriggered: tab.setGrouping("")
                    }
                    MenuItem {
                        visible: view.kind === "mod" && tab.content.originKnown
                        text: qsTr("From the pack, added by you")
                        checkable: true
                        checked: view.groupBy === "origin"
                        onTriggered: tab.setGrouping("origin")
                    }
                    MenuItem {
                        visible: view.kind === "mod"
                        text: qsTr("By source")
                        checkable: true
                        checked: view.groupBy === "source"
                        onTriggered: tab.setGrouping("source")
                    }
                    MenuItem {
                        text: qsTr("On and off")
                        checkable: true
                        checked: view.groupBy === "enabled"
                        onTriggered: tab.setGrouping("enabled")
                    }
                    MenuItem {
                        visible: view.kind === "mod" && tab.content.groups.length > 0
                        text: qsTr("By tag")
                        checkable: true
                        checked: view.groupBy === "group"
                        onTriggered: tab.setGrouping("group")
                    }
                    MenuSeparator {}
                    MenuItem {
                        objectName: "densityComfortable"
                        text: qsTr("Comfortable rows")
                        iconName: "rows-2"
                        checkable: true
                        checked: !tab.compact
                        onTriggered: tab.setCompact(false)
                    }
                    MenuItem {
                        objectName: "densityCompact"
                        text: qsTr("Compact rows")
                        iconName: "rows-3"
                        checkable: true
                        checked: tab.compact
                        onTriggered: tab.setCompact(true)
                    }
                }
            }
        }
    }

    // Where updates stand for this instance, always in the same place above the mods: what is
    // waiting, when it was looked for, a look that is under way or could not be made and why,
    // a run going on, or one that stopped when Portal closed. It belongs to the toolbar and
    // stays put while the list scrolls.
    Item {
        id: updates

        readonly property string instanceId: tab.inst ? tab.inst.instanceId : ""
        readonly property var state: {
            const r = Updates.revision
            return instanceId.length > 0 ? Updates.stateFor(instanceId) : ({})
        }
        readonly property var job: {
            const r = Updates.revision
            return instanceId.length > 0 ? Updates.lastRun(instanceId) : null
        }
        readonly property bool live: job !== null && (job.phase === "working" || job.phase === "queued" || job.phase === "blocked")
        readonly property bool failedRun: job !== null && job.phase === "failed"
        readonly property bool pack: (state.packUpdate || "").length > 0
        readonly property string mode: {
            if (live)
                return "running"
            if (state.unfinished)
                return "unfinished"
            if (failedRun)
                return "failedRun"
            if (pack)
                return "pack"
            if (state.state === "checking")
                return "checking"
            if ((state.state === "failed" || state.state === "waiting") && (state.count || 0) === 0)
                return "failed"
            if ((state.count || 0) > 0)
                return "waiting"
            if (state.state === "ready")
                return "current"
            return "unknown"
        }
        // Nothing to update in an instance with no mods, so no word about updates either.
        readonly property bool shown: view.kind === "mod" && !tab.content.loading && tab.inst !== null && (tab.content.counts.mod || 0) > 0
        // Nothing to do about it: a line of text. Anything that wants an answer gets a plate.
        readonly property bool plain: mode === "current" || mode === "unknown" || mode === "checking"
        readonly property bool reviewing: view.filter === "updates"
        readonly property color tone: mode === "failed" || mode === "failedRun" ? Theme.danger : mode === "current" ? Theme.positive : mode === "unfinished" ? Theme.warning : tab.host.tint

        // "looked 4 minutes ago", "looked just now": always inside a sentence.
        function when(ms) {
            return ms > 0 ? Format.agoInside(ms) : ""
        }

        function sizeText(bytes) {
            if (!bytes || bytes <= 0)
                return qsTr("%1 KB").arg(0)
            if (bytes < 1024 * 1024)
                return qsTr("%1 KB").arg(Math.max(1, Math.round(bytes / 1024)))
            return qsTr("%1 MB").arg(Format.number(bytes / 1024 / 1024, 1))
        }

        objectName: "updatesStrip"
        visible: shown
        x: tab.host.gutter
        y: tab.host.inset + 100
        width: tab.host.usable
        height: plain ? 32 : 46

        Accessible.role: Accessible.StatusBar
        Accessible.name: headline.text + ". " + detailLine.text

        Rectangle {
            visible: !updates.plain
            anchors.fill: parent
            radius: Theme.radius
            color: Theme.alpha(updates.tone, Theme.dark ? 0.1 : 0.08)
        }
        // A run's progress along the foot of the strip.
        Rectangle {
            visible: updates.mode === "running" && updates.job !== null && updates.job.total > 0
            x: 8
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 2
            width: (parent.width - 16) * (updates.job ? updates.job.progress : 0)
            height: 2
            radius: 1
            color: tab.host.tint
        }
        Row {
            x: updates.plain ? 0 : 14
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x * 2 - buttons.width
            spacing: 10

            Item {
                width: 16
                height: 16
                anchors.verticalCenter: parent.verticalCenter

                Loader {
                    anchors.centerIn: parent
                    active: updates.mode === "running" && updates.job !== null && !updates.job.paused && updates.job.waitingFor.length === 0 || updates.mode === "checking"
                    sourceComponent: Spinner {
                        size: 14
                    }
                }
                Icon {
                    anchors.centerIn: parent
                    visible: !(updates.mode === "running" && updates.job !== null && !updates.job.paused && updates.job.waitingFor.length === 0) && updates.mode !== "checking"
                    size: 15
                    color: updates.tone
                    name: updates.mode === "current" ? "check" : updates.mode === "failed" ? (updates.state.problem === "offline" ? "wifi-off" : "circle-alert")
                        : updates.mode === "failedRun" ? "circle-alert" : updates.mode === "unfinished" ? "history" : updates.mode === "pack" ? "package"
                        : updates.mode === "running" ? (updates.job && updates.job.paused ? "circle-pause" : "clock") : updates.mode === "unknown" ? "refresh-cw" : "arrow-up"
                }
            }
            Label {
                id: headline
                anchors.verticalCenter: parent.verticalCenter
                role: "strong"
                text: {
                    const s = updates.state
                    const j = updates.job
                    // The job can leave the queue a moment before the mode hears of it.
                    if (!j && (updates.mode === "running" || updates.mode === "failedRun"))
                        return ""
                    switch (updates.mode) {
                    case "running":
                        if (j.waitingFor === "game")
                            return qsTr("Ready, waiting for the game to close")
                        if (j.waitingFor === "internet")
                            return qsTr("Updates wait for the internet")
                        if (j.phase === "blocked")
                            return qsTr("Waiting for a file from your browser")
                        if (j.paused)
                            return qsTr("Updates paused")
                        if (j.files.some(f => f.state === "placing"))
                            return qsTr("Installing %Ln files", "", j.files.length)
                        {
                            const ready = j.files.filter(f => f.state === "staged" || f.state === "done").length
                            return qsTr("Downloading %1 of %2").arg(Math.min(j.files.length, ready + 1)).arg(j.files.length)
                        }
                    case "unfinished": return qsTr("%Ln updates did not finish", "", s.unfinished.count)
                    case "failedRun": return j.doneFiles > 0 ? qsTr("%1 updated, %2 did not").arg(j.doneFiles).arg(j.failedFiles) : qsTr("Nothing was updated")
                    case "pack": return qsTr("%1 %2 is out").arg(s.packName || qsTr("The pack")).arg(s.packUpdate)
                    case "checking": return qsTr("Checking for updates")
                    case "failed": return qsTr("Could not check for updates")
                    case "waiting": return qsTr("%Ln updates waiting", "", s.count)
                    // Files from neither site were not looked for, so nothing is claimed about them.
                    case "current": return s.untracked > 0 ? qsTr("No updates found") : qsTr("Everything is up to date")
                    }
                    return qsTr("Not checked for updates yet")
                }
            }
            Label {
                id: detailLine
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(0, parent.width - headline.implicitWidth - 36)
                visible: (tab.width > 900 || (updates.mode === "current" && updates.state.untracked > 0)) && text.length > 0
                role: "small"
                tabular: true
                color: Theme.textMuted
                text: {
                    const s = updates.state
                    const j = updates.job
                    // The job can leave the queue a moment before the mode hears of it.
                    if (!j && (updates.mode === "running" || updates.mode === "failedRun"))
                        return ""
                    switch (updates.mode) {
                    case "running": {
                        if (j.waitingFor === "game")
                            return qsTr("Downloaded and checked. They'll be installed when the game closes.")
                        if (j.waitingFor === "internet")
                            return qsTr("They continue when you're back online.")
                        if (j.phase === "blocked" || j.paused)
                            return j.stage
                        const bits = [qsTr("%1 of %2").arg(updates.sizeText(j.received)).arg(updates.sizeText(j.total))]
                        if (j.speed > 1)
                            bits.push(qsTr("%1/s").arg(updates.sizeText(j.speed)))
                        if (j.secondsLeft >= 0)
                            bits.push(j.secondsLeft < 60 ? qsTr("about %1 s left").arg(Math.max(1, j.secondsLeft)) : qsTr("about %1 min left").arg(Math.ceil(j.secondsLeft / 60)))
                        return bits.join(", ")
                    }
                    case "unfinished": return qsTr("Portal closed before they were installed.")
                    case "failedRun": return j.error + "."
                    case "pack": return (s.count || 0) > 0 ? qsTr("Update the pack first, because it sets its mods' versions. %Ln more are for mods you added.", "", s.count)
                                                           : qsTr("Updating the pack also updates its mods.")
                    case "checking": return s.tracked > 0 ? qsTr("Checking %Ln files", "", s.tracked) : ""
                    case "failed": {
                        const again = s.retryAt > Date.now() ? qsTr("Portal tries again at %1.").arg(new Date(s.retryAt).toLocaleTimeString(Qt.locale(), Locale.ShortFormat)) : ""
                        return (s.problemText + " " + again).trim()
                    }
                    case "waiting": {
                        const bits = []
                        if (s.held > 0)
                            bits.push(qsTr("%Ln more pinned", "", s.held))
                        if (s.skipped > 0)
                            bits.push(qsTr("%Ln skipped", "", s.skipped))
                        const stale = s.state === "failed" || s.state === "waiting"
                        if (stale)
                            bits.push(qsTr("as of the last check"))
                        else if (s.checkedAt > 0)
                            bits.push(qsTr("checked %1").arg(updates.when(s.checkedAt)))
                        return bits.join(", ") + (stale ? ". " + s.problemText : "")
                    }
                    case "current": {
                        const bits = []
                        // In a narrow window there is room for what matters most.
                        if (s.checkedAt > 0 && tab.width > 900)
                            bits.push(qsTr("Checked %1.").arg(updates.when(s.checkedAt)))
                        if (s.held > 0)
                            bits.push(qsTr("%Ln pinned.", "", s.held))
                        if (s.untracked > 0)
                            bits.push(qsTr("%Ln files aren't from Modrinth or CurseForge, so Portal can't check them.", "", s.untracked))
                        return bits.join(" ")
                    }
                    }
                    return s.everyHours > 0 ? qsTr("Portal checks every %1 hours.").arg(s.everyHours) : qsTr("Portal only checks when you ask.")
                }
            }
        }
        Row {
            id: buttons
            anchors.right: parent.right
            // A word without a plate ends where the page does.
            anchors.rightMargin: updates.plain ? -10 : 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6

            Button {
                objectName: "updatesDetails"
                visible: updates.mode === "running" || updates.mode === "failedRun"
                size: "sm"
                variant: "ghost"
                iconName: "list-checks"
                text: qsTr("Details")
                onClicked: tab.showRun()
            }
            Button {
                objectName: "updatesRestart"
                readonly property var game: tab.host.instance
                visible: updates.mode === "running" && updates.job !== null && updates.job.waitingFor === "game" && game !== null && game.running
                enabled: visible && !game.closing
                size: "sm"
                variant: "primary"
                iconName: "rotate-ccw"
                text: qsTr("Restart the game")
                onClicked: Library.restart(game)
            }
            Button {
                objectName: "updatesPause"
                visible: updates.mode === "running" && updates.job !== null && updates.job.phase === "working" && updates.job.waitingFor.length === 0
                size: "sm"
                variant: "ghost"
                iconName: updates.job && updates.job.paused ? "play" : "pause"
                text: updates.job && updates.job.paused ? qsTr("Resume") : qsTr("Pause")
                onClicked: updates.job.paused ? Updates.resume(updates.job) : Updates.pause(updates.job)
            }
            Button {
                objectName: "updatesRetry"
                readonly property var failed: updates.mode === "failedRun" && updates.job !== null ? updates.job.files.filter(f => f.state === "failed") : []
                // The one that was kept back goes in with the mod it waits for.
                readonly property bool both: failed.length === 1 && failed[0].both
                // Trying again what was kept back for a reason only comes to the same; the details have the choice.
                visible: both || failed.some(f => f.problem !== "withdrawn" && f.problem !== "unfit" && f.problem !== "reach")
                size: "sm"
                variant: "primary"
                iconName: "rotate-ccw"
                text: both ? failed[0].fixLabel : qsTr("Try again")
                onClicked: both ? Updates.retryFile(updates.job, failed[0].key) : Updates.retryFailed(updates.job)
            }
            IconButton {
                objectName: "updatesDismiss"
                visible: updates.mode === "failedRun"
                extent: 28
                iconSize: 14
                iconName: "x"
                tip: qsTr("Dismiss. Finished updates stay installed. You can undo them in History.")
                onClicked: Discover.dismiss(updates.job)
            }
            Button {
                objectName: "updatesDrop"
                visible: updates.mode === "unfinished"
                size: "sm"
                variant: "ghost"
                text: qsTr("Discard updates")
                onClicked: Updates.dropUnfinished(updates.instanceId)
            }
            Button {
                objectName: "updatesFinish"
                visible: updates.mode === "unfinished"
                size: "sm"
                variant: "primary"
                iconName: "play"
                text: qsTr("Finish updates")
                onClicked: Updates.finishUnfinished(updates.instanceId)
            }
            Button {
                objectName: "updatesPack"
                visible: updates.mode === "pack"
                size: "sm"
                variant: "primary"
                iconName: "arrow-up"
                text: qsTr("Update the pack")
                onClicked: tab.updatePack()
            }
            Button {
                objectName: "reviewUpdates"
                visible: updates.mode === "waiting" || (updates.mode === "pack" && (updates.state.count || 0) > 0)
                size: "sm"
                variant: "ghost"
                text: qsTr("Review")
                onClicked: tab.reviewUpdates("")
            }
            Button {
                objectName: "updateAllMods"
                visible: updates.mode === "waiting"
                size: "sm"
                variant: "primary"
                iconName: "arrow-up"
                text: updates.state.count > 1 ? qsTr("Update all %1").arg(updates.state.count) : qsTr("Update")
                onClicked: tab.content.updateAll()
            }
            Button {
                objectName: "lookNow"
                visible: updates.mode === "current" || updates.mode === "failed" || updates.mode === "unknown"
                enabled: !(updates.mode === "failed" && updates.state.problem === "rateLimited" && updates.state.retryAt > Date.now())
                size: "sm"
                variant: updates.mode === "failed" ? "primary" : "ghost"
                iconName: "refresh-cw"
                text: updates.mode === "failed" ? qsTr("Try again") : qsTr("Check now")
                tip: !enabled ? qsTr("The site is busy. Portal tries again automatically.") : ""
                onClicked: tab.content.check()
            }
        }
    }

    InstancePackNotes {
        id: packNotes
        instance: tab.inst
        // Only its project is read here; the notes themselves are the Overview's.
        active: false
    }

    InstanceContentUpdates {
        id: review
        content: tab.content
        instance: tab.inst
        packVersion: updates.state.packUpdate || ""
        packName: updates.state.packName || ""
        onPackRequested: tab.updatePack()
    }

    InstanceContentRun {
        id: runView
        instance: tab.inst
    }

    // Bulk actions, slides up while anything is selected.
    Item {
        id: bulk

        readonly property bool shown: tab.selectionCount > 0 && list.visible
        readonly property var picked: shown ? tab.selectedItems() : []
        readonly property int updatable: picked.filter(it => it.hasUpdate).length

        objectName: "bulkBar"
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height - (shown ? height + 20 : -12)
        width: bulkRow.implicitWidth + 20
        height: 50
        opacity: shown ? 1 : 0
        visible: opacity > 0

        Behavior on y {
            NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
        Behavior on opacity {
            NumberAnimation { duration: Theme.fast }
        }

        SoftShadow {
            anchors.fill: bulkPanel
            offset.y: 12
            radius: bulkPanel.radius
            blur: 34
            color: Theme.shadow
        }
        Rectangle {
            id: bulkPanel
            anchors.fill: parent
            radius: Theme.radiusLg
            color: Theme.raised
            border.width: 1
            border.color: Theme.lineStrong
        }
        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
        }

        Row {
            id: bulkRow
            anchors.centerIn: parent
            spacing: 4

            Label {
                anchors.verticalCenter: parent.verticalCenter
                leftPadding: 8
                rightPadding: 10
                text: qsTr("%1 selected").arg(InstanceWords.count(tab.selectionCount))
                role: "strong"
                tabular: true
            }
            Button {
                objectName: "bulkEnable"
                variant: "ghost"
                iconName: "toggle-right"
                text: qsTr("Enable")
                onClicked: tab.switchMany(bulk.picked, true)
            }
            Button {
                objectName: "bulkDisable"
                variant: "ghost"
                iconName: "toggle-left"
                text: qsTr("Disable")
                onClicked: tab.switchMany(bulk.picked, false)
            }
            Button {
                variant: "ghost"
                iconName: "arrow-up"
                text: bulk.updatable > 0 ? qsTr("Update %1").arg(bulk.updatable) : qsTr("Update")
                enabled: bulk.updatable > 0
                onClicked: tab.content.update(bulk.picked)
            }
            Button {
                id: groupButton
                visible: view.kind === "mod"
                variant: "ghost"
                iconName: "tag"
                text: qsTr("Tag")
                onClicked: groupMenu.popup(groupButton, 0, -groupMenu.height - 8)

                Menu {
                    id: groupMenu
                    property int dynamic: 0
                    onAboutToShow: tab.fillMenu(groupMenu, tab.content.groups, g => ({
                        text: g,
                        iconName: "tag",
                        run: () => tab.content.setGroup(tab.selectedItems(), g)
                    }))

                    MenuSeparator {}
                    MenuItem {
                        objectName: "newGroup"
                        text: qsTr("New tag...")
                        iconName: "plus"
                        onTriggered: {
                            tab.acting = tab.selectedItems().map(it => it.fileId)
                            newGroup.open()
                        }
                    }
                    MenuItem {
                        text: qsTr("No tag")
                        iconName: "x"
                        onTriggered: tab.content.setGroup(tab.selectedItems(), "")
                    }
                }
            }
            Button {
                objectName: "bulkRemove"
                variant: "ghost"
                iconName: "trash-2"
                text: qsTr("Remove")
                onClicked: tab.removeSelected()
            }
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 1
                height: 22
                color: Theme.line
            }
            IconButton {
                iconName: "x"
                tip: qsTr("Clear selection")
                shortcut: "Esc"
                onClicked: tab.clearSelection()
            }
        }
    }

    Menu {
        id: rowMenu

        property var target: null
        property string targetId: ""
        readonly property bool many: tab.selectionCount > 1
        // Opened from the keyboard or a controller, which have no Ctrl or Shift to pick with.
        property bool byKeys: false
        onClosed: byKeys = false

        MenuItem {
            text: rowMenu.target && rowMenu.target.enabled ? qsTr("Disable") : qsTr("Enable")
            iconName: rowMenu.target && rowMenu.target.enabled ? "toggle-left" : "toggle-right"
            onTriggered: tab.switchMany(tab.actingItems(), !rowMenu.target.enabled)
        }
        // Picking more than one file without Ctrl or Shift, for a controller.
        MenuItem {
            objectName: "rowPickMore"
            visible: rowMenu.byKeys && !tab.picking
            height: visible ? implicitHeight : 0
            text: qsTr("Select more")
            iconName: "square-check"
            onTriggered: {
                const at = view.rowOf(rowMenu.target)
                if (at >= 0)
                    tab.pickMore(at)
            }
        }
        MenuItem {
            objectName: "rowDetails"
            enabled: !rowMenu.many
            text: rowMenu.target !== null && tab.openId === rowMenu.target.fileId ? qsTr("Hide details") : qsTr("Show details")
            iconName: "chevron-down"
            onTriggered: tab.openId = tab.openId === rowMenu.target.fileId ? "" : rowMenu.target.fileId
        }
        MenuItem {
            objectName: "rowFavorite"
            readonly property bool starred: Favorites.revision >= 0 && rowMenu.target !== null && Favorites.hasContent(rowMenu.target)
            visible: rowMenu.target !== null && !rowMenu.many && rowMenu.target.favoriteKey.length > 0
            height: visible ? implicitHeight : 0
            text: starred ? qsTr("Remove from Favorites") : qsTr("Add to Favorites")
            iconName: starred ? "star-off" : "star"
            onTriggered: Favorites.toggleContent(rowMenu.target)
        }
        MenuItem {
            visible: rowMenu.target !== null && rowMenu.target.hasUpdate
            height: visible ? implicitHeight : 0
            text: rowMenu.target ? qsTr("Update to %1").arg(rowMenu.target.updateVersion) : ""
            iconName: "arrow-up"
            onTriggered: tab.content.update(tab.actingItems())
        }
        MenuItem {
            visible: rowMenu.target !== null && rowMenu.target.updateVersion.length > 0 && !rowMenu.many
            height: visible ? implicitHeight : 0
            text: qsTr("What the update changes")
            iconName: "list-checks"
            onTriggered: tab.reviewUpdates(tab.content.updateKey(rowMenu.target))
        }
        MenuItem {
            visible: rowMenu.target !== null && rowMenu.target.hasUpdate && !rowMenu.many
            height: visible ? implicitHeight : 0
            text: rowMenu.target ? qsTr("Skip %1").arg(rowMenu.target.updateVersion) : ""
            iconName: "skip-forward"
            onTriggered: tab.content.skipVersion(rowMenu.target)
        }
        MenuItem {
            visible: rowMenu.target !== null && !rowMenu.target.pinned && rowMenu.target.source.length > 0
            height: visible ? implicitHeight : 0
            text: rowMenu.target ? qsTr("Pin at %1").arg(rowMenu.target.version) : ""
            iconName: "pin"
            onTriggered: tab.content.hold(tab.actingItems(), "")
        }
        MenuItem {
            objectName: "changeVersion"
            visible: tab.host.detail.has("versions")
            height: visible ? implicitHeight : 0
            enabled: !rowMenu.many
            text: rowMenu.target !== null && rowMenu.target.pinned ? qsTr("Change version") : qsTr("Change version or pin")
            iconName: "git-branch"
            onTriggered: tab.changeVersion(rowMenu.target)
        }
        MenuItem {
            visible: rowMenu.target !== null && rowMenu.target.pinned
            height: visible ? implicitHeight : 0
            text: qsTr("Unpin")
            iconName: "pin-off"
            onTriggered: tab.content.unpin(tab.actingItems())
        }
        Menu {
            id: rowGroupMenu
            property int dynamic: 0
            enabled: view.kind === "mod"
            title: qsTr("Tag")
            onAboutToShow: tab.fillMenu(rowGroupMenu, tab.content.groups, g => ({
                text: g,
                checkable: true,
                checked: rowMenu.target !== null && rowMenu.target.group === g,
                run: () => tab.content.setGroup(tab.actingItems(), g)
            }), { text: qsTr("No tags yet"), enabled: false })

            MenuSeparator {}
            MenuItem {
                text: qsTr("New tag...")
                iconName: "plus"
                onTriggered: newGroup.open()
            }
            MenuItem {
                visible: rowMenu.target !== null && rowMenu.target.group.length > 0
                text: qsTr("Remove the tag")
                iconName: "x"
                onTriggered: tab.content.setGroup(tab.actingItems(), "")
            }
        }
        MenuItem {
            visible: rowMenu.target !== null && rowMenu.target.kind === "resourcepack" && tab.content.orderKnown && rowMenu.target.enabled
            enabled: !rowMenu.many
            text: rowMenu.target !== null && rowMenu.target.inUse ? qsTr("Deselect in the game") : qsTr("Select in the game")
            iconName: rowMenu.target !== null && rowMenu.target.inUse ? "circle-x" : "circle-check"
            onTriggered: tab.content.setInUse(rowMenu.target, !rowMenu.target.inUse)
        }
        MenuSeparator {}
        MenuItem {
            objectName: "rowModSettings"
            visible: rowMenu.target !== null && rowMenu.target.kind === "mod" && !rowMenu.many && tab.host.detail.modSettings.hasSettings(rowMenu.target.modId, rowMenu.target.name)
            height: visible ? implicitHeight : 0
            text: qsTr("Change its settings")
            iconName: "sliders-horizontal"
            onTriggered: tab.openModSettings(rowMenu.target.modId)
        }
        MenuItem {
            visible: rowMenu.target !== null && rowMenu.target.homepage.length > 0
            height: visible ? implicitHeight : 0
            enabled: !rowMenu.many
            text: qsTr("Open project page")
            iconName: "external-link"
            onTriggered: App.openExternal(rowMenu.target.homepage)
        }
        MenuItem {
            enabled: !rowMenu.many
            text: qsTr("Show file in folder")
            iconName: "folder-open"
            onTriggered: tab.content.reveal(rowMenu.target)
        }
        MenuSeparator {}
        MenuItem {
            text: rowMenu.many ? qsTr("Remove %1 files").arg(tab.selectionCount) : qsTr("Remove")
            objectName: "rowRemove"
            iconName: "trash-2"
            destructive: true
            onTriggered: tab.removeFiles(tab.actingItems())
        }
    }

    InstanceVersionDialog {
        id: versionDialog
        content: tab.content
        onPicked: id => tab.content.pinTo(versionDialog.item, id)
        onUnpinRequested: tab.content.unpin([versionDialog.item])
    }

    Loader {
        id: modSettingsDialog
        active: false
        sourceComponent: InstanceModSettingsDialog {
            settings: tab.host.detail.modSettings
        }
    }

    Dialog {
        id: newGroup
        title: qsTr("New tag")
        subtitle: qsTr("Tags help you search and group your mods, for example Performance.")
        onOpened: {
            groupName.text = ""
            groupName.forceActiveFocus()
        }

        TextField {
            id: groupName
            objectName: "groupName"
            width: parent.width
            placeholderText: qsTr("Name, for example Performance")
            onAccepted: newGroup.commit()
        }

        function commit() {
            const name = groupName.text.trim()
            if (name.length === 0)
                return
            tab.content.setGroup(tab.actingItems(), name)
            close()
        }

        actions: [
            Button {
                variant: "ghost"
                text: qsTr("Cancel")
                onClicked: newGroup.close()
            },
            Button {
                variant: "primary"
                text: qsTr("Add tag")
                enabled: groupName.text.trim().length > 0
                onClicked: newGroup.commit()
            }
        ]
    }

    Dialog {
        id: saveLoadout
        title: qsTr("Save a loadout")
        subtitle: qsTr("Saves which mods are on now, so you can switch back to them later.")
        onOpened: {
            loadoutName.text = ""
            loadoutName.forceActiveFocus()
        }

        TextField {
            id: loadoutName
            width: parent.width
            placeholderText: qsTr("Name, for example Building night")
            onAccepted: saveLoadout.commit()
        }

        function commit() {
            if (loadoutName.text.trim().length === 0)
                return
            tab.content.saveLoadout(loadoutName.text.trim())
            close()
        }

        actions: [
            Button {
                variant: "ghost"
                text: qsTr("Cancel")
                onClicked: saveLoadout.close()
            },
            Button {
                variant: "primary"
                text: qsTr("Save loadout")
                enabled: loadoutName.text.trim().length > 0
                onClicked: saveLoadout.commit()
            }
        ]
    }
}
