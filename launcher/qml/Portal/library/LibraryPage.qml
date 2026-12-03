import QtQuick
import QtQml.Models
import Portal
import Portal.Backend
import "../Format.js" as Format
import "../instance/InstanceWords.js" as InstanceWords

Item {
    id: page

    property string view: "grid"   // grid, list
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
    }    property var selected: null
    // Set by the shell: false while another page is open, or while a game is
    // running and the launcher is in the background.
    property bool active: true
    // Set by the shell while the sidebar slides: the grid keeps its column count
    // until that ends, then lays out once.
    property bool holdLayout: false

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
    readonly property int gap: 16
    readonly property int minCard: 232
    readonly property real usable: Math.max(200, width - gutter * 2)
    readonly property int wantedColumns: Math.max(1, Math.floor((usable + gap) / (minCard + gap)))
    property int gridColumns: 4
    readonly property real cardWidth: Math.floor((usable - (gridColumns - 1) * gap) / gridColumns)
    readonly property real cardHeight: Math.round(cardWidth * 9 / 16) + 64
    readonly property bool filtering: lib.search.length > 0 || lib.filter !== "all"
    // While the instances are still coming in, a count is only how many have arrived.
    readonly property int expected: Library.expected !== undefined ? Library.expected : -1
    readonly property string arrivedText: {
        const n = Number(Library.count).toLocaleString(Qt.locale(), "f", 0)
        return page.expected > Library.count ? qsTr("%1 of %2, loading").arg(n).arg(Number(page.expected).toLocaleString(Qt.locale(), "f", 0))
                                             : qsTr("%1 so far, loading").arg(n)
    }
    // A search answers from what has arrived, and says so.
    readonly property string loadingText: page.filtering ? Format.count(lib.matchCount, qsTr("1 match"), qsTr("%1 matches")) + qsTr(" in the first %1").arg(arrivedText)
                                                         : arrivedText

    readonly property var filterChoices: [
        { key: "all", label: qsTr("All"), icon: "" },
        { key: "pinned", label: qsTr("Pinned"), icon: "pin" },
        { key: "modded", label: qsTr("Modded"), icon: "" },
        { key: "vanilla", label: qsTr("Vanilla"), icon: "" },
        { key: "shared", label: qsTr("Shared"), icon: "users" },
        { key: "updates", label: qsTr("Updates"), icon: "arrow-up" }
    ]
    // The chips that fit beside the search field; the rest wait in the Filters menu.
    property int chipsShown: filterChoices.length
    readonly property var hiddenChoices: filterChoices.slice(chipsShown)
    readonly property int hiddenActive: lib.filter !== "all" && hiddenChoices.some(c => c.key === lib.filter) ? 1 : 0
    readonly property var sortLabels: ({
        "lastPlayed": qsTr("Last played"),
        "name": qsTr("Name"),
        "playtime": qsTr("Most played"),
        "created": qsTr("Newest"),
        "version": qsTr("Minecraft version")
    })
    readonly property real chipRoom: width - gutter * 2 - search.width - 12 - rightTools.width - 16

    function focusSearch() {
        search.forceActiveFocus()
        search.selectAll()
    }

    function clearFilters() {
        search.clear()
        lib.filter = "all"
    }

    function showMenu(instance, item, x, y) {
        page.selected = instance
        menu.instance = instance
        menu.popup(item, x, y)
    }

    // To the recycle bin; the toast that follows can undo it. When the bin will not
    // take it the shell asks before anything is deleted for good.
    function removeInstance(instance) {
        if (!instance)
            return
        if (page.selected === instance && !instance.running && !instance.launching)
            page.selected = null
        menu.remove(instance)
    }

    // Arrow keys walk the grid in reading order.
    function moveSelection(delta) {
        const total = lib.matchCount
        if (total === 0)
            return
        let i = lib.flatIndexOf(page.target)
        i = i < 0 ? 0 : Math.max(0, Math.min(total - 1, i + delta))
        page.selected = lib.flatAt(i)
        const row = lib.rowOf(page.selected)
        if (row >= 0)
            list.positionViewAtIndex(row, ListView.Contain)
    }

    // Fits as many filter chips as there is room for. If they all fit there is no
    // menu; otherwise the menu button takes its share and the rest go inside it.
    function fitChips() {
        let all = 0
        let widths = []
        for (let i = 0; i < chipRepeater.count; i++) {
            const chip = chipRepeater.itemAt(i)
            if (!chip)
                return
            widths.push(chip.implicitWidth)
            all += chip.implicitWidth + (i > 0 ? 8 : 0)
        }
        if (all <= chipRoom) {
            chipsShown = widths.length
            return
        }
        let used = filterButton.implicitWidth + 8
        let n = 0
        for (let i = 0; i < widths.length; i++) {
            used += widths[i] + (i > 0 ? 8 : 0)
            if (used > chipRoom)
                break
            n++
        }
        chipsShown = Math.max(1, n)
    }
    onChipRoomChanged: Qt.callLater(fitChips)

    // The column count follows the width, except while the sidebar slides: then it
    // waits, and everything is laid out once when the slide ends.
    onWantedColumnsChanged: {
        if (!holdLayout)
            gridColumns = wantedColumns
    }
    onHoldLayoutChanged: {
        if (!holdLayout)
            gridColumns = wantedColumns
    }
    Component.onCompleted: {
        gridColumns = wantedColumns
        view = Settings.libraryView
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

    LibraryView {
        id: lib
        columns: page.shownView === "grid" ? page.gridColumns : 1
        search: search.text
        onInputsChanged: page.rememberPlace()
        onShownChanged: {
            page.viewRevision++
            // A selection the filter hides is let go of, so nothing acts on it later.
            if (page.selected !== null && !lib.contains(page.selected))
                page.selected = null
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
            groupDialog.create()
        }
    }

    PersonalizeDialog {
        id: personalize
    }

    GroupDialog {
        id: groupDialog
        property var pending: null
        onCreated: name => {
            if (pending)
                Library.setGroup(pending, name)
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
            firstRow: row ? (row.kind === "header" ? ["group " + row.group] : row.names) : []
        }
    }

    function labFilter(key) {
        lib.filter = key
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

    function create(how) {
        page.createRequested(how)
    }

    Keys.onPressed: event => {
        const step = page.shownView === "grid" ? page.gridColumns : 1
        if (event.key === Qt.Key_Right) {
            moveSelection(page.shownView === "grid" ? 1 : 0)
        } else if (event.key === Qt.Key_Left) {
            moveSelection(page.shownView === "grid" ? -1 : 0)
        } else if (event.key === Qt.Key_Down) {
            moveSelection(step)
        } else if (event.key === Qt.Key_Up) {
            moveSelection(-step)
        } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && page.target) {
            if (event.modifiers & Qt.ControlModifier)
                page.openInstance(page.target)
            else
                Library.launch(page.target)
        } else if (event.key === Qt.Key_Space && page.target) {
            page.openInstance(page.target)
        } else if (event.key === Qt.Key_Delete && page.target) {
            page.removeInstance(page.target)
        } else if (event.key === Qt.Key_Menu && page.target) {
            showMenu(page.target, list, page.gutter, 80)
        } else {
            return
        }
        event.accepted = true
    }

    // Header
    Item {
        id: header
        width: parent.width
        height: page.empty ? 92 : page.shownView === "list" && lib.rowTotal > 0 ? 166 : 138
        z: 2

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
            y: 26
            text: qsTr("Library")
            role: "display"
        }
        Label {
            anchors.left: title.right
            anchors.leftMargin: 14
            anchors.baseline: title.baseline
            visible: Library.count > 0
            text: Library.loaded ? Format.count(Library.count, qsTr("1 instance"), qsTr("%1 instances")) + "  /  " + qsTr("%1 h played").arg(Format.hours(Library.totalPlaytime))
                                 : page.loadingText
            role: "meta"
            color: Theme.textDim
        }

        // The one violet action on this page, unless the empty state offers the same thing.
        Button {
            id: createButton
            objectName: "newInstanceButton"
            anchors.right: parent.right
            anchors.rightMargin: page.gutter
            y: 28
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
                        shortcut: "Ctrl+N"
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
                        text: qsTr("Bring in from another launcher")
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

        Row {
            id: tools
            visible: !page.empty
            x: page.gutter
            y: 86
            spacing: 8

            SearchField {
                id: search
                objectName: "librarySearch"
                width: 250
                placeholderText: qsTr("Filter instances")
                hint: "Ctrl F"
                // With nothing to move to the arrow stays here, so Esc still clears the text.
                Keys.onDownPressed: event => {
                    if (lib.matchCount === 0) {
                        event.accepted = true
                        return
                    }
                    list.forceActiveFocus()
                    page.moveSelection(0)
                }
            }

            Item { width: 4; height: 1 }

            Repeater {
                id: chipRepeater
                model: page.filterChoices
                onItemAdded: Qt.callLater(page.fitChips)

                Chip {
                    required property var modelData
                    required property int index
                    visible: index < page.chipsShown
                    anchors.verticalCenter: parent.verticalCenter
                    quiet: true
                    text: modelData.label
                    iconName: modelData.icon
                    checked: lib.filter === modelData.key
                    onClicked: lib.filter = modelData.key
                    onImplicitWidthChanged: Qt.callLater(page.fitChips)
                }
            }

            // Whatever did not fit.
            Button {
                id: filterButton
                objectName: "filterMenuButton"
                visible: page.hiddenChoices.length > 0
                anchors.verticalCenter: parent.verticalCenter
                size: "sm"
                iconName: "list-filter"
                text: page.hiddenActive > 0 ? qsTr("Filters %1").arg(page.hiddenActive) : qsTr("Filters")
                onClicked: filterMenu.popup(filterButton, 0, filterButton.height + 6)

                // The chips that did not fit; the list follows the window.
                LazyMenu {
                    id: filterMenu
                    menu: Menu {
                        id: filterMenuBody

                        Instantiator {
                            model: page.hiddenChoices
                            delegate: MenuItem {
                                required property var modelData
                                text: modelData.label
                                iconName: modelData.icon
                                checkable: true
                                checked: lib.filter === modelData.key
                                onTriggered: lib.filter = modelData.key
                            }
                            onObjectAdded: (index, object) => filterMenuBody.insertItem(index, object)
                            onObjectRemoved: (index, object) => filterMenuBody.removeItem(object)
                        }
                    }
                }
            }
        }

        Row {
            id: rightTools
            visible: !page.empty
            anchors.right: parent.right
            anchors.rightMargin: page.gutter
            anchors.verticalCenter: tools.verticalCenter
            spacing: 8

            Button {
                id: sortButton
                variant: "ghost"
                iconName: "arrow-down-up"
                text: page.sortLabels[lib.sort]
                tip: qsTr("Sort by")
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
                    }
                }
            }
            IconButton {
                iconName: "folders"
                active: lib.grouped
                quiet: true
                tip: lib.grouped ? qsTr("Stop grouping") : qsTr("Group instances")
                onClicked: lib.grouped = !lib.grouped
            }
            Segmented {
                objectName: "viewToggle"
                value: page.view
                options: [
                    { value: "grid", icon: "layout-grid", tip: qsTr("Grid") },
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
            height: page.cardHeight + page.gap

            function cardAt(index) {
                return cards.itemAt(index)
            }

            Row {
                x: page.gutter
                spacing: page.gap

                Repeater {
                    id: cards
                    model: page.gridColumns

                    InstanceCard {
                        id: cardView
                        required property int index
                        width: page.cardWidth
                        // The token is what says this row now holds other cards.
                        instance: { cardItem.token; return lib.cardAt(cardItem.index, index) }
                        selected: instance !== null && page.selected === instance
                        focusRing: list.activeFocus
                        menuOpen: menu.opened && menu.instance === instance
                        onOpened: {
                            page.selected = instance
                            page.openInstance(instance)
                        }
                        onMenuRequested: (x, y) => page.showMenu(instance, cardView, x, y)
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
                focusRing: list.activeFocus
                menuOpen: menu.opened && menu.instance === instance
                onOpened: {
                    page.selected = instance
                    page.openInstance(instance)
                }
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
            const count = shownView === "grid" ? gridColumns : 1
            for (let c = 0; c < count; c++) {
                const card = row.cardAt(c)
                if (card && card.instance)
                    out.push({ id: card.instance.instanceId, item: card })
            }
        }
        return out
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
                name: item.name, icon: item.icon, cover: item.cover, coverColor: Qt.rgba(tint.r, tint.g, tint.b, tint.a), mcVersion: item.mcVersion,
                loader: item.loader, versionKnown: item.versionKnown, needsAttention: false, running: false, launching: false,
                updateCount: 0, shareRole: "", pinned: false, lastPlayed: item.lastPlayed, stage: "", progress: 0, playtime: item.playtime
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
                sourceComponent: page.shownView === "grid" ? ghostCardView : ghostRowView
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
        }
    }

    ListView {
        id: list
        objectName: "libraryList"
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        clip: true
        topMargin: 6
        bottomMargin: 28
        model: page.swapping ? null : lib.rows
        reuseItems: true
        cacheBuffer: 600
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        focus: true
        visible: lib.rowTotal > 0

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Instances")
        Accessible.description: Format.count(lib.matchCount, qsTr("1 instance"), qsTr("%1 instances"))

        SmoothWheel {
            flickable: list
            enabled: page.active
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
                delegate: page.shownView === "grid" ? cardRow : listRow
            }
        }
    }

    EmptyState {
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        visible: page.empty
        scene: Qt.resolvedUrl("scene-empty.png")
        title: qsTr("Your library is empty")
        detail: qsTr("An instance is one copy of Minecraft with its own version, mods and worlds. Make one, or bring over what you already have.")

        Button {
            variant: "primary"
            iconName: "plus"
            text: qsTr("Create an instance")
            onClicked: page.create("create")
        }
        Button {
            iconName: "arrow-right-left"
            text: qsTr("Bring in from another launcher")
            onClicked: App.pages.indexOf("onboarding") >= 0 ? Setup.begin("import") : page.createRequested("launchers")
        }
    }

    EmptyState {
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        visible: Library.count > 0 && lib.matchCount === 0 && lib.rowTotal === 0
        iconName: "search-x"
        title: search.text.length > 0 ? qsTr("Nothing matches \"%1\"").arg(search.text) : qsTr("Nothing here yet")
        detail: !Library.loaded ? qsTr("Your instances are still loading (%1). More may match once they are all in.").arg(page.arrivedText)
              : search.text.length > 0 ? qsTr("Check the spelling, or search by Minecraft version, loader or group name.") : qsTr("No instance fits this filter.")

        Button {
            iconName: "x"
            text: qsTr("Clear filters")
            onClicked: page.clearFilters()
        }
    }
}
