import QtQuick
import QtQuick.Effects
import Portal
import Portal.Backend
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords

// Mods, resource packs, shader packs and data packs in one list.
FocusScope {
    id: tab

    property var host: null
    readonly property var inst: host.instance
    readonly property var content: host.detail.content
    readonly property real scrollY: list.visible ? list.contentY - list.originY + list.topMargin : 0

    readonly property int barHeight: 100
    readonly property var kindWords: ({
        "mod": { one: qsTr("1 mod"), many: qsTr("%1 mods"), search: qsTr("Search mods") },
        "resourcepack": { one: qsTr("1 resource pack"), many: qsTr("%1 resource packs"), search: qsTr("Search resource packs") },
        "shaderpack": { one: qsTr("1 shader pack"), many: qsTr("%1 shader packs"), search: qsTr("Search shader packs") },
        "datapack": { one: qsTr("1 data pack"), many: qsTr("%1 data packs"), search: qsTr("Search data packs") }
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

    function selectedItems() {
        return content.items.filter(it => selection[it.fileId] === true)
    }

    function setSelection(next) {
        selection = next
        selectionCount = Object.keys(next).length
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
        else
            selectOnly(to)
        list.positionViewAtIndex(to, ListView.Contain)
        // Rows hide under the pinned toolbar; nudge so the cursor clears it.
        const top = list.contentY + tab.host.inset + tab.barHeight
        const rowY = list.originY + to * 44
        if (rowY < top)
            list.contentY = rowY - tab.host.inset - tab.barHeight
    }

    // Changes that add or remove rows rebuild the list; keep the scroll position.
    function keepScroll(action) {
        const y = list.contentY
        action()
        list.contentY = Math.max(list.originY - list.topMargin, Math.min(y, list.originY + list.contentHeight - list.height + list.bottomMargin))
    }

    function removeSelected() {
        const gone = selectedItems()
        keepScroll(() => content.remove(gone))
        const changeId = content.history.length > 0 ? content.history[0].changeId : ""
        clearSelection()
        host.offerUndo(gone.length === 1 ? qsTr("Removed %1").arg(gone[0].name) : qsTr("Removed %1 files").arg(gone.length), () => keepScroll(() => content.undo(changeId)))
    }

    function showMenu(index, item, x, y) {
        if (selection[view.itemAt(index).fileId] !== true)
            selectOnly(index)
        rowMenu.target = view.itemAt(index)
        rowMenu.popup(item, x, y)
    }

    // A Repeater inside a Menu cannot follow a list that changes while the menu exists,
    // so menus that list loadouts or groups are filled each time they open.
    // make(entry) gives the properties of one item.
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

    function showUpdates() {
        view.kind = "mod"
        view.filter = "updates"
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
        return {
            kind: view.kind,
            shown: view.count,
            all: view.filterCounts.all,
            selected: selectionCount,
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
                showMenu(c.index || 0, list, tab.host.gutter + 200, tab.host.fullInset + tab.barHeight + 20 + (c.index || 0) * 44)
        } else if (c.what === "pin") {
            // The version list has to have been asked for and answered first (the "versions" step).
            const held = c.name ? content.find(c.name) : view.itemAt(c.index || 0)
            const known = held ? content.versionsFor(held) : []
            const pick = c.current ? known.find(v => v.current) : known[c.depth || 0]
            if (held && pick)
                content.pinTo(held, pick.version)
        } else if (c.what === "enable") {
            const row = view.itemAt(c.index || 0)
            if (row)
                content.setEnabled([row], c.on !== false)
        } else if (c.what === "unpin") {
            const held = c.name ? content.find(c.name) : view.itemAt(c.index || 0)
            if (held)
                content.unpin([held])
        }
    }

    Component {
        id: menuEntry

        MenuItem {
            property var run: null
            onTriggered: if (run) run()
        }
    }

    InstanceContentView {
        id: view
        source: tab.content
        search: search.text
        onArranged: {
            tab.cursor = -1
            tab.anchorIndex = -1
        }
    }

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

        SmoothWheel {
            flickable: list
        }
        ScrollBar.vertical: ScrollBar {
            topPadding: tab.host.inset + tab.barHeight + 3
        }

        Keys.onPressed: event => {
            const shift = event.modifiers & Qt.ShiftModifier
            const page = Math.max(1, Math.floor((list.height - tab.host.inset - tab.barHeight) / 44) - 1)
            switch (event.key) {
            case Qt.Key_Down: tab.moveCursor(1, shift); break
            case Qt.Key_Up: tab.moveCursor(-1, shift); break
            case Qt.Key_PageDown: tab.moveCursor(page, shift); break
            case Qt.Key_PageUp: tab.moveCursor(-page, shift); break
            case Qt.Key_Home: tab.moveCursor(-view.count, shift); break
            case Qt.Key_End: tab.moveCursor(view.count, shift); break
            case Qt.Key_Space:
            case Qt.Key_Return:
            case Qt.Key_Enter: {
                const picked = tab.selectedItems()
                if (picked.length > 0)
                    tab.content.setEnabled(picked, !picked.every(it => it.enabled))
                break
            }
            case Qt.Key_A:
                if (!(event.modifiers & Qt.ControlModifier))
                    return
                tab.selectAll()
                break
            case Qt.Key_Delete:
                if (tab.selectionCount === 0)
                    return
                tab.removeSelected()
                break
            case Qt.Key_Escape:
                if (tab.selectionCount === 0)
                    return
                tab.clearSelection()
                break
            case Qt.Key_Menu:
                if (tab.cursor < 0)
                    return
                tab.showMenu(tab.cursor, list, tab.host.gutter + 60, tab.host.inset + tab.barHeight + 20)
                break
            default:
                return
            }
            event.accepted = true
        }

        // A list gives its rows no x of their own, so the row sits inside a full width slot.
        delegate: Item {
            id: slot

            required property var modelData
            required property int index

            width: list.width
            height: 44

            InstanceContentRow {
                id: rowItem
                x: tab.host.gutter - 10
                width: tab.host.usable + 20
                height: parent.height
                item: slot.modelData
                tint: tab.host.tint
                selected: tab.selection[slot.modelData.fileId] === true
                selecting: tab.selectionCount > 0
                current: tab.cursor === slot.index && list.activeFocus
                menuOpen: rowMenu.opened && rowMenu.target === slot.modelData
                onPicked: modifiers => tab.pick(slot.index, modifiers)
                onToggled: tab.toggle(slot.index)
                onMenuRequested: (x, y) => tab.showMenu(slot.index, rowItem, x, y)
                onUpdateRequested: tab.content.update([slot.modelData])
                onSwitched: on => tab.content.setEnabled([slot.modelData], on)
            }
        }
    }

    // Loading: rows that hold the place of the real ones.
    Column {
        visible: tab.content.loading
        x: tab.host.gutter
        y: tab.host.fullInset + tab.barHeight + 8
        spacing: 16

        Repeater {
            model: 9

            Row {
                required property int index
                spacing: 12
                Skeleton { width: 28; height: 28; radius: 7 }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Skeleton { width: 150 + (index * 53) % 130; height: 10 }
                    Skeleton { width: 90 + (index * 31) % 60; height: 8 }
                }
            }
        }
    }

    EmptyState {
        anchors.fill: parent
        anchors.topMargin: tab.host.inset + tab.barHeight
        visible: !tab.content.loading && view.count === 0 && view.filterCounts.all === 0
        iconName: view.kind === "mod" ? "blocks" : view.kind === "resourcepack" ? "image" : view.kind === "shaderpack" ? "sun" : "database"
        title: {
            if (view.kind === "mod")
                return tab.inst && tab.inst.loader === "Vanilla" ? qsTr("This instance runs vanilla Minecraft") : qsTr("No mods yet")
            return view.kind === "resourcepack" ? qsTr("No resource packs yet") : view.kind === "shaderpack" ? qsTr("No shader packs yet") : qsTr("No data packs yet")
        }
        detail: {
            if (view.kind === "mod")
                return tab.inst && tab.inst.loader === "Vanilla" ? qsTr("Mods need a loader such as Fabric or NeoForge. Add one and this list fills up.")
                                                                  : qsTr("Browse Modrinth and CurseForge, or drop .jar files onto this window.")
            return view.kind === "resourcepack" ? qsTr("Resource packs change how the game looks and sounds. Browse for one, or drop a .zip here.")
                 : view.kind === "shaderpack" ? qsTr("Shader packs add lighting and shadows. They need Iris or OptiFine to work.")
                 : qsTr("Data packs change the rules of a world. Browse for one, or drop a .zip here.")
        }

        Button {
            variant: "primary"
            iconName: "plus"
            text: qsTr("Add content")
            onClicked: tab.host.addContent(view.kind)
        }
        Button {
            visible: view.kind === "mod" && tab.inst !== null && tab.inst.loader === "Vanilla"
            iconName: "puzzle"
            objectName: "installLoader"
            text: qsTr("Install a mod loader")
            onClicked: tab.host.changeGame("loader")
        }
    }

    EmptyState {
        anchors.fill: parent
        anchors.topMargin: tab.host.inset + tab.barHeight
        visible: !tab.content.loading && view.count === 0 && view.filterCounts.all > 0
        iconName: "search-x"
        title: search.text.length > 0 ? qsTr("Nothing matches \"%1\"").arg(search.text) : qsTr("Nothing here")
        detail: search.text.length > 0 ? qsTr("Search looks at names, authors, file names and groups.") : qsTr("No file fits this filter.")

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

        Tabs {
            id: kinds
            accent: tab.host.tint
            objectName: "contentKinds"
            x: tab.host.gutter - 12
            y: 6
            width: parent.width - x - tab.host.gutter + 12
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
                text: tab.width > 1000 ? qsTr("History") : ""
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
                objectName: "checkAllModUpdates"
                visible: view.kind === "mod"
                enabled: !tab.content.checking && !tab.content.loading && !tab.content.updating
                iconName: "refresh-cw"
                text: tab.width > 1100 ? (tab.content.checking ? qsTr("Checking...") : qsTr("Check updates")) : ""
                tip: tab.content.checking ? qsTr("Checking all mods for updates") : qsTr("Check every mod for compatible updates")
                onClicked: tab.content.check()
            }
            Button {
                id: loadoutButton
                objectName: "contentLoadout"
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
            Button {
                objectName: "addContent"
                iconName: "plus"
                text: tab.width > 900 ? qsTr("Add content") : ""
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
                hint: "Ctrl F"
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
                    { key: "updates", label: qsTr("Updates") }
                ]

                InstanceFilterChip {
                    required property var modelData
                    anchors.verticalCenter: parent.verticalCenter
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
                text: view.matchCount === view.filterCounts.all ? Format.count(view.matchCount, tab.kindWords[view.kind].one, tab.kindWords[view.kind].many)
                                                               : qsTr("%1 of %2").arg(InstanceWords.count(view.matchCount)).arg(InstanceWords.count(view.filterCounts.all))
                role: "small"
                tabular: true
                color: Theme.textDim
            }
            Button {
                id: sortButton
                variant: "ghost"
                iconName: "arrow-down-up"
                text: sortMenu.labels[view.sort]
                tip: qsTr("Sort by")
                onClicked: sortMenu.popup(sortButton, sortButton.width - sortMenu.width, sortButton.height + 6)

                Menu {
                    id: sortMenu
                    readonly property var labels: ({
                        "name": qsTr("Name"),
                        "added": qsTr("Recently added"),
                        "author": qsTr("Author"),
                        "size": qsTr("File size"),
                        "group": qsTr("Group")
                    })
                    Instantiator {
                        model: ["name", "added", "author", "size", "group"]
                        delegate: MenuItem {
                            required property string modelData
                            text: sortMenu.labels[modelData]
                            checkable: true
                            checked: view.sort === modelData
                            onTriggered: view.sort = modelData
                        }
                        onObjectAdded: (index, object) => sortMenu.insertItem(index, object)
                        onObjectRemoved: (index, object) => sortMenu.removeItem(object)
                    }
                }
            }
        }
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

        RectangularShadow {
            anchors.fill: bulkPanel
            offset.y: 12
            radius: bulkPanel.radius
            blur: 34
            color: Qt.rgba(0, 0, 0, Theme.dark ? 0.55 : 0.2)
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
                onClicked: tab.content.setEnabled(bulk.picked, true)
            }
            Button {
                variant: "ghost"
                iconName: "toggle-left"
                text: qsTr("Disable")
                onClicked: tab.content.setEnabled(bulk.picked, false)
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
                text: tab.width > 900 ? qsTr("Move to group") : qsTr("Group")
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
                        text: qsTr("New group...")
                        iconName: "plus"
                        onTriggered: newGroup.open()
                    }
                    MenuItem {
                        text: qsTr("No group")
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
        readonly property bool many: tab.selectionCount > 1

        MenuItem {
            text: rowMenu.target && rowMenu.target.enabled ? qsTr("Disable") : qsTr("Enable")
            iconName: rowMenu.target && rowMenu.target.enabled ? "toggle-left" : "toggle-right"
            shortcut: "Space"
            onTriggered: tab.content.setEnabled(tab.selectedItems(), !rowMenu.target.enabled)
        }
        MenuItem {
            visible: rowMenu.target !== null && rowMenu.target.hasUpdate
            height: visible ? implicitHeight : 0
            text: rowMenu.target ? qsTr("Update to %1").arg(rowMenu.target.updateVersion) : ""
            iconName: "arrow-up"
            onTriggered: tab.content.update(tab.selectedItems())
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
            onTriggered: tab.content.unpin(tab.selectedItems())
        }
        Menu {
            id: rowGroupMenu
            property int dynamic: 0
            enabled: view.kind === "mod"
            title: qsTr("Move to group")
            onAboutToShow: tab.fillMenu(rowGroupMenu, tab.content.groups, g => ({
                text: g,
                checkable: true,
                checked: rowMenu.target !== null && rowMenu.target.group === g,
                run: () => tab.content.setGroup(tab.selectedItems(), g)
            }), { text: qsTr("No groups yet"), enabled: false })

            MenuSeparator {}
            MenuItem {
                text: qsTr("New group...")
                iconName: "plus"
                onTriggered: newGroup.open()
            }
        }
        MenuSeparator {}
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
            iconName: "trash-2"
            destructive: true
            shortcut: "Del"
            onTriggered: tab.removeSelected()
        }
    }

    InstanceVersionDialog {
        id: versionDialog
        content: tab.content
        onPicked: version => tab.content.pinTo(versionDialog.item, version)
        onUnpinRequested: tab.content.unpin([versionDialog.item])
    }

    Dialog {
        id: newGroup
        title: qsTr("New group")
        subtitle: qsTr("A tag for the mods you have selected. It shows on their rows and in search.")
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
            tab.content.setGroup(tab.selectedItems(), name)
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
                text: qsTr("Create group")
                enabled: groupName.text.trim().length > 0
                onClicked: newGroup.commit()
            }
        ]
    }

    Dialog {
        id: saveLoadout
        title: qsTr("Save a loadout")
        subtitle: qsTr("Remembers which mods are on right now, so you can come back to this set in one click.")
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
