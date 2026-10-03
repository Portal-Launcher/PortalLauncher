import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../Format.js" as Format

// Discover: find modpacks, mods, resource packs, shaders and data packs on
// Modrinth and CurseForge and install them without leaving the window.
// args: { instanceId, type, query, project }
FocusScope {
    id: page

    property var args: ({})

    signal navigate(string page, var args)
    signal backRequested()
    signal openInstance(var instance)

    // What is being browsed
    property string type: "modpack"
    property string source: "all"           // all, modrinth, curseforge
    property string sort: "relevance"
    property string view: "list"            // list, grid
    property var versions: []
    property var loaders: []
    property var categories: []
    property string environment: ""         // "", client, server
    property bool openSource: false
    property bool browsing: false           // results with nothing typed, after "See all"
    property string appliedQuery: ""

    // Where things get installed, and whether results are held to what fits there
    property string contextId: ""
    property bool compatOnly: true
    property string projectId: ""

    readonly property var context: contextId !== "" ? Library.byId(contextId) : null
    readonly property string typed: search.text.trim()
    readonly property int filterCount: versions.length + loaders.length + categories.length + (environment !== "" ? 1 : 0) + (openSource ? 1 : 0)
    readonly property bool showFront: context === null && typed === "" && filterCount === 0 && source === "all" && !browsing
    readonly property bool busy: !showFront && (typed !== appliedQuery || Discover.searchState === "loading" || Discover.searchState === "idle")
    readonly property bool failed: !showFront && !busy && Discover.searchState === "error"
    readonly property bool empty: !showFront && !busy && Discover.searchState === "ready" && Discover.total === 0

    readonly property int gutter: 28
    readonly property bool wide: width >= 980
    readonly property real usable: Math.max(240, width - gutter * 2)
    readonly property real areaX: wide ? gutter + 208 + 28 : gutter
    readonly property real areaWidth: Math.max(240, width - areaX - gutter)
    readonly property int gap: 14
    readonly property int columns: Math.max(1, Math.floor((areaWidth + gap) / (264 + gap)))
    readonly property real bodyTop: header.height + 16

    readonly property var tabList: Discover.types.filter(t => contextId === "" || t.key !== "modpack")
    readonly property string typeLabel: {
        for (const t of Discover.types) {
            if (t.key === type)
                return t.label
        }
        return ""
    }
    readonly property var sortLabels: ({
        "relevance": qsTr("Relevance"),
        "downloads": qsTr("Downloads"),
        "follows": qsTr("Follows"),
        "newest": qsTr("Newest"),
        "updated": qsTr("Recently updated")
    })
    readonly property string sourceText: source === "all" ? qsTr("Modrinth and CurseForge") : Discover.sourceName(source)

    // Active filters, as the chips above the results.
    readonly property var chips: {
        const out = []
        for (const c of categories)
            out.push({ list: "categories", value: c, label: Discover.categoryLabel(c) })
        for (const v of versions)
            out.push({ list: "versions", value: v, label: v })
        for (const l of loaders)
            out.push({ list: "loaders", value: l, label: Discover.loaderLabel(l) })
        if (environment !== "")
            out.push({ list: "environment", value: "", label: environment === "client" ? qsTr("Runs on client") : qsTr("Runs on server") })
        if (openSource)
            out.push({ list: "openSource", value: "", label: qsTr("Open source") })
        if (source !== "all")
            out.push({ list: "source", value: "", label: qsTr("%1 only").arg(Discover.sourceName(source)) })
        return out
    }

    // What to try when a search comes back empty.
    readonly property var suggestions: {
        const out = []
        if (context !== null && compatOnly)
            out.push({ label: qsTr("Include what doesn't fit %1").arg(context.name), icon: "", run: () => page.compatOnly = false })
        if (categories.length > 0)
            out.push({ label: categories.length === 1 ? qsTr("Drop %1").arg(Discover.categoryLabel(categories[0])) : qsTr("Drop the categories"), icon: "x", run: () => page.categories = [] })
        if (versions.length > 0)
            out.push({ label: versions.length === 1 ? qsTr("Drop %1").arg(versions[0]) : qsTr("Any game version"), icon: "x", run: () => page.versions = [] })
        if (loaders.length > 0)
            out.push({ label: loaders.length === 1 ? qsTr("Drop %1").arg(Discover.loaderLabel(loaders[0])) : qsTr("Any loader"), icon: "x", run: () => page.loaders = [] })
        if (environment !== "" || openSource)
            out.push({ label: qsTr("Clear all filters"), icon: "x", run: () => page.clearFilters() })
        if (source !== "all")
            out.push({ label: source === "modrinth" ? qsTr("Try CurseForge") : qsTr("Try Modrinth"), icon: "arrow-right-left", run: () => page.source = page.source === "modrinth" ? "curseforge" : "modrinth" })
        return out.slice(0, 3)
    }

    function focusSearch() {
        search.forceActiveFocus()
        search.selectAll()
    }

    function toggle(list, value) {
        const next = page[list].slice()
        const at = next.indexOf(value)
        if (at >= 0)
            next.splice(at, 1)
        else
            next.push(value)
        page[list] = next
    }

    function removeChip(chip) {
        if (chip.list === "environment")
            environment = ""
        else if (chip.list === "openSource")
            openSource = false
        else if (chip.list === "source")
            source = "all"
        else
            toggle(chip.list, chip.value)
    }

    function clearFilters() {
        versions = []
        loaders = []
        categories = []
        environment = ""
        openSource = false
        source = "all"
    }

    function filters() {
        return {
            type: type, source: source, sort: sort,
            gameVersions: versions, loaders: loaders, categories: categories,
            environment: environment, openSource: openSource,
            compatibleWith: context !== null && compatOnly ? contextId : ""
        }
    }

    property string lastKey: ""
    property string frontType: ""

    function schedule() {
        Qt.callLater(refresh)
    }

    function refresh() {
        if (showFront) {
            if (frontType !== type || Discover.frontState === "error" || Discover.frontState === "idle") {
                frontType = type
                Discover.loadFront(type)
            }
            return
        }
        const key = JSON.stringify([appliedQuery, filters(), Discover.dataset])
        if (key === lastKey && Discover.searchState !== "error" && Discover.searchState !== "idle")
            return
        lastKey = key
        results.currentIndex = -1
        Discover.search(appliedQuery, filters())
    }

    function retry() {
        lastKey = ""
        if (showFront)
            Discover.loadFront(type)
        else
            Discover.retrySearch()
    }

    function applyArgs() {
        const a = args || {}
        const ctx = a.instanceId && Library.byId(a.instanceId) ? a.instanceId : ""
        if (ctx !== contextId) {
            contextId = ctx
            compatOnly = true
        }
        if (a.type && a.type !== type)
            type = a.type
        if (contextId !== "" && type === "modpack")
            type = "mod"
        if (a.query !== undefined && a.query !== search.text) {
            search.text = a.query
            appliedQuery = typed
        }
        const next = a.project || ""
        if (next !== projectId) {
            projectId = next
            if (next === "")
                Qt.callLater(restoreFocus)
        }
        schedule()
    }

    function restoreFocus() {
        if (projectId !== "")
            return
        if (results.visible && results.currentIndex >= 0)
            results.forceActiveFocus()
        else
            page.forceActiveFocus()
    }

    function showProject(hit) {
        const next = Object.assign({}, args)
        next.project = typeof hit === "string" ? hit : hit.id
        page.navigate("discover", next)
    }

    // Installs straight away when it is clear where to; asks otherwise.
    function install(hit, anchor) {
        if (hit.type === "modpack") {
            const made = Discover.status(hit.id, "")
            if (made.state === "installed")
                openInstance(Library.byId(made.instanceId))
            else
                Discover.install(hit.id, "", "")
        } else if (contextId !== "") {
            const here = Discover.status(hit.id, contextId)
            if (here.state === "available" || here.state === "update")
                Discover.install(hit.id, contextId, "")
        } else {
            picker.openFor(hit, anchor)
        }
    }

    function seeAll(section) {
        if (section.version !== "")
            versions = [section.version]
        if (section.loader !== "")
            loaders = [section.loader]
        sort = section.sort
        browsing = true
    }

    function hitAt(index) {
        return index >= 0 && index < Discover.results.count ? Discover.results.get(index).modelData : null
    }

    function focusResults() {
        if (showFront) {
            front.focusFirst()
            return
        }
        if (Discover.results.count === 0)
            return
        results.forceActiveFocus()
        if (results.currentIndex < 0)
            results.currentIndex = 0
    }

    function stepBack() {
        if (search.text.length > 0) {
            search.clear()
            search.forceActiveFocus()
            return true
        }
        if (browsing) {
            browsing = false
            clearFilters()
            sort = "relevance"
            return true
        }
        return false
    }

    // For scripted runs of the lab.
    function lab(command) {
        Discover.lab(command)
        if (command.op === "dataset")
            schedule()
    }

    onArgsChanged: applyArgs()
    onVisibleChanged: if (visible) forceActiveFocus()
    Component.onCompleted: schedule()

    onTypeChanged: {
        categories = []
        loaders = loaders.filter(l => Discover.loadersFor(type).some(o => o.key === l))
        if (sort !== "relevance" && !browsing)
            sort = "relevance"
        schedule()
    }
    onSourceChanged: schedule()
    onSortChanged: schedule()
    onVersionsChanged: schedule()
    onLoadersChanged: schedule()
    onCategoriesChanged: schedule()
    onEnvironmentChanged: schedule()
    onOpenSourceChanged: schedule()
    onBrowsingChanged: schedule()
    onContextIdChanged: schedule()
    onCompatOnlyChanged: schedule()
    onAppliedQueryChanged: schedule()
    onShowFrontChanged: schedule()

    Keys.onPressed: event => {
        if (projectId !== "")
            return
        const plain = !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
        if (event.key === Qt.Key_Escape) {
            event.accepted = stepBack()
        } else if (event.key === Qt.Key_Slash && plain) {
            focusSearch()
            event.accepted = true
        } else if (event.key === Qt.Key_Down && plain) {
            focusResults()
            event.accepted = true
        } else if (plain && event.text.length === 1 && event.text.charCodeAt(0) > 32 && !search.activeFocus) {
            // Typing anywhere on the page starts a search.
            search.forceActiveFocus()
            search.insert(search.length, event.text)
            event.accepted = true
        }
    }

    Timer {
        id: debounce
        interval: 220
        onTriggered: page.appliedQuery = page.typed
    }

    Item {
        id: browse
        anchors.fill: parent
        visible: page.projectId === ""

        Item {
            id: header
            width: parent.width
            height: 126 + (contextBar.visible ? 58 : 0)

            Label {
                id: title
                x: page.gutter
                y: 25
                text: qsTr("Discover")
                role: "display"
            }

            DiscoverSearchField {
                id: search
                objectName: "discoverSearch"
                x: title.x + title.width + 22
                y: 22
                width: sourceSwitch.x - x - 14
                placeholderText: page.context !== null ? qsTr("Search %1 for %2").arg(page.typeLabel.toLowerCase()).arg(page.context.name) : qsTr("Search %1").arg(page.typeLabel.toLowerCase())
                busy: page.busy
                onTextChanged: debounce.restart()
                onAccepted: {
                    debounce.stop()
                    page.appliedQuery = page.typed
                }
                Keys.onDownPressed: page.focusResults()
            }

            Segmented {
                id: sourceSwitch
                objectName: "discoverSource"
                anchors.right: parent.right
                anchors.rightMargin: page.gutter
                y: 27
                value: page.source
                options: [
                    { value: "all", label: qsTr("All"), tip: qsTr("Search Modrinth and CurseForge") },
                    { value: "modrinth", label: "Modrinth", tip: qsTr("Only Modrinth") },
                    { value: "curseforge", label: "CurseForge", tip: qsTr("Only CurseForge") }
                ]
                onPicked: v => {
                    page.source = v
                    value = Qt.binding(() => page.source)
                }
            }

            Tabs {
                id: typeTabs
                objectName: "discoverTabs"
                x: page.gutter
                y: 78
                width: page.usable
                tabs: page.tabList
                current: page.type
                onPicked: key => {
                    page.type = key
                    current = Qt.binding(() => page.type)
                }
            }

            Button {
                id: filtersButton
                objectName: "discoverFiltersButton"
                visible: !page.wide
                anchors.right: parent.right
                anchors.rightMargin: page.gutter
                y: 78
                iconName: "sliders-horizontal"
                text: page.filterCount > 0 ? qsTr("Filters  %1").arg(page.filterCount) : qsTr("Filters")
                onClicked: filterPanel.visible ? filterPanel.close() : filterPanel.open()
            }

            // Says where installs go while Discover is open for one instance.
            Rectangle {
                id: contextBar
                objectName: "discoverContext"
                visible: page.context !== null
                x: page.gutter
                y: 130
                width: page.usable
                height: 46
                radius: Theme.radiusLg
                color: Theme.accentWash
                border.width: 1
                border.color: Theme.accentLine

                Accessible.role: Accessible.Grouping
                Accessible.name: page.context ? qsTr("Adding to %1, Minecraft %2, %3").arg(page.context.name).arg(page.context.mcVersion).arg(page.context.loader) : ""

                Rectangle {
                    id: contextTile
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    width: 28
                    height: 28
                    radius: 7
                    color: Theme.sunken

                    Image {
                        anchors.fill: parent
                        anchors.margins: 3
                        source: page.context ? page.context.icon : ""
                        sourceSize: Qt.size(48, 48)
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                    }
                }
                Label {
                    id: addingTo
                    x: 48
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Adding to")
                    color: Theme.textMuted
                }
                Label {
                    id: contextName
                    anchors.left: addingTo.right
                    anchors.leftMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, Math.max(60, contextTools.x - x - contextMeta.width - 24))
                    text: page.context ? page.context.name : ""
                    role: "strong"
                    font.weight: Font.DemiBold
                }
                Row {
                    id: contextMeta
                    anchors.left: contextName.right
                    anchors.leftMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    Label {
                        text: page.context ? page.context.mcVersion : ""
                        role: "meta"
                        color: Theme.textMuted
                    }
                    Label {
                        text: page.context ? page.context.loader : ""
                        role: "meta"
                        color: page.context ? Theme.loaderColor(page.context.loader) : Theme.textDim
                    }
                }

                Row {
                    id: contextTools
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 10

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: page.compatOnly ? qsTr("Only what works here") : qsTr("Showing everything")
                        role: "small"
                        color: Theme.textMuted
                    }
                    Switch {
                        objectName: "discoverCompat"
                        anchors.verticalCenter: parent.verticalCenter
                        checked: page.compatOnly
                        Accessible.name: qsTr("Only show what works with this instance")
                        onClicked: {
                            page.compatOnly = !page.compatOnly
                            checked = Qt.binding(() => page.compatOnly)
                        }
                    }
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 1
                        height: 18
                        color: Theme.accentLine
                    }
                    IconButton {
                        anchors.verticalCenter: parent.verticalCenter
                        extent: 30
                        iconName: "x"
                        iconSize: 15
                        tip: qsTr("Stop adding to this instance")
                        onClicked: {
                            const next = Object.assign({}, page.args)
                            delete next.instanceId
                            page.navigate("discover", next)
                        }
                    }
                }
            }
        }

        // Filters, as a column on wide windows
        Loader {
            active: page.wide
            x: page.gutter
            y: page.bodyTop - 4
            width: 208 + 14
            height: page.height - y
            sourceComponent: DiscoverFilters {
                host: page
            }
        }

        // Count, sort and view, then the active filters
        Column {
            id: toolbar
            x: page.areaX
            y: page.bodyTop
            width: page.areaWidth
            visible: !page.showFront
            spacing: 10

            Item {
                width: parent.width
                height: 34

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - tools.width - 16
                    text: page.busy ? qsTr("Searching %1").arg(page.sourceText) : page.failed ? "" : Format.count(Discover.total, qsTr("1 result"), qsTr("%1 results")) + (page.appliedQuery !== "" ? qsTr(" for \"%1\"").arg(page.appliedQuery) : "")
                    role: "strong"
                    color: page.busy ? Theme.textDim : Theme.text
                }

                Row {
                    id: tools
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    Button {
                        id: sortButton
                        objectName: "discoverSort"
                        variant: "ghost"
                        iconName: "arrow-down-up"
                        text: page.sortLabels[page.sort]
                        tip: qsTr("Sort by")
                        onClicked: sortMenu.popup(sortButton, 0, sortButton.height + 6)

                        Menu {
                            id: sortMenu
                            Repeater {
                                model: ["relevance", "downloads", "follows", "newest", "updated"]
                                MenuItem {
                                    required property string modelData
                                    text: page.sortLabels[modelData]
                                    checkable: true
                                    checked: page.sort === modelData
                                    onTriggered: page.sort = modelData
                                }
                            }
                        }
                    }
                    Segmented {
                        objectName: "discoverView"
                        value: page.view
                        options: [
                            { value: "list", icon: "list", tip: qsTr("List") },
                            { value: "grid", icon: "layout-grid", tip: qsTr("Grid") }
                        ]
                        onPicked: v => {
                            page.view = v
                            value = Qt.binding(() => page.view)
                        }
                    }
                }
            }

            Flow {
                visible: page.chips.length > 0
                width: parent.width
                spacing: 6

                Repeater {
                    model: page.chips

                    DiscoverFilterChip {
                        required property var modelData
                        text: modelData.label
                        onClicked: page.removeChip(modelData)
                    }
                }
                Button {
                    visible: page.chips.length > 1
                    size: "sm"
                    variant: "ghost"
                    text: qsTr("Clear all")
                    onClicked: page.clearFilters()
                }
            }

            // One source failed, the other answered: say so instead of quietly showing less.
            Rectangle {
                visible: Discover.failedSource !== "" && !page.busy && !page.failed
                width: parent.width
                height: 40
                radius: Theme.radius
                color: Theme.alpha(Theme.warning, 0.1)
                border.width: 1
                border.color: Theme.alpha(Theme.warning, 0.35)

                Icon {
                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    name: "triangle-alert"
                    size: 15
                    color: Theme.warning
                }
                Label {
                    x: 36
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - partialRetry.width - 16
                    text: Discover.failedSource !== "" ? qsTr("%1 didn't answer. These results are from %2 only.").arg(Discover.sourceName(Discover.failedSource)).arg(Discover.sourceName(Discover.failedSource === "curseforge" ? "modrinth" : "curseforge")) : ""
                }
                Button {
                    id: partialRetry
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    variant: "ghost"
                    iconName: "refresh-cw"
                    text: qsTr("Retry")
                    onClicked: page.retry()
                }
            }
        }

        Rectangle {
            x: page.areaX
            y: results.y
            width: page.areaWidth
            height: 1
            z: 1
            color: Theme.line
            opacity: results.visible && results.contentY > results.originY + 2 ? 1 : 0

            Behavior on opacity {
                NumberAnimation { duration: Theme.fast }
            }
        }

        GridView {
            id: results
            objectName: "discoverList"
            x: page.areaX
            y: page.bodyTop + toolbar.height + 12
            width: page.width - x
            height: page.height - y
            visible: !page.showFront && !page.busy && !page.failed && !page.empty
            clip: true
            cellWidth: page.view === "grid" ? Math.floor((page.areaWidth + page.gap) / page.columns) : width
            cellHeight: page.view === "grid" ? 214 + page.gap : 100
            topMargin: 2
            bottomMargin: tray.visible ? 92 : 24
            model: Discover.results
            reuseItems: true
            cacheBuffer: 500
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: true
            keyNavigationEnabled: false
            highlightFollowsCurrentItem: false

            Accessible.role: Accessible.List
            Accessible.name: qsTr("Results")

            SmoothWheel {
                flickable: results
            }

            ScrollBar.vertical: ScrollBar {}

            onContentYChanged: {
                if (Discover.hasMore && !Discover.loadingMore && contentY + height > contentHeight - 900)
                    Discover.loadMore()
            }

            function go(to) {
                currentIndex = Math.max(0, Math.min(count - 1, to))
                positionViewAtIndex(currentIndex, GridView.Contain)
            }

            Keys.onPressed: event => {
                const across = page.view === "grid" ? page.columns : 1
                const perPage = Math.max(1, Math.floor(height / cellHeight)) * across
                if (event.key === Qt.Key_Down) {
                    go(currentIndex < 0 ? 0 : currentIndex + across)
                } else if (event.key === Qt.Key_Up) {
                    if (currentIndex < across) {
                        currentIndex = -1
                        page.focusSearch()
                    } else {
                        go(currentIndex - across)
                    }
                } else if (event.key === Qt.Key_Right && across > 1) {
                    go(currentIndex + 1)
                } else if (event.key === Qt.Key_Left && across > 1) {
                    go(currentIndex - 1)
                } else if (event.key === Qt.Key_PageDown) {
                    go(currentIndex + perPage)
                } else if (event.key === Qt.Key_PageUp) {
                    go(currentIndex - perPage)
                } else if (event.key === Qt.Key_Home) {
                    go(0)
                } else if (event.key === Qt.Key_End) {
                    go(count - 1)
                } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && currentIndex >= 0) {
                    const hit = page.hitAt(currentIndex)
                    if (event.modifiers & Qt.ControlModifier)
                        page.install(hit, currentItem)
                    else
                        page.showProject(hit)
                } else {
                    return
                }
                event.accepted = true
            }

            delegate: Item {
                id: cell

                required property var modelData
                required property int index

                readonly property bool current: GridView.isCurrentItem && results.activeFocus

                width: results.cellWidth
                height: results.cellHeight

                Loader {
                    active: page.view === "list"
                    width: page.areaWidth
                    height: cell.height
                    sourceComponent: DiscoverResultRow {
                        hit: cell.modelData
                        contextId: page.contextId
                        current: cell.current
                        showLoaders: page.context === null || !page.compatOnly
                        onOpened: {
                            results.currentIndex = cell.index
                            page.showProject(cell.modelData)
                        }
                        onInstallRequested: anchor => page.install(cell.modelData, anchor)
                    }
                }
                Loader {
                    active: page.view === "grid"
                    width: cell.width - page.gap
                    height: 214
                    sourceComponent: DiscoverResultTile {
                        hit: cell.modelData
                        contextId: page.contextId
                        current: cell.current
                        onOpened: {
                            results.currentIndex = cell.index
                            page.showProject(cell.modelData)
                        }
                        onInstallRequested: anchor => page.install(cell.modelData, anchor)
                    }
                }
            }

            footer: Item {
                width: page.areaWidth
                height: Discover.hasMore ? 56 : 0

                Row {
                    visible: Discover.hasMore
                    anchors.centerIn: parent
                    spacing: 10

                    Spinner {
                        size: 16
                        running: parent.visible && results.visible
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        text: qsTr("Loading more")
                        color: Theme.textDim
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }
        }

        // Search in flight: placeholders in the shape of what is coming.
        Flow {
            x: page.areaX
            y: results.y + 2
            width: page.areaWidth + page.gap
            height: page.height - y
            visible: page.busy
            clip: true
            spacing: page.view === "grid" ? page.gap : 8

            Repeater {
                model: page.busy ? (page.view === "grid" ? page.columns * 3 : 7) : 0

                Rectangle {
                    id: ghost
                    readonly property bool tile: page.view === "grid"
                    width: tile ? Math.floor((page.areaWidth + page.gap) / page.columns) - page.gap : page.areaWidth
                    height: tile ? 214 : 92
                    radius: Theme.radiusLg
                    color: Theme.surface
                    border.width: 1
                    border.color: Theme.line

                    Skeleton {
                        x: 16
                        y: ghost.tile ? 16 : 18
                        width: ghost.tile ? 48 : 56
                        height: width
                        radius: 12
                    }
                    Skeleton {
                        x: ghost.tile ? 76 : 88
                        y: ghost.tile ? 20 : 17
                        width: Math.min(220, parent.width - x - 30)
                        height: 14
                    }
                    Skeleton {
                        x: ghost.tile ? 16 : 88
                        y: ghost.tile ? 82 : 41
                        width: ghost.tile ? parent.width - 32 : Math.max(80, parent.width - 88 - 240)
                        height: 11
                    }
                    Skeleton {
                        x: ghost.tile ? 16 : 88
                        y: ghost.tile ? 102 : 65
                        width: ghost.tile ? parent.width * 0.6 : 180
                        height: 11
                    }
                    Skeleton {
                        x: ghost.tile ? 16 : parent.width - 166
                        y: ghost.tile ? 152 : 29
                        width: ghost.tile ? parent.width - 32 : 150
                        height: 34
                        radius: Theme.radius
                    }
                }
            }
        }

        EmptyState {
            objectName: "discoverEmpty"
            x: page.areaX
            y: results.y
            width: page.areaWidth
            height: Math.min(360, page.height - y)
            visible: page.empty
            iconName: "search-x"
            title: page.appliedQuery !== "" ? qsTr("Nothing matches \"%1\"").arg(page.appliedQuery) : qsTr("Nothing fits these filters")
            detail: {
                const where = qsTr("%1 on %2").arg(page.typeLabel).arg(page.sourceText)
                if (page.suggestions.length === 0)
                    return qsTr("Looked through %1. Check the spelling, or try a shorter search.").arg(where)
                return qsTr("Looked through %1. Loosening one of these usually helps.").arg(where)
            }

            Repeater {
                model: page.suggestions

                Button {
                    required property var modelData
                    required property int index
                    variant: index === 0 ? "primary" : "secondary"
                    iconName: modelData.icon
                    text: modelData.label
                    onClicked: modelData.run()
                }
            }
        }

        EmptyState {
            objectName: "discoverError"
            x: page.areaX
            y: results.y
            width: page.areaWidth
            height: Math.min(360, page.height - y)
            visible: page.failed || (page.showFront && Discover.frontState === "error")
            iconName: Discover.searchError === "rateLimited" ? "hourglass" : Discover.searchError === "server" ? "server-crash" : "wifi-off"
            title: Discover.searchError === "rateLimited" ? qsTr("Searching too fast") : Discover.searchError === "server" ? qsTr("%1 is having trouble").arg(page.sourceText) : qsTr("Can't reach %1").arg(page.sourceText)
            detail: Discover.searchError === "rateLimited" ? qsTr("%1 asked us to slow down. Trying again in %2 s. Your search and filters are kept.").arg(page.sourceText).arg(Discover.retryAfter)
                : Discover.searchError === "server" ? qsTr("The service answered with an error, so this one is on their side. It usually clears up within minutes.")
                : qsTr("Check your connection. Your search and filters are kept, and anything already in the install queue keeps its place.")

            Button {
                variant: "primary"
                iconName: "refresh-cw"
                text: Discover.searchError === "rateLimited" ? qsTr("Try now") : qsTr("Try again")
                onClicked: page.retry()
            }
            Button {
                visible: page.source === "all" && Discover.searchError !== "offline"
                text: qsTr("Search Modrinth only")
                onClicked: page.source = "modrinth"
            }
        }

        DiscoverFront {
            id: front
            objectName: "discoverFront"
            x: page.areaX
            y: page.bodyTop
            width: page.width - x
            height: page.height - y
            visible: page.showFront && Discover.frontState !== "error"
            type: page.type
            rightGutter: page.gutter
            bottomMargin: tray.visible ? 72 : 0
            onOpened: hit => page.showProject(hit)
            onInstallRequested: (hit, anchor) => page.install(hit, anchor)
            onInstanceRequested: id => page.openInstance(Library.byId(id))
            onSeeAll: section => page.seeAll(section)
        }
    }

    Loader {
        id: projectView
        anchors.fill: parent
        active: page.projectId !== ""
        visible: active
        source: active ? "DiscoverProject.qml" : ""
        onLoaded: {
            item.host = page
            item.forceActiveFocus()
        }
    }

    // Filters, as a panel on narrow windows
    T.Popup {
        id: filterPanel
        x: Math.round(page.width - width - page.gutter)
        y: 78 + 34 + 8
        width: 268
        implicitHeight: Math.min(540, page.height - y - 20)
        padding: 0
        closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent
        onVisibleChanged: if (visible && page.wide) close()

        enter: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
                NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }
        }
        exit: Transition {
            NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.instant }
        }

        background: Item {
            RectangularShadow {
                anchors.fill: sheet
                offset.y: 14
                radius: sheet.radius
                blur: 40
                color: Qt.rgba(0, 0, 0, Theme.dark ? 0.6 : 0.24)
            }
            Rectangle {
                id: sheet
                anchors.fill: parent
                radius: Theme.radiusLg
                color: Theme.raised
                border.width: 1
                border.color: Theme.lineStrong
            }
        }

        contentItem: Item {
            Label {
                x: 18
                y: 14
                text: qsTr("Filters")
                role: "title"
            }
            Button {
                visible: page.filterCount > 0
                anchors.right: parent.right
                anchors.rightMargin: 10
                y: 8
                size: "sm"
                variant: "ghost"
                text: qsTr("Clear all")
                onClicked: page.clearFilters()
            }
            DiscoverFilters {
                x: 18
                y: 46
                width: parent.width - 22
                height: parent.height - y - 8
                host: page
            }
        }
    }

    DiscoverInstancePicker {
        id: picker
        onPicked: instanceId => Discover.install(picker.hit.id, instanceId, "")
    }

    DiscoverQueueTray {
        id: tray
        objectName: "discoverQueue"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 18
        z: 5
        onProjectRequested: projectId => page.showProject(projectId)
        onInstanceRequested: instanceId => page.openInstance(Library.byId(instanceId))
    }
}
