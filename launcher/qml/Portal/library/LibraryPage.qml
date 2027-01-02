import QtQuick
import QtQml.Models
import Portal
import Portal.Backend
import "../Format.js" as Format
import "../instance/InstanceWords.js" as InstanceWords

Item {
    id: page

    property string view: "grid"   // grid, compact, list
    // The view the rows are drawn in. It follows `view` with one step in between. A row that stays
    // where it is keeps the item it was drawn with, and the list keeps spare items to hand out again;
    // either way a row of cards would live on in the list view. So the list lets go of every row and
    // every spare first, then the kind of row changes, then it draws them again.
    property string shownView: "grid"
    property bool swapping: false
    onViewChanged: {
        if (view === shownView)
            return
        rememberPlace()
        list.reuseItems = false
        swapping = true
        shownView = view
        swapping = false
        spares.restart()
        Qt.callLater(restorePlace)
    }
    Timer {
        id: spares
        interval: 400
        onTriggered: list.reuseItems = true
    }
    // The card the keyboard is on. A selection of many is the view's (lib.selectedItems).
    property var selected: null
    // The group heading the keyboard is on instead, by the group's name; null while it is on
    // a card. Up and Down go through headings too, so a group can be folded, edited and moved
    // without the pointer.
    property var heading: null
    onSelectedChanged: if (selected !== null) heading = null
    // The column Up and Down keep to, so a walk past a short row comes back to where it was,
    // and the card that walk last landed on.
    property int walkColumn: 0
    property var walked: null
    // Set by the shell: false while another page is open, or while a game is
    // running and the launcher is in the background.
    property bool active: true
    // Set by the shell while the sidebar slides: the grid keeps its column count
    // until that ends, then lays out once.
    property bool holdLayout: false

    // What the shell was asked to show: { onlyUpdates: true } for the instances that have some.
    property var args: ({})
    onArgsChanged: {
        if (args.onlyUpdates !== true)
            return
        search.text = ""
        lib.filters = ["updates"]
    }

    signal openInstance(var instance)
    signal createRequested(string how)
    signal navigate(string page, var args)

    // Counts up each time the shown rows change, so what depends on lib.contains() asks again.
    property int viewRevision: 0
    // The selected instance, but only while the filter still shows it. Keys act on
    // this, never on a selection that is out of sight.
    readonly property var target: {
        viewRevision
        return selected !== null && lib.contains(selected) ? selected : null
    }
    // Empty only once the instances have been read: they come in after the window opens.
    readonly property bool empty: Library.loaded && Library.count === 0

    readonly property int gutter: 28
    // Covers in the grid; in the compact view, tiles that are only the icon and the name.
    readonly property bool columned: shownView !== "list"
    readonly property int gap: shownView === "compact" ? 18 : 16
    // Between one row and the next: without boxes around the cards it is the room that keeps a name with its picture.
    readonly property int rowGap: shownView === "compact" ? 8 : 22
    readonly property int minCard: shownView === "compact" ? 248 : 232
    readonly property real usable: Math.max(200, width - gutter * 2)
    readonly property int wantedColumns: Math.max(1, Math.floor((usable + gap) / (minCard + gap)))
    property int gridColumns: 4
    readonly property real cardWidth: Math.floor((usable - (gridColumns - 1) * gap) / gridColumns)
    // What whole pixels leave over goes to the first cards, one each, so a row ends where the header does.
    readonly property int spare: Math.max(0, Math.floor(usable - (gridColumns - 1) * gap - gridColumns * cardWidth))
    readonly property real cardHeight: shownView === "compact" ? 64 : Math.round(cardWidth * 9 / 16) + 56
    readonly property bool filtering: lib.search.length > 0 || lib.filters.length > 0
    // A selection is being made: clicks pick instead of opening.
    readonly property bool picking: lib.selectedCount > 0
    // While the instances are still coming in, a count is only how many have arrived.
    readonly property int expected: Library.expected !== undefined ? Library.expected : -1
    readonly property string arrivedText: {
        const n = Number(Library.count).toLocaleString(Qt.locale(), "f", 0)
        return page.expected > Library.count ? qsTr("%1 of %2, loading").arg(n).arg(Number(page.expected).toLocaleString(Qt.locale(), "f", 0))
                                             : qsTr("%1 so far, loading").arg(n)
    }
    // A search answers from what has arrived, and says so.
    readonly property string loadingText: page.filtering ? qsTr("%1 in the first %2").arg(qsTr("%Ln matches", "", lib.matchCount)).arg(arrivedText)
                                                         : arrivedText

    // The words for a filter, wherever it is shown: in the panel and as an active chip.
    readonly property var flagWords: ({
        "pinned": qsTr("Pinned"),
        "updates": qsTr("Has updates"),
        "shared": qsTr("Shared"),
        "never": qsTr("Never played"),
        "attention": qsTr("Needs attention"),
        "modded": qsTr("Modded"),
        "vanilla": qsTr("Vanilla")
    })
    function filterLabel(key, label) {
        if (flagWords[key] !== undefined)
            return flagWords[key]
        if (label && label.length > 0)
            return label
        // An active filter whose facet is gone (nothing has that loader any more) still has a name.
        const colon = key.indexOf(":")
        const rest = colon >= 0 ? key.slice(colon + 1) : key
        return key.startsWith("loader:") ? rest.charAt(0).toUpperCase() + rest.slice(1) : rest
    }
    // What one filter that found nothing says, in words that fit it.
    function missFor(key) {
        switch (key) {
        case "pinned": return qsTr("Nothing is pinned")
        case "updates": return qsTr("No instance has an update waiting")
        case "shared": return qsTr("No instance is shared")
        case "never": return qsTr("Every instance has been played")
        case "attention": return qsTr("Nothing needs attention")
        case "modded": return qsTr("No modded instances")
        case "vanilla": return qsTr("No vanilla instances")
        }
        if (key.startsWith("loader:"))
            return qsTr("No instance runs %1").arg(filterLabel(key, ""))
        return qsTr("No instance is on %1").arg(filterLabel(key, ""))
    }
    // The parts of a library most people want at once stand as tabs: only the ones that have something in them. The
    // panel has them too, with the loaders and versions, for more than one at a time.
    readonly property var tabKeys: ["pinned", "updates", "attention", "shared", "modded", "vanilla", "never"]
    readonly property var tabList: {
        const out = [{ key: "all", label: qsTr("All"), count: Library.loaded ? Library.count : undefined }]
        for (const key of tabKeys) {
            const facet = lib.facets.find(f => f.key === key)
            // One that holds the whole library says what All says. The open one stays, also once its last instance
            // has left it: the page under it says so.
            if (lib.filters.indexOf(key) >= 0 || facet && facet.count < Library.count)
                out.push({ key: key, label: flagWords[key], count: facet ? facet.count : 0 })
        }
        return out
    }
    readonly property string tabKey: {
        // Modded and vanilla together are everything there is: no tab says that, so both stand as chips.
        const both = lib.filters.indexOf("modded") >= 0 && lib.filters.indexOf("vanilla") >= 0
        return lib.filters.find(f => tabKeys.indexOf(f) >= 0 && !(both && (f === "modded" || f === "vanilla"))) || "all"
    }
    function openTab(key) {
        const others = lib.filters.filter(f => tabKeys.indexOf(f) < 0)
        lib.filters = key === "all" ? others : [key].concat(others)
    }

    // The filters that are on beside the open tab, as chips under the tabs: as many as fit, the rest are counted.
    readonly property var chipKeys: lib.filters.filter(f => f !== tabKey)
    property int activeShown: chipKeys.length
    readonly property real activeRoom: width - gutter * 2 - clearButton.width - 24

    function fitActive() {
        let used = 0
        let n = 0
        for (let i = 0; i < activeRepeater.count; i++) {
            const chip = activeRepeater.itemAt(i)
            if (!chip)
                return
            used += chip.implicitWidth + 6
            if (used > activeRoom - 64)
                break
            n++
        }
        activeShown = n
    }
    onActiveRoomChanged: Qt.callLater(fitActive)

    readonly property var sortLabels: ({
        "lastPlayed": qsTr("Last played"),
        "name": qsTr("Name"),
        "playtime": qsTr("Most played"),
        "created": qsTr("Newest"),
        "version": qsTr("Minecraft version"),
        "size": qsTr("Size on disk")
    })

    function focusSearch() {
        search.forceActiveFocus()
        search.selectAll()
    }

    function clearFilters() {
        search.clear()
        lib.clearFilters()
    }

    // After an active filter's chip is pressed away: the chip now in its place, else the one
    // before it, else Filters.
    function focusAfterChip(at, reason) {
        const next = activeRepeater.itemAt(Math.min(at, activeRepeater.count - 1))
        if (next && next.visible)
            next.forceActiveFocus(reason)
        else
            filterButton.forceActiveFocus(reason)
    }

    function showMenu(instance, item, x, y) {
        // On a picked card the menu speaks for the whole selection.
        const many = lib.isSelected(instance) && lib.selectedCount > 1 ? lib.selectedItems() : []
        if (many.length === 0 && lib.selectedCount > 0 && !lib.isSelected(instance))
            lib.clearSelection()
        page.selected = instance
        menu.instance = instance
        menu.many = many
        menu.picked = lib.isSelected(instance)
        menu.allPicked = lib.selectedCount >= lib.matchCount
        menu.popup(item, x, y)
    }

    // Where the keyboard goes on from once these are gone: the next card after the one it is on, else the one before.
    function neighbourOf(going) {
        const at = lib.flatIndexOf(page.selected)
        if (at < 0)
            return null
        for (let i = at + 1; i < lib.matchCount; i++) {
            if (going.indexOf(lib.flatAt(i)) < 0)
                return lib.flatAt(i)
        }
        for (let i = at - 1; i >= 0; i--) {
            if (going.indexOf(lib.flatAt(i)) < 0)
                return lib.flatAt(i)
        }
        return null
    }

    // To the recycle bin; the toast that follows can undo it. When the bin will not
    // take it the shell asks before anything is deleted for good.
    function removeInstance(instance) {
        if (!instance)
            return
        if (page.selected === instance && !instance.running && !instance.launching)
            page.selected = neighbourOf([instance])
        menu.remove(instance)
    }

    // Many at once go together: one message, one Undo for all of them.
    function removeMany(instances) {
        const going = instances.filter(i => !i.running && !i.launching)
        const busy = instances.filter(i => i.running || i.launching)
        if (busy.length === 1)
            menu.remove(busy[0])
        else if (busy.length > 1)
            App.toast("warning", qsTr("%Ln instances are running", "", busy.length), qsTr("Stop them before deleting them."))
        if (going.length === 0)
            return
        if (going.length === 1) {
            removeInstance(going[0])
            return
        }
        if (page.selected !== null && going.indexOf(page.selected) >= 0)
            page.selected = neighbourOf(going)
        lib.clearSelection()
        Library.removeMany(going)
    }

    // A click on a card. With nothing picked it opens the instance; Ctrl or Shift start a
    // selection, and while there is one a plain click adds or takes away.
    function cardClicked(instance, modifiers) {
        if (!instance)
            return
        const picking = (modifiers & (Qt.ControlModifier | Qt.ShiftModifier)) !== 0
        if (picking || page.picking) {
            list.forceActiveFocus(Qt.MouseFocusReason)
            lib.select(instance, picking ? modifiers : Qt.ControlModifier)
            page.selected = instance
            return
        }
        page.selected = instance
        page.openInstance(instance)
    }

    // Arrow keys walk the grid in reading order; with Shift they take the cards they pass.
    function moveSelection(delta, extend) {
        const total = lib.matchCount
        if (total === 0)
            return
        // From a heading, the walk starts at the first card under it.
        const from = page.target !== null ? page.target : page.headingCard()
        let i = lib.flatIndexOf(from)
        i = i < 0 ? 0 : Math.max(0, Math.min(total - 1, i + delta))
        const to = lib.flatAt(i)
        if (extend === true && to !== null) {
            if (lib.selectedCount === 0 && from !== null)
                lib.select(from, 0)
            lib.select(to, Qt.ShiftModifier)
        }
        page.selected = to
        const row = lib.rowOf(page.selected)
        if (row >= 0)
            list.positionViewAtIndex(row, ListView.Contain)
        sayWhere()
    }

    // The keyboard landed on a card or a heading. The focus stays on the list, so it is said.
    function sayWhere() {
        if (!list.activeFocus)
            return
        if (page.selected !== null)
            list.Accessible.announce(page.selected.name + ". " + InstanceWords.spoken(page.selected))
        else if (page.heading !== null)
            list.Accessible.announce(page.heading.length > 0 ? page.heading : qsTr("Ungrouped"))
    }

    // The column of a card in its row.
    function columnIn(row, instance) {
        const n = page.columned ? page.gridColumns : 1
        for (let c = 0; c < n; c++) {
            if (lib.cardAt(row, c) === instance)
                return c
        }
        return 0
    }

    // The first card under the heading the keyboard is on, or null.
    function headingCard() {
        if (page.heading === null)
            return null
        const row = lib.rowOfGroup(page.heading)
        const next = row >= 0 && row + 1 < lib.rowTotal ? lib.rowInfo(row + 1) : null
        return next && next.kind === "cards" ? lib.cardAt(row + 1, 0) : null
    }

    // The row the keyboard is on: its card's, or its heading's. -1 when it is on neither.
    function walkRow() {
        if (page.heading !== null)
            return lib.rowOfGroup(page.heading)
        return page.target !== null ? lib.rowOf(page.target) : -1
    }

    // Puts the keyboard on a row: its heading, or its card nearest the column being kept.
    function landOn(row) {
        const info = lib.rowInfo(row)
        if (info.kind === "header") {
            page.selected = null
            page.heading = info.group
        } else {
            let to = null
            for (let c = Math.min(page.walkColumn, (page.columned ? page.gridColumns : 1) - 1); c >= 0 && to === null; c--)
                to = lib.cardAt(row, c)
            if (to === null)
                return false
            page.selected = to
            page.walked = to
        }
        list.positionViewAtIndex(row, ListView.Contain)
        sayWhere()
        return true
    }

    // Up and Down a row at a time, through the group headings as well. False at the top and
    // the bottom, so the arrow goes on to what is above or below the list.
    function stepRow(dir) {
        const row = walkRow()
        if (row < 0) {
            moveSelection(0)
            return true
        }
        if (page.heading === null && page.target !== page.walked)
            page.walkColumn = columnIn(row, page.target)
        const next = row + dir
        if (next < 0 || next >= lib.rowTotal)
            return false
        return landOn(next)
    }

    // Left and Right, in reading order. A controller stops at the ends of a row instead, so
    // it can go on to the sidebar. False when there is nowhere to go.
    function walkAcross(dir, extend) {
        if (!page.columned || page.heading !== null)
            return false
        if (page.target !== null) {
            const i = lib.flatIndexOf(page.target) + dir
            if (i < 0 || i >= lib.matchCount)
                return false
            if (Pad.active) {
                const row = lib.rowOf(page.target)
                const c = columnIn(row, page.target) + dir
                if (c < 0 || c >= page.gridColumns || lib.cardAt(row, c) === null)
                    return false
            }
        }
        moveSelection(dir, extend)
        return true
    }

    // The card or the heading the keyboard is on, as drawn.
    function keyedItem() {
        const row = walkRow()
        const item = row >= 0 ? list.itemAtIndex(row) : null
        if (!item || page.heading !== null)
            return item
        return item.cardAt ? item.cardAt(columnIn(row, page.target)) : null
    }

    // A controller that scrolls the list with a trigger or the stick takes the keyboard along
    // once it settles, so what A presses is always on screen.
    Timer {
        id: followScroll
        interval: 120
        onTriggered: page.keepInView()
    }
    function keepInView() {
        if (!Pad.active || !list.activeFocus)
            return
        const row = walkRow()
        if (row < 0)
            return
        const top = list.contentY
        const bottom = list.contentY + list.height
        const item = list.itemAtIndex(row)
        if (item && item.y >= top - 1 && item.y + item.height <= bottom + 1)
            return
        let first = list.indexAt(1, Math.max(top, list.originY + 6) + 1)
        let last = list.indexAt(1, Math.min(bottom, list.originY + list.contentHeight) - 2)
        if (first < 0 || last < 0)
            return
        const firstItem = list.itemAtIndex(first)
        if (firstItem && firstItem.y < top - 1 && first < last)
            first++
        const lastItem = list.itemAtIndex(last)
        if (lastItem && lastItem.y + lastItem.height > bottom + 1 && last > first)
            last--
        if (page.heading === null && page.target !== page.walked)
            page.walkColumn = columnIn(row, page.target)
        // Scrolled down, the top row in view; scrolled up, the bottom one.
        landOn(row < first ? first : last)
    }

    // What the keys do on a heading: Enter or Space folds it or opens it, F2 edits it, and the
    // Menu key offers what its pencil and a drag do with the pointer.
    function headingKey(event) {
        const group = Library.groups.find(g => g.name === page.heading)
        if (!group)
            return false
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
            if (!event.isAutoRepeat)
                Library.setCollapsed(group.name, !group.collapsed)
            return true
        }
        if (event.key === Qt.Key_F2 && group.name.length > 0) {
            groupDialog.edit(group)
            return true
        }
        if (event.key === Qt.Key_Menu) {
            const item = keyedItem()
            const m = headingMenu.build()
            if (m && item) {
                m.name = group.name
                m.popup(item, page.gutter, item.height)
            }
            return true
        }
        return false
    }

    // A group one place up or down among the others, the way dragging its heading does.
    function moveHeading(name, by) {
        const named = Library.groups.map(g => g.name).filter(n => n.length > 0)
        const at = named.indexOf(name)
        if (at < 0 || at + by < 0 || at + by >= named.length)
            return
        Library.moveGroup(name, at + by)
        Qt.callLater(() => {
            const row = lib.rowOfGroup(name)
            if (row >= 0)
                list.positionViewAtIndex(row, ListView.Contain)
        })
    }

    LazyMenu {
        id: headingMenu
        prebuild: false
        menu: Menu {
            id: headingActions

            property string name: ""
            readonly property var group: Library.groups.find(g => g.name === headingActions.name) || null
            readonly property var named: Library.groups.map(g => g.name).filter(n => n.length > 0)
            readonly property int place: named.indexOf(name)

            MenuItem {
                text: headingActions.group && headingActions.group.collapsed ? qsTr("Expand the group") : qsTr("Collapse the group")
                iconName: headingActions.group && headingActions.group.collapsed ? "chevron-down" : "chevron-right"
                onTriggered: if (headingActions.group) Library.setCollapsed(headingActions.name, !headingActions.group.collapsed)
            }
            MenuItem {
                visible: headingActions.place >= 0
                text: qsTr("Edit group")
                iconName: "pencil"
                onTriggered: if (headingActions.group) groupDialog.edit(headingActions.group)
            }
            MenuSeparator {
                visible: headingActions.place >= 0
                height: visible ? implicitHeight : 0
            }
            MenuItem {
                visible: headingActions.place >= 0
                enabled: headingActions.place > 0
                text: qsTr("Move up")
                iconName: "arrow-up"
                onTriggered: page.moveHeading(headingActions.name, -1)
            }
            MenuItem {
                visible: headingActions.place >= 0
                enabled: headingActions.place >= 0 && headingActions.place < headingActions.named.length - 1
                text: qsTr("Move down")
                iconName: "arrow-down"
                onTriggered: page.moveHeading(headingActions.name, 1)
            }
        }
    }

    // The column count follows the width, except while the sidebar slides: then it
    // waits, and everything is laid out once when the slide ends.
    onWantedColumnsChanged: {
        if (!holdLayout)
            gridColumns = wantedColumns
    }
    // The cards of a row are one per entry here. A count for a model made every row build all
    // its cards again whenever the window crossed a column; with a list that only grows or
    // shrinks at the end, a row keeps its cards and only the column that came or went is built.
    ListModel {
        id: columnSlots
    }
    function fitColumns() {
        while (columnSlots.count < gridColumns)
            columnSlots.append({ column: columnSlots.count })
        while (columnSlots.count > gridColumns)
            columnSlots.remove(columnSlots.count - 1)
    }
    onGridColumnsChanged: fitColumns()
    onHoldLayoutChanged: {
        if (!holdLayout)
            gridColumns = wantedColumns
    }
    Component.onCompleted: {
        gridColumns = wantedColumns
        fitColumns()
        view = Settings.libraryView
    }
    // The list shows sizes, and a size sort needs them: measured once, off the window's thread.
    readonly property bool wantsSizes: active && (shownView === "list" || lib.sort === "size")
    onWantsSizesChanged: {
        if (wantsSizes)
            Library.wantSizes()
    }
    // The view the library opens in is a setting. Changing it there changes it here
    // too; switching views here is only for now.
    property string settingsView: Settings.libraryView
    onSettingsViewChanged: view = settingsView

    // Rebuilding the rows would send the list back to the top. The row that was
    // first in view is written down just before, and put back at the top after.
    property var place: null
    property bool keepTop: true

    function backToTop() {
        keepTop = false
        if (place === null)
            list.positionViewAtBeginning()
    }

    // A place that nothing came back for (no rows were rebuilt) is forgotten.
    Timer {
        id: placeExpiry
        interval: 600
        onTriggered: page.place = null
    }

    function rememberPlace() {
        if (place !== null)
            return
        let found = { header: "", id: "", fraction: 0 }
        if (list.contentY > list.originY + 1) {
            const at = list.indexAt(1, Math.max(0, list.contentY) + 1)
            const item = at >= 0 ? list.itemAtIndex(at) : null
            if (item) {
                found.fraction = Math.max(0, (list.contentY - item.y) / Math.max(1, item.height))
                const first = item.kind === "header" ? null : lib.cardAt(at, 0)
                if (item.kind === "header")
                    found.header = item.group.name
                else if (first)
                    found.id = first.instanceId
            }
        }
        found.search = search.text
        found.sort = lib.sort
        place = found
        placeExpiry.restart()
    }

    function restorePlace() {
        const p = place
        place = null
        placeExpiry.stop()
        if (!p || (p.header === "" && p.id === "") || p.search !== search.text || p.sort !== lib.sort)
            return
        const row = p.id !== "" ? lib.rowOfId(p.id) : lib.rowOfGroup(p.header)
        if (row < 0)
            return
        list.positionViewAtIndex(row, ListView.Beginning)
        const item = list.itemAtIndex(row)
        if (item)
            list.contentY += p.fraction * item.height
    }

    // Where the page is, for when it is put away while nobody can see the window. Cards that are picked are not
    // something to come back to, so the page stays then.
    function keep() {
        if (picking)
            return null
        return { search: search.text, filters: lib.filters, sort: lib.sort, view: view, at: listBack.place(), selected: selected ? selected.instanceId : "", heading: heading }
    }
    function takeBack(kept) {
        view = kept.view
        lib.sort = kept.sort
        search.text = kept.search
        lib.filters = kept.filters
        selected = kept.selected.length > 0 ? Library.byId(kept.selected) : null
        heading = kept.heading
        listBack.go(kept.at)
    }
    ScrollBack {
        id: listBack
        view: list
    }

    LibraryView {
        id: lib
        columns: page.columned ? page.gridColumns : 1
        search: search.text
        onInputsChanged: page.rememberPlace()
        onShownChanged: {
            page.viewRevision++
            // A selection the filter hides is let go of, so nothing acts on it later.
            if (page.selected !== null && !lib.contains(page.selected))
                page.selected = null
            if (page.heading !== null && lib.rowOfGroup(page.heading) < 0)
                page.heading = null
            Qt.callLater(page.restorePlace)
            Qt.callLater(page.glideRun)
            if (page.keepTop)
                Qt.callLater(page.backToTop)
        }
        // An instance is going away or coming back: the cards that stay slide to their
        // new places, the one that goes shrinks away, the one that comes grows in.
        onItemLeaving: item => page.glideNote(item)
        onAboutToApply: membershipOnly => {
            // Rows that arrive above the first one in view push the list down, and while a
            // big library fills that is most of them. A list that was at its top stays there.
            page.keepTop = !list.visible || list.contentY <= list.originY + 1
            if (membershipOnly)
                page.glideStart()
        }
        onItemsEntered: items => page.glideEntered(items)
    }
    // Pins, groups and names change the rows without any input of ours.
    Connections {
        target: Library
        function onChanged() {
            page.rememberPlace()
        }
    }

    InstanceMenu {
        id: menu
        onOpenRequested: instance => page.openInstance(instance)
        onPackVersionsRequested: instance => page.navigate("discover", {
            projectId: InstanceWords.packProjectKey(instance.pack), type: "modpack",
            projectTab: "versions", packInstanceId: instance.instanceId
        })
        onPersonalizeRequested: instance => personalize.show(instance)
        onNewGroupRequested: instance => {
            groupDialog.pending = instance
            groupDialog.joining = [instance]
            groupDialog.create()
        }
        onRemoveManyRequested: instances => page.removeMany(instances)
        // What Ctrl and Shift do with a click, for a controller.
        selectable: true
        onSelectRequested: instance => {
            lib.select(instance, Qt.ControlModifier)
            page.selected = instance
        }
        onSelectAllRequested: lib.selectAll()
        onClearSelectionRequested: lib.clearSelection()
    }

    PersonalizeDialog {
        id: personalize
    }

    GroupDialog {
        id: groupDialog
        // One instance, or a list of them from a selection.
        property var pending: null
        onCreated: name => {
            if (Array.isArray(pending))
                Library.setGroupMany(pending, name)
            else if (pending)
                Library.setGroup(pending, name)
            else
                Library.setGroupMany(joining, name)
            pending = null
        }
    }

    // For scripted runs: where the list is scrolled to and what is in its first row.
    function probe() {
        const at = list.indexAt(1, Math.max(0, list.contentY) + 1)
        const row = at >= 0 ? lib.rowInfo(at) : null
        return {
            contentY: Math.round(list.contentY),
            columns: gridColumns,
            view: view,
            rows: lib.rowTotal,
            shown: lib.matchCount,
            found: lib.foundCount,
            filters: lib.filters,
            sort: lib.sort,
            picked: lib.selectedItems().map(i => i.name),
            cursor: page.target ? page.target.name : "",
            facets: lib.facets.length,
            firstRow: row ? (row.kind === "header" ? ["group " + row.group] : row.names) : []
        }
    }

    function labFilter(key) {
        lib.filter = key
    }

    function labFilters(keys) {
        lib.filters = keys
    }

    function labSort(key) {
        lib.sort = key
    }

    // Clicks as a person makes them, by place in reading order: modifiers as Qt numbers.
    function labClick(index, modifiers) {
        cardClicked(lib.flatAt(index), modifiers || 0)
    }

    function labBand(row0, column0, row1, column1, add) {
        lib.beginBand(add === true)
        lib.bandTo(row0, column0, row1, column1)
        lib.endBand()
    }

    function labFilterPanel(open) {
        if (open)
            filterPanel.open()
        else
            filterPanel.close()
    }

    function labMenu(index) {
        const item = lib.flatAt(index)
        if (item)
            showMenu(item, list, page.gutter + 40, 120)
    }

    function labRemove(index) {
        removeInstance(Library.all[index])
    }

    function labPersonalize(index) {
        personalize.show(Library.all[index])
    }

    function labEditGroup(index) {
        groupDialog.edit(Library.groups[index])
    }

    // What the bulk bar's buttons do with the cards picked now: "newGroup", "delete", or "pin" on or off.
    function labBulk(what, on) {
        if (what === "newGroup")
            bulk.newGroupRequested(lib.selectedItems())
        else if (what === "delete")
            bulk.removeRequested(lib.selectedItems())
        else if (what === "pin")
            Library.setPinnedMany(lib.selectedItems(), on !== false)
    }

    function create(how) {
        page.createRequested(how)
    }

    // The keys of the grid and the list. Arrows walk, Shift with an arrow takes what it
    // passes, Ctrl+A takes everything shown, Space picks while picking (else opens), Enter
    // plays (Ctrl+Enter opens), Delete sends the selection or the card to the recycle bin,
    // F2 renames, Esc lets the selection go. Up and Down stop on group headings too, and at
    // either end of the list they let the arrow go on, to the tools above or the sidebar.
    // A controller's A (Enter) does what a click does: opens, or picks while picking. The
    // list hears these itself, since a controller hands its keys to what has the focus.
    Keys.onPressed: event => page.listKey(event)

    function listKey(event) {
        const step = page.columned ? page.gridColumns : 1
        const shift = (event.modifiers & Qt.ShiftModifier) !== 0
        const ctrl = (event.modifiers & Qt.ControlModifier) !== 0
        const pageRows = Math.max(1, Math.floor(list.height / (page.columned ? page.cardHeight + page.rowGap : 52)))
        if (page.heading !== null && headingKey(event)) {
            // Taken by the heading.
        } else if (event.key === Qt.Key_Right) {
            if (!walkAcross(1, shift))
                return
        } else if (event.key === Qt.Key_Left) {
            if (!walkAcross(-1, shift))
                return
        } else if (event.key === Qt.Key_Down) {
            if (shift)
                moveSelection(step, true)
            else if (!stepRow(1))
                return
        } else if (event.key === Qt.Key_Up) {
            if (shift)
                moveSelection(-step, true)
            else if (!stepRow(-1))
                return
        } else if (event.key === Qt.Key_PageDown) {
            moveSelection(step * pageRows, shift)
        } else if (event.key === Qt.Key_PageUp) {
            moveSelection(-step * pageRows, shift)
        } else if (event.key === Qt.Key_Home) {
            moveSelection(-lib.matchCount, shift)
        } else if (event.key === Qt.Key_End) {
            moveSelection(lib.matchCount, shift)
        } else if (event.key === Qt.Key_A && ctrl) {
            lib.selectAll()
        } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && page.target) {
            if (event.isAutoRepeat)
                return
            if (ctrl)
                page.openInstance(page.target)
            else if (Pad.active)
                page.cardClicked(page.target, 0)
            else
                Library.launch(page.target)
        } else if (event.key === Qt.Key_Space && page.target) {
            if (page.picking || ctrl)
                lib.select(page.target, Qt.ControlModifier)
            else
                page.openInstance(page.target)
        } else if (event.key === Qt.Key_Delete && (page.target || lib.selectedCount > 0)) {
            // Held down it would take one card after the other.
            if (event.isAutoRepeat)
                return
            if (lib.selectedCount > 1)
                page.removeMany(lib.selectedItems())
            else
                page.removeInstance(lib.selectedCount === 1 ? lib.selectedItems()[0] : page.target)
        } else if (event.key === Qt.Key_F2 && page.target) {
            personalize.show(page.target)
        } else if (event.key === Qt.Key_Escape && lib.selectedCount > 0) {
            lib.clearSelection()
        } else if (event.key === Qt.Key_Menu && page.target) {
            // Under the card's own More, where a click would have opened it.
            const card = keyedItem()
            if (card) {
                showMenu(page.target, card, Math.max(12, card.width - 44), Math.min(card.height - 8, 44))
            } else {
                const row = list.itemAtIndex(lib.rowOf(page.target))
                const at = row ? row.mapToItem(list, 0, 0) : Qt.point(0, 0)
                showMenu(page.target, list, page.gutter + 24, Math.max(24, at.y + 24))
            }
        } else {
            return
        }
        event.accepted = true
    }

    // Header
    Item {
        id: header
        width: parent.width
        height: downloads.y + downloads.height + (listHead.visible ? (tools.visible ? 42 : 34) : 0)

        z: 2

        LibraryDownloads {
            id: downloads
            z: 1
            x: page.gutter
            y: page.empty ? 92 : tabs.y + tabs.height + (tools.visible ? tools.height + 12 : 0)
            width: page.usable
            availableHeight: page.height
            onFilesNeeded: job => {
                if (!manual.item)
                    manual.source = "../discover/DiscoverBlockedDialog.qml"
                if (manual.item)
                    manual.item.openFor(job)
            }
        }
        Loader { id: manual }

        Rectangle {
            anchors.fill: parent
            color: Theme.window
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
            opacity: list.contentY > list.originY + 2 ? 1 : 0

            Behavior on opacity {
                NumberAnimation { duration: Theme.fast }
            }
        }

        ListHeader {
            id: listHead
            visible: !page.empty && page.shownView === "list" && lib.rowTotal > 0
            x: page.gutter - 10
            width: page.usable + 20
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 2
            sort: lib.sort
            onSortPicked: key => lib.sort = key
        }

        Label {
            id: title
            x: page.gutter
            // Its capitals in line with the field beside it.
            y: 20
            text: qsTr("Library")
            role: "display"
        }
        // Only while it says something the tabs do not.
        Label {
            id: countLabel
            visible: !page.empty && (!Library.loaded || lib.search.length > 0 || page.chipKeys.length > 0)
            anchors.baseline: title.baseline
            x: title.x + title.width + 14
            width: Math.min(implicitWidth, search.x - x - 16)
            // The count only. Hours summed over every instance were a figure to look at, not to
            // act on; playtime is read per instance and on Home's week.
            text: !Library.loaded ? page.loadingText : qsTr("%1 of %2").arg(lib.matchCount).arg(qsTr("%Ln instances", "", Library.count))
            role: "meta"
            tabular: true
            color: Theme.textDim
        }
        SearchField {
            id: search
            objectName: "librarySearch"
            visible: !page.empty
            anchors.right: createButton.left
            anchors.rightMargin: 10
            y: 25
            width: Math.max(150, Math.min(320, Math.round(page.width * 0.26)))
            placeholderText: qsTr("Filter instances")
            // With nothing to move to the arrow stays here, so Esc still clears the text.
            function intoList() {
                if (lib.matchCount === 0)
                    return
                list.forceActiveFocus()
                page.moveSelection(0)
            }
            Keys.onDownPressed: intoList()
            // Taken here: the page would start the card it is on, which need not be the one looked for.
            Keys.onReturnPressed: event => {
                if (!event.isAutoRepeat)
                    intoList()
            }
            Keys.onEnterPressed: event => {
                if (!event.isAutoRepeat)
                    intoList()
            }
        }

        // The one violet action on this page, unless the empty state offers the same thing.
        Button {
            id: createButton
            objectName: "newInstanceButton"
            anchors.right: parent.right
            anchors.rightMargin: page.gutter
            y: 25
            variant: Library.count === 0 ? "secondary" : "primary"
            iconName: "plus"
            text: qsTr("New instance")
            onClicked: createMenu.popup(createButton, 0, createButton.height + 6)

            LazyMenu {
                id: createMenu
                menu: Menu {
                    MenuItem {
                        text: qsTr("Create from scratch")
                        iconName: "box"
                        onTriggered: page.create("create")
                    }
                    MenuItem {
                        text: qsTr("Browse modpacks")
                        iconName: "compass"
                        onTriggered: page.createRequested("browse")
                    }
                    MenuSeparator {}
                    MenuItem {
                        text: qsTr("Import a file or link")
                        iconName: "download"
                        onTriggered: page.createRequested("import")
                    }
                    MenuItem {
                        text: qsTr("Import from another launcher")
                        iconName: "arrow-right-left"
                        onTriggered: App.pages.indexOf("onboarding") >= 0 ? Setup.begin("import") : page.createRequested("launchers")
                    }
                    MenuItem {
                        text: qsTr("Join a friend's shared pack")
                        iconName: "users"
                        onTriggered: page.createRequested("join")
                    }
                }
            }
        }

        Rectangle {
            visible: tabs.visible
            x: page.gutter
            y: tabs.y + tabs.height - 1
            width: page.usable
            height: 1
            color: Theme.line
        }
        Tabs {
            id: tabs
            objectName: "libraryTabs"
            visible: !page.empty
            x: page.gutter
            y: 74
            width: rightTools.x - x - 16
            fits: true
            ruled: false
            tabs: page.tabList
            current: page.tabKey
            onPicked: key => page.openTab(key)
        }

        // The filters that are on, each with its own way off.
        Row {
            id: tools
            visible: !page.empty && page.chipKeys.length > 0
            x: page.gutter
            y: tabs.y + tabs.height + 12
            height: Theme.controlHeightSm
            spacing: 8

            Repeater {
                id: activeRepeater
                model: page.chipKeys
                onItemAdded: Qt.callLater(page.fitActive)
                onItemRemoved: Qt.callLater(page.fitActive)

                // An active filter: its name, and a press takes it off.
                Chip {
                    required property string modelData
                    required property int index
                    readonly property var facet: lib.facets.find(f => f.key === modelData)
                    visible: index < page.activeShown
                    anchors.verticalCenter: parent.verticalCenter
                    quiet: true
                    checkable: false
                    checked: true
                    text: page.filterLabel(modelData, facet ? facet.label : "")
                    iconName: "x"
                    onClicked: {
                        // The keyboard goes on to the chip that takes this one's place, not off the page.
                        if (activeFocus)
                            Qt.callLater(page.focusAfterChip, index, visualFocus ? Qt.TabFocusReason : Qt.MouseFocusReason)
                        lib.toggleFilter(modelData)
                    }
                    onImplicitWidthChanged: Qt.callLater(page.fitActive)
                    Accessible.name: qsTr("Remove the filter %1").arg(text)
                }
            }
            Label {
                visible: page.chipKeys.length > page.activeShown
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("+%1").arg(page.chipKeys.length - page.activeShown)
                role: "small"
                tabular: true
                color: Theme.textMuted
            }
            Button {
                id: clearButton
                objectName: "clearFilters"
                anchors.verticalCenter: parent.verticalCenter
                size: "sm"
                variant: "ghost"
                text: qsTr("Clear")
                tip: qsTr("Clear the search and every filter")
                onClicked: {
                    // It goes away with what it clears; the keyboard stays near, on Filters.
                    if (activeFocus)
                        filterButton.forceActiveFocus(visualFocus ? Qt.TabFocusReason : Qt.MouseFocusReason)
                    page.clearFilters()
                }
            }
        }

        Row {
            id: rightTools
            visible: !page.empty
            anchors.right: parent.right
            anchors.rightMargin: page.gutter
            anchors.verticalCenter: tabs.verticalCenter
            anchors.verticalCenterOffset: -2
            spacing: 6

            // Every filter lives in one panel; what is on shows under the tabs.
            Button {
                id: filterButton
                objectName: "filterMenuButton"
                anchors.verticalCenter: parent.verticalCenter
                variant: page.chipKeys.length > 0 ? "secondary" : "ghost"
                iconName: "list-filter"
                text: page.chipKeys.length > 0 ? qsTr("Filters %1").arg(page.chipKeys.length) : page.width < 1000 ? "" : qsTr("Filters")
                tip: qsTr("Filter by loader, game version and more")
                onClicked: filterPanel.opened ? filterPanel.close() : filterPanel.open()

                LibraryFilterPanel {
                    id: filterPanel
                    y: filterButton.height + 6
                    view: lib
                    label: (key, text) => page.filterLabel(key, text)
                }
            }

            Button {
                id: sortButton
                objectName: "librarySort"
                variant: "ghost"
                iconName: "arrow-down-up"
                text: page.width < 1000 ? "" : lib.sort === "size" && Library.measuringSizes ? qsTr("Measuring sizes") : page.sortLabels[lib.sort]
                tip: qsTr("Sort by %1").arg(page.sortLabels[lib.sort].toLowerCase())
                onClicked: sortMenu.popup(sortButton, 0, sortButton.height + 6)

                LazyMenu {
                    id: sortMenu
                    menu: Menu {
                        MenuItem {
                            text: page.sortLabels.lastPlayed
                            checkable: true
                            checked: lib.sort === "lastPlayed"
                            onTriggered: lib.sort = "lastPlayed"
                        }
                        MenuItem {
                            text: page.sortLabels.name
                            checkable: true
                            checked: lib.sort === "name"
                            onTriggered: lib.sort = "name"
                        }
                        MenuItem {
                            text: page.sortLabels.playtime
                            checkable: true
                            checked: lib.sort === "playtime"
                            onTriggered: lib.sort = "playtime"
                        }
                        MenuItem {
                            text: page.sortLabels.created
                            checkable: true
                            checked: lib.sort === "created"
                            onTriggered: lib.sort = "created"
                        }
                        MenuItem {
                            text: page.sortLabels.version
                            checkable: true
                            checked: lib.sort === "version"
                            onTriggered: lib.sort = "version"
                        }
                        MenuItem {
                            text: page.sortLabels.size
                            checkable: true
                            checked: lib.sort === "size"
                            onTriggered: lib.sort = "size"
                        }
                    }
                }
            }
            IconButton {
                iconName: "folders"
                // Without a group there is nothing to turn on or off yet, so it makes the first one.
                readonly property bool any: Library.groups.length > 1
                active: any && lib.grouped
                quiet: true
                tip: !any ? qsTr("New group") : lib.grouped ? qsTr("Stop grouping") : qsTr("Group instances")
                onClicked: {
                    if (any) {
                        lib.grouped = !lib.grouped
                        return
                    }
                    lib.grouped = true
                    groupDialog.pending = null
                    groupDialog.joining = []
                    groupDialog.create()
                }
            }
            Segmented {
                objectName: "viewToggle"
                value: page.view
                options: [
                    { value: "grid", icon: "layout-grid", tip: qsTr("Grid") },
                    { value: "compact", icon: "layout-list", tip: qsTr("Compact") },
                    { value: "list", icon: "list", tip: qsTr("List") }
                ]
                onPicked: v => page.view = v
            }
        }
    }

    // One delegate per kind of row, so a recycled row is always the same kind.
    Component {
        id: headerRow

        Item {
            id: headerItem

            required property string kind
            required property var group
            required property string token

            width: list.width
            height: 44

            GroupHeader {
                x: page.gutter
                width: page.usable
                height: 44
                group: headerItem.group
                dropTarget: page.dropGroup !== null && page.dropGroup === headerItem.group.name
                dragging: page.dragKind === "group" && page.dragged === headerItem.group.name
                current: list.activeFocus && page.heading !== null && page.heading === headerItem.group.name
                onEditRequested: groupDialog.edit(group)
            }
        }
    }

    Component {
        id: cardRow

        Item {
            id: cardItem

            required property int index
            required property string kind
            required property var group
            required property string token

            objectName: "cardRow"
            width: list.width
            height: page.cardHeight + page.rowGap

            function cardAt(index) {
                return cards.itemAt(index)
            }

            Row {
                x: page.gutter
                spacing: page.gap

                Repeater {
                    id: cards
                    model: columnSlots

                    InstanceCard {
                        id: cardView
                        required property int index
                        width: page.cardWidth + (index < page.spare ? 1 : 0)
                        coverHeight: Math.round(page.cardWidth * 9 / 16)
                        // The token is what says this row now holds other cards.
                        instance: { cardItem.token; return lib.cardAt(cardItem.index, index) }
                        selected: instance !== null && page.selected === instance
                        // Sorted by hours, size or age, each card says its own on the cover.
                        fact: lib.sort === "playtime" || lib.sort === "size" || lib.sort === "created" ? lib.sort : ""
                        picked: { lib.selectionRevision; return instance !== null && lib.isSelected(instance) }
                        picking: page.picking
                        dragging: page.dragKind === "cards" && page.dragged.indexOf(instance) >= 0
                        focusRing: list.activeFocus
                        menuOpen: menu.opened && menu.instance === instance
                        onClicked: modifiers => page.cardClicked(instance, modifiers)
                        onMenuRequested: (x, y) => page.showMenu(instance, cardView, x, y)
                    }
                }
            }
        }
    }

    Component {
        id: tileRow

        Item {
            id: tileItem

            required property int index
            required property string kind
            required property var group
            required property string token

            objectName: "cardRow"
            width: list.width
            height: page.cardHeight + page.rowGap

            function cardAt(index) {
                return tiles.itemAt(index)
            }

            Row {
                x: page.gutter
                spacing: page.gap

                Repeater {
                    id: tiles
                    model: columnSlots

                    InstanceTile {
                        id: tileView
                        required property int index
                        width: page.cardWidth + (index < page.spare ? 1 : 0)
                        instance: { tileItem.token; return lib.cardAt(tileItem.index, index) }
                        selected: instance !== null && page.selected === instance
                        picked: { lib.selectionRevision; return instance !== null && lib.isSelected(instance) }
                        picking: page.picking
                        dragging: page.dragKind === "cards" && page.dragged.indexOf(instance) >= 0
                        focusRing: list.activeFocus
                        menuOpen: menu.opened && menu.instance === instance
                        onClicked: modifiers => page.cardClicked(instance, modifiers)
                        onMenuRequested: (x, y) => page.showMenu(instance, tileView, x, y)
                    }
                }
            }
        }
    }

    Component {
        id: listRow

        Item {
            id: listItem

            required property int index
            required property string kind
            required property var group
            required property string token

            objectName: "cardRow"
            width: list.width
            height: 52

            function cardAt(index) {
                return rowView
            }

            InstanceRow {
                id: rowView
                x: page.gutter - 10
                width: page.usable + 20
                instance: { listItem.token; return lib.cardAt(listItem.index, 0) }
                selected: instance !== null && page.selected === instance
                picked: { lib.selectionRevision; return instance !== null && lib.isSelected(instance) }
                picking: page.picking
                dragging: page.dragKind === "cards" && page.dragged.indexOf(instance) >= 0
                focusRing: list.activeFocus
                menuOpen: menu.opened && menu.instance === instance
                onClicked: modifiers => page.cardClicked(instance, modifiers)
                onMenuRequested: (x, y) => page.showMenu(instance, rowView, x, y)
            }
        }
    }

    // What is on screen right now, found through the row delegates: [{ id, item }].
    function visibleCards() {
        const out = []
        const children = list.contentItem.children
        for (let i = 0; i < children.length; i++) {
            const row = children[i]
            if (row.objectName !== "cardRow" || !row.visible)
                continue
            const count = columned ? gridColumns : 1
            for (let c = 0; c < count; c++) {
                const card = row.cardAt(c)
                if (card && card.instance)
                    out.push({ id: card.instance.instanceId, item: card })
            }
        }
        return out
    }

    // What is under a point of the list: { row, column, kind, instance, group }. The column is
    // where the point falls even between cards, so a band can be measured from anywhere.
    function hitAt(x, y) {
        const row = list.indexAt(x, list.contentY + y)
        const out = { row: row, column: 0, kind: "", instance: null, group: null, onCard: false }
        if (row < 0)
            return out
        const item = list.itemAtIndex(row)
        if (!item)
            return out
        out.kind = item.kind
        if (item.kind === "header") {
            out.group = item.group.name
            return out
        }
        if (page.columned) {
            const step = (page.usable + page.gap) / page.gridColumns
            const local = x - page.gutter
            out.column = Math.max(0, Math.min(page.gridColumns - 1, Math.floor(local / step)))
            out.onCard = local >= 0 && local - out.column * step <= page.cardWidth
        } else {
            out.onCard = x >= page.gutter - 10 && x <= page.gutter + page.usable + 10
        }
        out.instance = lib.cardAt(row, out.column)
        out.onCard = out.onCard && out.instance !== null
        return out
    }

    // A drag on the list: "cards" carries instances to a group heading, "group" carries a heading
    // to another place, "band" picks what it covers. Rows and columns are kept, not points, so
    // the band stays right while the list scrolls under it.
    property string dragKind: ""
    property var dragged: []
    property var dropGroup: null
    property var dragStart: null
    property point dragAt: Qt.point(0, 0)
    property int bandColumn: 0

    function dragBegin(at, modifiers) {
        const hit = hitAt(at.x, at.y)
        dragAt = at
        if (hit.kind === "header" && hit.group !== null && hit.group.length > 0 && lib.grouped) {
            dragKind = "group"
            dragged = hit.group
        } else if (hit.onCard && lib.grouped && Library.groups.length > 0) {
            dragKind = "cards"
            dragged = lib.isSelected(hit.instance) ? lib.selectedItems() : [hit.instance]
        } else if (!hit.onCard || !lib.grouped) {
            dragKind = "band"
            const ctrl = (modifiers & Qt.ControlModifier) !== 0
            dragStart = { row: hit.row < 0 ? (at.y < 0 ? 0 : lib.rowTotal - 1) : hit.row, column: hit.column, y: at.y + list.contentY, x: at.x }
            bandColumn = hit.column
            lib.beginBand(ctrl)
            list.forceActiveFocus(Qt.MouseFocusReason)
        }
        dragMove(at)
    }

    function dragMove(at) {
        dragAt = at
        if (dragKind === "")
            return
        const hit = hitAt(at.x, Math.max(1, Math.min(list.height - 1, at.y)))
        if (dragKind === "band") {
            const row = hit.row >= 0 ? hit.row : (at.y < 0 ? 0 : lib.rowTotal - 1)
            // Over a heading the band keeps the column it had.
            if (hit.kind === "cards")
                bandColumn = hit.column
            lib.bandTo(dragStart.row, page.columned ? dragStart.column : 0, row, page.columned ? bandColumn : 0)
        } else {
            const target = hit.kind === "header" ? hit.group : null
            // A group they are all in already is no place to move them to.
            dropGroup = dragKind === "group" ? (target === dragged ? null : target) : target !== null && dragged.every(i => i.group === target) ? null : target
        }
        edgeScroll.speed = at.y < 48 ? -Math.min(24, (48 - at.y) / 2) : at.y > list.height - 48 ? Math.min(24, (at.y - list.height + 48) / 2) : 0
    }

    function dragEnd() {
        edgeScroll.speed = 0
        const kind = dragKind
        const target = dropGroup
        const what = dragged
        dragKind = ""
        dragged = []
        dropGroup = null
        if (kind === "band") {
            lib.endBand()
        } else if (kind === "cards" && target !== null) {
            Library.setGroupMany(what, target)
            const group = Library.groups.find(g => g.name === target)
            App.toast("success", what.length === 1 ? Format.fill(qsTr("%1 moved to %2"), what[0].name, group ? group.title : target)
                                                   : qsTr("%Ln instances moved to %1", "", what.length).arg(group ? group.title : target), "")
        } else if (kind === "group" && target !== null) {
            const names = Library.groups.map(g => g.name).filter(n => n.length > 0 && n !== what)
            // Dropped on Ungrouped, which is always last, it goes just above it.
            Library.moveGroup(what, target === "" ? names.length : names.indexOf(target))
        }
    }

    // Near the top or bottom edge a drag keeps the list moving.
    Timer {
        id: edgeScroll
        property real speed: 0
        interval: 16
        repeat: true
        running: speed !== 0 && page.dragKind !== ""
        onTriggered: {
            const top = list.originY - list.topMargin
            const bottom = Math.max(top, list.originY + list.contentHeight - list.height + list.bottomMargin)
            list.contentY = Math.max(top, Math.min(bottom, list.contentY + speed))
            page.dragMove(page.dragAt)
        }
    }

    // Moving cards: where every card on screen is before the rows change, and what
    // the card that is going away looked like.
    property var glide: null

    function glideStart() {
        if (glide !== null || !active || Theme.reduceMotion)
            return
        const spots = {}
        for (const c of visibleCards()) {
            const at = c.item.mapToItem(list.contentItem, 0, 0)
            spots[c.id] = { x: at.x, y: at.y }
        }
        glide = { spots: spots, ghosts: [], entered: [] }
        glideExpiry.restart()
    }

    function glideNote(item) {
        glideStart()
        if (glide === null)
            return
        const spot = glide.spots[item.instanceId]
        if (!spot)
            return
        // The card is copied now, while the instance still exists. The colour is copied
        // by value: a reference to the instance's own property dies with the instance.
        const card = visibleCards().find(c => c.id === item.instanceId)
        const tint = item.coverColor
        glide.ghosts.push({
            x: spot.x,
            y: spot.y,
            width: card ? card.item.width : page.cardWidth,
            height: card ? card.item.height : page.cardHeight,
            data: {
                name: item.name, icon: item.icon, cover: item.cover, coverColor: Theme.alpha(tint, tint.a), mcVersion: item.mcVersion,
                loader: item.loader, versionKnown: item.versionKnown, needsAttention: false, running: false, launching: false,
                updateCount: 0, shareRole: "", pinned: false, lastPlayed: item.lastPlayed, stage: "", progress: 0, playtime: item.playtime,
                modCount: item.modCount, size: item.size, fetching: false
            }
        })
    }

    function glideEntered(items) {
        if (glide !== null)
            glide.entered = items.map(i => i.instanceId)
    }

    // A place that nothing came back for is forgotten.
    Timer {
        id: glideExpiry
        interval: 700
        onTriggered: page.glide = null
    }

    function glideRun() {
        const g = glide
        glide = null
        glideExpiry.stop()
        if (g === null)
            return
        for (const c of visibleCards()) {
            if (g.entered.indexOf(c.id) >= 0) {
                c.item.popIn()
                continue
            }
            const before = g.spots[c.id]
            if (!before)
                continue
            const now = c.item.mapToItem(list.contentItem, 0, 0)
            const dx = before.x - now.x
            const dy = before.y - now.y
            if (Math.abs(dx) > 0.5 || Math.abs(dy) > 0.5)
                c.item.slideFrom(dx, dy)
        }
        for (const ghost of g.ghosts)
            ghostCard.createObject(list.contentItem, { x: ghost.x, y: ghost.y, width: ghost.width, height: ghost.height, snapshot: ghost.data })
    }

    // The card of an instance that was just removed, shrinking away where it was.
    Component {
        id: ghostCard

        Item {
            id: ghost

            property var snapshot: null

            z: 5
            enabled: false
            transformOrigin: Item.Center

            Component.onCompleted: fade.start()

            ParallelAnimation {
                id: fade
                onFinished: ghost.destroy()
                NumberAnimation { target: ghost; property: "scale"; from: 1; to: 0.7; duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                NumberAnimation { target: ghost; property: "opacity"; from: 1; to: 0; duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }

            Loader {
                anchors.fill: parent
                sourceComponent: page.shownView === "grid" ? ghostCardView : page.shownView === "compact" ? ghostTileView : ghostRowView
            }
            Component {
                id: ghostCardView

                InstanceCard {
                    instance: ghost.snapshot
                    enabled: false
                }
            }
            Component {
                id: ghostRowView

                InstanceRow {
                    instance: ghost.snapshot
                    enabled: false
                }
            }
            Component {
                id: ghostTileView

                InstanceTile {
                    instance: ghost.snapshot
                    enabled: false
                }
            }
        }
    }

    ListView {
        id: list
        objectName: "libraryList"
        anchors.top: awayLine.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        clip: true
        // Room for the first row's ring. A header and not a margin: coming back to the top counts it in.
        header: Item {
            width: 1
            height: page.shownView === "list" ? 6 : 20
        }
        // Under the last row, and not while something is looked for here: they are not in this library.
        footer: Item {
            width: list.width
            height: elsewhere.visible ? elsewhere.height + 14 : 0

            AccountPacks {
                id: elsewhere
                objectName: "libraryAccountPacks"
                x: page.gutter
                y: 14
                width: page.usable
                visible: count > 0 && !page.filtering && !page.picking && Library.loaded
                onReached: item => {
                    const at = item.mapToItem(list, 0, 0).y
                    if (at < 0 || at + item.height > list.height)
                        list.contentY = Math.max(list.originY, Math.min(list.originY + list.contentHeight - list.height + list.bottomMargin, list.contentY + at - list.height / 2))
                }
            }
        }
        // Room under the last row for the bar a selection brings up.
        bottomMargin: 28 + (bulk.shown ? 70 : 0)
        model: page.swapping ? null : lib.rows
        reuseItems: true
        cacheBuffer: 600
        boundsBehavior: Flickable.StopAtBounds
        // A press and a drag on the grid pick cards or move them, so the list does not
        // follow the pointer; the wheel and the touchpad scroll it (below).
        interactive: false
        activeFocusOnTab: true
        focus: true
        visible: lib.rowTotal > 0

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Instances")
        Accessible.description: qsTr("%Ln instances", "", lib.matchCount)

        // Coming in from Tab with nothing chosen yet, the first card is the one the keyboard is on,
        // so the ring shows at once.
        onActiveFocusChanged: {
            if (activeFocus && page.target === null && page.heading === null && lib.matchCount > 0)
                page.moveSelection(0)
        }
        // A controller sends its keys to the list itself, not through the page.
        Keys.onPressed: event => page.listKey(event)
        onContentYChanged: {
            if (Pad.active && activeFocus)
                followScroll.restart()
        }

        SmoothWheel {
            flickable: list
            enabled: page.active
        }
        // A list that does not follow the pointer does not take the touchpad either.
        WheelHandler {
            target: null
            enabled: page.active
            acceptedDevices: PointerDevice.TouchPad
            onWheel: event => {
                const top = list.originY - list.topMargin
                const bottom = Math.max(top, list.originY + list.contentHeight - list.height + list.bottomMargin)
                const dy = event.pixelDelta.y !== 0 ? event.pixelDelta.y : event.angleDelta.y / 4
                list.contentY = Math.max(top, Math.min(bottom, list.contentY - dy))
            }
        }

        // Pressing on a card and dragging moves it (and the rest of the selection, if it is
        // picked) onto a group heading; a heading dragged onto another one takes its place;
        // pressing between cards and dragging draws a band that picks what it covers.
        DragHandler {
            id: drag
            target: null
            enabled: page.active
            acceptedButtons: Qt.LeftButton
            acceptedModifiers: Qt.KeyboardModifierMask
            dragThreshold: 6
            onActiveChanged: active ? page.dragBegin(centroid.pressPosition, centroid.modifiers) : page.dragEnd(centroid.position)
            onCentroidChanged: {
                if (active)
                    page.dragMove(centroid.position)
            }
        }

        ScrollBar.vertical: ScrollBar {}

        delegate: DelegateChooser {
            role: "kind"

            DelegateChoice {
                roleValue: "header"
                delegate: headerRow
            }
            DelegateChoice {
                roleValue: "cards"
                delegate: page.shownView === "grid" ? cardRow : page.shownView === "compact" ? tileRow : listRow
            }
        }
    }

    // On a new PC there is nothing here yet, and what the account has comes before anything else.
    Flickable {
        id: emptyElsewhere
        readonly property bool shown: page.empty && emptyPacks.count > 0

        anchors.top: header.bottom
        x: page.gutter
        width: page.usable
        height: shown ? Math.min(contentHeight, Math.max(120, (page.height - header.height) * 0.5)) : 0
        visible: shown
        contentHeight: emptyPacks.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}

        SmoothWheel {
            flickable: emptyElsewhere
        }
        AccountPacks {
            id: emptyPacks
            width: parent.width
            most: 20
            onReached: item => {
                const at = item.mapToItem(emptyElsewhere, 0, 0).y
                if (at < 0 || at + item.height > emptyElsewhere.height)
                    emptyElsewhere.contentY = Math.max(0, Math.min(emptyElsewhere.contentHeight - emptyElsewhere.height, emptyElsewhere.contentY + at - 40))
            }
        }
    }

    EmptyState {
        anchors.top: emptyElsewhere.shown ? emptyElsewhere.bottom : header.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        visible: page.empty && downloads.count === 0 && Library.missingFolder.length === 0
        art: true
        title: qsTr("Your library is empty")
        detail: qsTr("An instance is one copy of Minecraft with its own version, mods and worlds.")

        Button {
            variant: "primary"
            iconName: "plus"
            text: qsTr("Create an instance")
            onClicked: page.create("create")
        }
        Button {
            iconName: "arrow-right-left"
            text: qsTr("Import from another launcher")
            onClicked: App.pages.indexOf("onboarding") >= 0 ? Setup.begin("import") : page.createRequested("launchers")
        }
    }

    InstancesAway {
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        visible: page.empty && Library.missingFolder.length > 0
    }

    // The same in one line, while the instances of another folder are here.
    Item {
        id: awayLine
        objectName: "libraryAway"
        anchors.top: header.bottom
        width: parent.width
        height: visible ? 44 : 0
        visible: !page.empty && Library.missingFolder.length > 0

        Icon {
            id: awayMark
            x: page.gutter
            anchors.verticalCenter: parent.verticalCenter
            name: "triangle-alert"
            size: 16
            color: Theme.warning
        }
        Label {
            anchors.left: awayMark.right
            anchors.leftMargin: 10
            anchors.right: awayLook.left
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("The instance folder %1 is not there. Is its drive connected?").arg(Library.missingFolder)
            color: Theme.textMuted
        }
        Button {
            id: awayLook
            anchors.right: parent.right
            anchors.rightMargin: page.gutter
            anchors.verticalCenter: parent.verticalCenter
            size: "sm"
            iconName: "refresh-cw"
            text: qsTr("Look again")
            busy: Library.lookingForFolder
            onClicked: Library.lookForFolder()
        }
    }

    // A search or a filter that found nothing: words only, nothing is wrong.
    EmptyState {
        objectName: "libraryNoMatch"
        anchors.top: awayLine.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        visible: Library.count > 0 && lib.matchCount === 0 && lib.rowTotal === 0
        quiet: true
        title: search.text.length > 0 ? qsTr("Nothing matches \"%1\"").arg(search.text)
             : lib.filters.length === 1 ? page.missFor(lib.filters[0])
             : qsTr("No instance fits all %1 filters").arg(lib.filters.length)
        detail: !Library.loaded ? qsTr("Your instances are still loading (%1). More may match once they are all in.").arg(page.arrivedText)
              : search.text.length > 0 ? qsTr("The filter looks at names, groups, game versions and loaders.")
              : lib.filters.length > 1 ? qsTr("Remove a filter to see more instances.") : ""

        Button {
            iconName: "x"
            text: search.text.length > 0 && lib.filters.length === 0 ? qsTr("Clear the search") : qsTr("Clear filters")
            onClicked: page.clearFilters()
        }
    }

    // The band a drag between cards draws, over the cards it picks.
    Rectangle {
        visible: page.dragKind === "band"
        readonly property real bandTop: page.dragStart ? page.dragStart.y - list.contentY : 0
        x: page.dragStart ? Math.min(page.dragStart.x, page.dragAt.x) : 0
        y: list.y + Math.max(0, Math.min(bandTop, page.dragAt.y))
        width: page.dragStart ? Math.abs(page.dragAt.x - page.dragStart.x) : 0
        height: page.dragStart ? Math.min(list.height, Math.max(bandTop, page.dragAt.y)) - Math.max(0, Math.min(bandTop, page.dragAt.y)) : 0
        z: 3
        radius: Theme.radiusSm
        color: Theme.accentWash
        border.width: 1
        border.color: Theme.accentLine
    }

    // What a drag carries, under the pointer: the instance (or how many), and where it goes.
    Rectangle {
        id: carried
        visible: page.dragKind === "cards" || page.dragKind === "group"
        x: Math.min(page.width - width - 8, list.x + page.dragAt.x + 14)
        y: list.y + page.dragAt.y + 14
        z: 6
        width: carriedRow.implicitWidth + 20
        height: 36
        radius: Theme.radius
        color: Theme.raised
        border.width: 1
        border.color: page.dropGroup !== null ? Theme.accent : Theme.lineStrong

        readonly property var first: page.dragKind === "cards" && page.dragged.length > 0 ? page.dragged[0] : null
        readonly property var target: page.dropGroup !== null ? Library.groups.find(g => g.name === page.dropGroup) : null

        SoftShadow {
            anchors.fill: parent
            z: -1
            offset.y: 8
            radius: parent.radius
            blur: 24
            color: Theme.shadow
        }
        Row {
            id: carriedRow
            anchors.centerIn: parent
            spacing: 8

            Image {
                visible: carried.first !== null
                anchors.verticalCenter: parent.verticalCenter
                width: 20
                height: 20
                source: carried.first ? carried.first.icon : ""
                sourceSize: Qt.size(40, 40)
                fillMode: Image.PreserveAspectFit
            }
            Icon {
                visible: page.dragKind === "group"
                anchors.verticalCenter: parent.verticalCenter
                name: "folder"
                size: 15
                color: Theme.textMuted
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: page.dragKind === "group" ? (Library.groups.find(g => g.name === page.dragged) || { title: "" }).title
                    : page.dragged.length > 1 ? qsTr("%1 instances").arg(page.dragged.length) : carried.first ? carried.first.name : ""
                role: "strong"
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: carried.target === null ? (page.dragKind === "group" ? qsTr("onto another group") : qsTr("onto a group heading"))
                    : page.dragKind === "group" ? qsTr("before %1").arg(carried.target.title) : qsTr("to %1").arg(carried.target.title)
                role: "small"
                color: carried.target !== null ? Theme.accentText : Theme.textDim
            }
        }
    }

    LibraryBulkBar {
        id: bulk
        objectName: "libraryBulkBar"
        anchors.horizontalCenter: parent.horizontalCenter
        z: 4
        view: lib
        onNewGroupRequested: instances => {
            groupDialog.pending = instances
            groupDialog.joining = instances
            groupDialog.create()
        }
        onRemoveRequested: instances => page.removeMany(instances)
    }
}
