import QtQuick
import Portal
import Portal.Backend

// Discover: find modpacks, mods, resource packs, shaders and data packs on
// Modrinth and CurseForge and install them without leaving the window.
// args: { projectId, instanceId, type, query }
//   projectId   opens that project's page (an unknown one shows a not-found page)
//   instanceId  makes that instance the place installs go to; an unknown one is ignored
//   project     the old name for projectId, still read
//
// This file is only the page's state and what it does. Everything you see is
// its own file, loaded by name one after another in the frames after the page
// opens (compiled off the UI thread), so opening the page costs a title and a
// placeholder, and nothing waits on the rest.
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
    property string view: "grid"            // list, grid
    // Each kind keeps its own: modpacks open on their covers, the rest as a list.
    property string packView: "grid"
    property string otherView: "list"
    property var versions: []
    property var loaders: []
    property var categories: []
    property string environment: ""         // "", client, server
    property bool openSource: false
    property bool browsing: false           // results with nothing typed, after "See all"
    property string searchText: ""
    property string appliedQuery: ""

    // Where things get installed, and whether results are held to what fits there
    property string contextId: ""
    property bool compatOnly: true
    // Leave out what the instance already has. Remembered for each kind of thing browsed.
    property bool hideInstalled: false
    property string projectId: ""

    property bool trayWanted: false

    // Filter groups the user has folded away. Kept here so the column beside the
    // results and the Filters panel agree, and so a group stays folded all session.
    property var foldedGroups: ({ runs: true })

    // The install queue is docked along the bottom. Everything above it lives in
    // bodyHeight, so no list, page or button ever sits underneath it.
    property real dockHeight: trayLoader.item && trayLoader.item.visible ? trayLoader.item.height : 0
    readonly property real bodyHeight: height - dockHeight

    readonly property var context: contextId !== "" ? Library.byId(contextId) : null
    readonly property string typed: searchText.trim()
    readonly property int filterCount: versions.length + loaders.length + categories.length + (environment !== "" ? 1 : 0) + (openSource ? 1 : 0)
    // Favorites is a place of its own: what was starred, read from disk, no search behind it.
    readonly property bool favorites: type === "favorites"
    readonly property bool showFront: !favorites && context === null && typed === "" && filterCount === 0 && source === "all" && !browsing
    readonly property bool busy: !showFront && !favorites && (typed !== appliedQuery || Discover.searchState === "loading" || Discover.searchState === "idle")
    readonly property bool failed: !showFront && !favorites && !busy && Discover.searchState === "error"
    readonly property bool empty: !showFront && !favorites && !busy && Discover.searchState === "ready" && Discover.total === 0
    readonly property bool trayVisible: Discover.queue.length > 0

    readonly property int gutter: 28
    readonly property bool wide: width >= 980
    readonly property real usable: Math.max(240, width - gutter * 2)
    readonly property real areaX: wide ? gutter + 208 + 28 : gutter
    readonly property real areaWidth: Math.max(240, width - areaX - gutter)
    readonly property int gap: 14
    readonly property int columns: Math.max(1, Math.floor((areaWidth + gap) / (264 + gap)))
    readonly property real headerHeight: 126 + (context !== null ? 58 : 0)
    readonly property real bodyTop: headerHeight + 16
    readonly property real toolbarHeight: toolbarLoader.item ? toolbarLoader.item.height : 34

    readonly property var tabList: Discover.types.filter(t => contextId === "" || t.key !== "modpack")
        .concat([{ key: "favorites", label: qsTr("Favorites"), icon: "star", count: Favorites.count > 0 ? Favorites.count : undefined }])
    readonly property string typeLabel: {
        if (favorites)
            return qsTr("Favorites")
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

    readonly property string errorTitle: Discover.searchError === "rateLimited" ? qsTr("Searching too fast") : Discover.searchError === "server" ? qsTr("%1 is having trouble").arg(sourceText) : qsTr("Can't reach %1").arg(sourceText)
    readonly property string errorDetail: Discover.searchError === "rateLimited" ? qsTr("%1 asked us to slow down. Trying again in %2 s. Your search and filters are kept.").arg(sourceText).arg(Discover.retryAfter)
        : Discover.searchError === "server" ? qsTr("The service answered with an error, so this one is on their side. It usually clears up within minutes.")
        : qsTr("Check your connection. Your search and filters are kept, and anything already in the install queue keeps its place.")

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

    readonly property Item header: headerLoader.item
    readonly property Item frontView: frontLoader.item
    readonly property Item projectView: projectLoader.item
    readonly property Item favoritesView: favoritesLoader.item
    readonly property Item resultList: resultsLoader.item ? resultsLoader.item.list : null

    function sectionOpen(key) {
        return foldedGroups[key] !== true
    }

    function setSection(key, open) {
        const next = Object.assign({}, foldedGroups)
        next[key] = !open
        foldedGroups = next
    }

    function labelOf(typeKey) {
        for (const t of Discover.types) {
            if (t.key === typeKey)
                return t.label
        }
        return ""
    }

    function focusSearch() {
        if (!header)
            return
        header.search.forceActiveFocus()
        header.search.selectAll()
    }

    // The search field is the one place the text lives; the page keeps a copy.
    function searchChanged(text) {
        searchText = text
        debounce.restart()
    }

    function searchAccepted() {
        debounce.stop()
        appliedQuery = typed
    }

    function setSearch(text) {
        searchText = text
        if (header)
            header.search.text = text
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

    function setHideInstalled(on) {
        hideInstalled = on
        Library.setPref("discover.hideInstalled." + type, on)
    }

    function recallHideInstalled() {
        hideInstalled = Library.pref("discover.hideInstalled." + type, false) === true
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
            compatibleWith: context !== null && compatOnly ? contextId : "",
            hideInstalledIn: context !== null && hideInstalled ? contextId : ""
        }
    }

    property string lastKey: ""
    property string frontType: ""

    function schedule() {
        Qt.callLater(refresh)
    }

    function refresh() {
        if (favorites)
            return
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
        if (resultList)
            resultList.currentIndex = -1
        Discover.search(appliedQuery, filters())
    }

    function retry() {
        lastKey = ""
        if (showFront)
            Discover.loadFront(type)
        else
            Discover.retrySearch()
    }

    function leaveContext() {
        const next = Object.assign({}, args)
        delete next.instanceId
        navigate("discover", next)
    }

    // Leaves a project page for the browse view it was opened from, or for a
    // plain one when it was opened from somewhere else (an unknown project).
    function browseInstead() {
        const next = Object.assign({}, args)
        delete next.project
        delete next.projectId
        navigate("discover", next)
    }

    // What a scripted run can ask the page about itself.
    function probe() {
        const rows = []
        for (let i = 0; i < Math.min(8, Discover.results.count); i++) {
            const hit = Discover.results.get(i).modelData
            rows.push({ id: hit.id, title: hit.title, source: hit.source, alsoOn: hit.alsoOn, state: Discover.status(hit.id, contextId).state })
        }
        const project = Discover.project
        return {
            projectId: projectId, contextId: contextId, type: type, projectTab: projectView ? projectView.tab : "", packInstanceId: args.packInstanceId || "", dockHeight: dockHeight, trayVisible: trayVisible, showFront: showFront,
            searchState: Discover.searchState, searchError: Discover.searchError, failedSource: Discover.failedSource, total: Discover.total,
            shown: Discover.results.count, rows: rows,
            frontState: Discover.frontState, frontSaved: Discover.frontSaved,
            favorites: { count: Favorites.count, shown: Favorites.model.count, refresh: Favorites.refreshState, file: Favorites.fileState, lists: Favorites.lists.map(l => l.name + " (" + l.count + ")"),
                         starred: rows.map(r => Favorites.has(r.id)) },
            sections: (Discover.front.sections || []).map(s => s.title + " (" + s.items.length + ")"),
            projectState: Discover.projectState, projectError: Discover.projectError,
            project: project ? {
                title: project.title, author: project.author, versions: project.versions.length, gallery: project.gallery.length,
                links: project.links.map(l => l.kind), description: project.description.length,
                newest: project.versions.length > 0 ? project.versions[0].number : "",
                needs: project.versions.length > 0 ? project.versions[0].dependencies.map(d => d.title + " (" + d.kind + ")") : [],
                status: Discover.status(project.id, contextId)
            } : null,
            updates: contextId !== "" ? Discover.updateCount(contextId) : 0,
            queue: Discover.queue.map(j => ({ title: j.title, phase: j.phase, stage: j.stage, progress: j.progress, error: j.error, also: j.alsoInstalls,
                version: j.versionNumber, instance: j.instanceName, manual: j.manual.map(f => f.name + ":" + f.state) }))
        }
    }

    function applyArgs() {
        const a = args || {}
        Discover.selectPackInstance(a.packInstanceId || "")
        if (projectView && a.projectTab === "versions")
            projectView.tab = "versions"
        const next = a.projectId || a.project || ""
        const known = next !== "" ? Discover.hit(next) : null
        // An instance the library does not have falls back to browsing with no
        // target. So does a modpack, which makes its own instance.
        let ctx = a.instanceId && Library.byId(a.instanceId) ? a.instanceId : ""
        if (known && known.type === "modpack")
            ctx = ""
        if (ctx !== contextId) {
            contextId = ctx
            compatOnly = true
        }
        // The instance page names what to add by its own word for it.
        const wanted = a.type || ({ mod: "mod", resourcepack: "resourcepack", shaderpack: "shader", datapack: "datapack" })[a.kind] || ""
        if (wanted && wanted !== type)
            type = wanted
        else if (known && known.type !== type)
            type = known.type
        if (contextId !== "" && type === "modpack")
            type = "mod"
        if (a.query !== undefined && a.query !== searchText) {
            setSearch(a.query)
            appliedQuery = typed
        }
        if (next !== projectId) {
            projectId = next
            if (next === "")
                Qt.callLater(restoreFocus)
            else if (popups.filters)
                popups.filters.close()
        }
        // Sent here to do something with the project once its page is in: a link to a mod opens
        // the instance picker, Home's update row and "Update and play" open the pack's update.
        // From an instance's Content tab: Favorites aimed at it, with adding in one go already open.
        if (a.addFavorites === true && next === "")
            pendingFavorites = true
        pendingOpen = next === "" ? null : a.update === true ? { update: true, thenPlay: a.thenPlay || "", playTarget: a.playTarget || ({}) } : a.pick === true ? { pick: true, version: a.pickVersion || "" } : null
        schedule()
        Qt.callLater(openPending)
    }

    property var pendingOpen: null
    property bool pendingFavorites: false
    // Set the first time Favorites is opened; its place is kept from then on.
    property bool favoritesWanted: false
    onFavoritesChanged: if (favorites) favoritesWanted = true

    function openPendingFavorites() {
        if (!pendingFavorites || !favorites || !favoritesView)
            return
        pendingFavorites = false
        favoritesView.addInOneGo()
    }
    onFavoritesViewChanged: Qt.callLater(openPendingFavorites)
    onPendingFavoritesChanged: Qt.callLater(openPendingFavorites)

    // Keys onto the queue's line along the bottom; with open, its list is shown as well.
    function focusQueue(open) {
        if (trayLoader.item && trayLoader.item.visible)
            trayLoader.item.takeFocus(open === true)
    }

    function openPending() {
        const want = pendingOpen
        const project = Discover.project
        if (!want)
            return
        if (Discover.projectState === "error") {
            pendingOpen = null
            return
        }
        if (Discover.projectState !== "ready" || !project || project.id !== projectId)
            return
        pendingOpen = null
        if (want.update) {
            withPopup("update", "DiscoverUpdateDialog.qml", d => {
                d.openFor(asHit(project), "", "")
                // The player already chose to update and play: it starts at once.
                d.playAfter = want.thenPlay
                d.playTarget = want.playTarget
                if (want.thenPlay.length > 0)
                    d.start()
            })
        } else if (want.version.length > 0) {
            installVersion(project, want.version, page)
        } else {
            install(project, page)
        }
    }

    Connections {
        target: Discover
        enabled: page.pendingOpen !== null
        function onProjectChanged() {
            page.openPending()
        }
    }

    function restoreFocus() {
        if (projectId !== "")
            return
        if (resultList && resultList.visible && resultList.currentIndex >= 0)
            resultList.forceActiveFocus()
        else
            page.forceActiveFocus()
    }

    function showProject(hit) {
        const next = Object.assign({}, args)
        delete next.project
        next.projectId = typeof hit === "string" ? hit : hit.id
        page.navigate("discover", next)
    }

    function asHit(hit) {
        return typeof hit === "string" ? Discover.hit(hit) : hit
    }

    // The main button of a result or project: installs straight away when it is
    // clear where to, asks otherwise, and picks up an install that is waiting.
    function install(hit, anchor) {
        hit = asHit(hit)
        const target = hit.type === "modpack" ? "" : contextId
        const job = Discover.jobFor(hit.id, target)
        if (job && job.phase === "blocked") {
            openManual(job)
        } else if (hit.type === "modpack") {
            const made = Discover.status(hit.id, "")
            if (made.state === "installed")
                openInstance(Library.byId(made.instanceId))
            else if (made.state === "update")
                openUpdate(hit)
            else
                Discover.install(hit.id, "", "")
        } else if (contextId !== "") {
            const here = Discover.status(hit.id, contextId)
            if (here.state === "available" || here.state === "update")
                Discover.install(hit.id, contextId, "")
        } else {
            withPopup("picker", "DiscoverInstancePicker.qml", p => p.openFor(hit, anchor, ""))
        }
    }

    // Installs one particular version of a project from its page.
    function installVersion(hit, versionId, anchor) {
        hit = asHit(hit)
        if (hit.type === "modpack") {
            const made = Discover.status(hit.id, "")
            if (made.state === "update")
                openUpdate(hit, versionId)
            else if (made.state !== "installed")
                Discover.install(hit.id, "", versionId)
        } else if (contextId !== "") {
            Discover.install(hit.id, contextId, versionId)
        } else {
            withPopup("picker", "DiscoverInstancePicker.qml", p => p.openFor(hit, anchor, versionId))
        }
    }

    // The step for a modpack that has a newer version: what changes, what stays,
    // the update itself, and the way back.
    function openUpdate(hit, versionId, intent) {
        withPopup("update", "DiscoverUpdateDialog.qml", d => d.openFor(asHit(hit), versionId || "", intent || ""))
    }

    // The step for an install that is waiting for files to be downloaded by hand.
    function openManual(job) {
        withPopup("manual", "DiscoverBlockedDialog.qml", d => d.openFor(job))
    }

    function openManualFor(projectId) {
        const job = Discover.jobFor(projectId, "")
        if (job)
            openManual(job)
    }

    function toggleFilters() {
        withPopup("filters", "DiscoverFilterPanel.qml", panel => panel.visible ? panel.close() : panel.open())
    }

    // Popups and dialogs are made the first time they are asked for. Their files
    // are compiled ahead of that, when the page has nothing else to do.
    property var popups: ({})
    property var warm: []

    // Hands the popup to `then`, made first if need be. A file still being compiled by
    // warmUp() is waited for: asking for it then gave a component that was not ready
    // and the first click on "Add to instance" did nothing.
    function withPopup(name, file, then) {
        if (popups[name]) {
            then(popups[name])
            return
        }
        const component = Qt.createComponent(file)
        const make = () => {
            if (component.status === Component.Loading)
                return
            if (!popups[name]) {
                if (component.status !== Component.Ready) {
                    console.warn(component.errorString())
                    return
                }
                const made = component.createObject(page, name === "filters" ? { host: page } : {})
                if (name === "picker")
                    made.picked.connect((instanceId, version) => Discover.install(made.hit.id, instanceId, version))
                else if (name === "update")
                    made.openInstanceRequested.connect(id => page.openInstance(Library.byId(id)))
                popups[name] = made
            }
            then(popups[name])
        }
        if (component.status === Component.Loading)
            component.statusChanged.connect(make)
        else
            make()
    }

    function warmUp() {
        const files = ["DiscoverInstancePicker.qml", "DiscoverUpdateDialog.qml", "DiscoverBlockedDialog.qml", "DiscoverFilterPanel.qml", "DiscoverQueueTray.qml", "DiscoverProject.qml"]
        warm = files.map(f => Qt.createComponent(f, Component.Asynchronous))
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
        return resultsLoader.item ? resultsLoader.item.hitAt(index) : null
    }

    function focusResults() {
        if (favorites) {
            if (favoritesView)
                favoritesView.focusList()
            return
        }
        if (showFront) {
            if (frontView)
                frontView.focusFirst()
            return
        }
        if (Discover.results.count === 0 || !resultList)
            return
        resultList.forceActiveFocus()
        if (resultList.currentIndex < 0)
            resultList.currentIndex = 0
    }

    function stepBack() {
        if (searchText.length > 0) {
            setSearch("")
            focusSearch()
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
        if (command.op === "openResult")
            showProject(Discover.results.get(command.index || 0).modelData)
        else if (command.op === "installResult")
            install(Discover.results.get(command.index || 0).modelData, page)
        else if (command.op === "installProject" && Discover.project)
            install(Discover.project, page)
        else if (command.op === "manual" && Discover.queue.length > 0)
            openManual(Discover.queue[Discover.queue.length - 1])
        else if (command.op === "updateDialog" && Discover.project)
            openUpdate(Discover.project)
        else if (command.op === "retryLast" && Discover.queue.length > 0)
            Discover.retry(Discover.queue[Discover.queue.length - 1])
        else if (command.op === "retryPage")
            retry()
        else if (command.op === "dataset")
            schedule()
        else if (projectView && (command.op === "tab" || command.op === "lightbox" || command.op === "focusBody"))
            projectView.lab(command)
        else if (command.op === "scrollEnd" && resultList)
            resultList.positionViewAtEnd()
        else if (command.op === "focusChip" && toolbarLoader.item)
            toolbarLoader.item.focusChip(command.index || 0)
        else if (command.op === "queueFocus" && trayLoader.item)
            trayLoader.item.takeFocus(command.open !== false)
        // Favorites: the store's own steps, and the place's dialogs.
        else if (command.op === "fav")
            Favorites.lab(command.fav)
        else if (command.op === "favoritesAdd" && favoritesView)
            favoritesView.addInOneGo()
        else if (command.op === "favoritesAddGo" && popups.favoritesAdd)
            popups.favoritesAdd.go()
        else if (command.op === "favoritesImport" && favoritesView)
            favoritesView.importList()
        else if (command.op === "favoritesPlace" && favoritesView)
            Object.assign(favoritesView, command.set || {})
        else if (command.op === "favoritesFocus" && favoritesView)
            favoritesView.focusList()
        else if (command.op === "star" && Discover.results.count > (command.index || 0))
            Favorites.toggle(Discover.results.get(command.index || 0).modelData)
    }

    Behavior on dockHeight {
        NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }

    onArgsChanged: applyArgs()
    onVisibleChanged: if (visible) forceActiveFocus()
    Component.onCompleted: {
        headerLoader.setSource("DiscoverHeader.qml", { host: page })
        frontLoader.setSource("DiscoverFront.qml", { host: page })
        filtersLoader.setSource("DiscoverFilters.qml", { host: page })
        toolbarLoader.setSource("DiscoverToolbar.qml", { host: page })
        resultsLoader.setSource("DiscoverResults.qml", { host: page })
        projectLoader.setSource("DiscoverProject.qml", { host: page })
        trayLoader.setSource("DiscoverQueueTray.qml", { host: page })
        recallHideInstalled()
        schedule()
    }

    onViewChanged: {
        if (type === "modpack")
            packView = view
        else
            otherView = view
    }
    onTypeChanged: {
        view = type === "modpack" ? packView : otherView
        categories = []
        loaders = loaders.filter(l => Discover.loadersFor(type).some(o => o.key === l))
        if (sort !== "relevance" && !browsing)
            sort = "relevance"
        recallHideInstalled()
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
    onHideInstalledChanged: schedule()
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
        } else if (plain && event.text.length === 1 && event.text.charCodeAt(0) > 32 && header && !header.search.activeFocus) {
            // Typing anywhere on the page starts a search.
            header.search.forceActiveFocus()
            header.search.insert(header.search.length, event.text)
            event.accepted = true
        }
    }

    Timer {
        id: debounce
        interval: 220
        onTriggered: page.appliedQuery = page.typed
    }

    Connections {
        target: Discover
        function onManualDownloadNeeded(job) {
            if (page.visible)
                page.openManual(job)
            else
                App.toast("info", job.kind === "modUpdate" ? qsTr("An update in %1 waits for a file").arg(job.instanceName) : qsTr("%1 needs files from CurseForge").arg(job.title),
                          job.kind === "modUpdate" ? qsTr("CurseForge gives it out only on its own site. Open Discover to download it.") : qsTr("Open Discover to download them."))
        }
        function onQueueChanged() {
            if (Discover.queue.length > 0)
                page.trayWanted = true
        }
    }

    // The button on the message an install ends with.
    Connections {
        target: App
        function onToastActionTriggered(actionKey) {
            if (actionKey.indexOf("discover.open:") === 0)
                page.openInstance(Library.byId(actionKey.slice(14)))
        }
    }

    Connections {
        target: page.frontView
        function onOpened(hit) { page.showProject(hit) }
        function onInstallRequested(hit, anchor) { page.install(hit, anchor) }
        function onInstanceRequested(id) { page.openInstance(Library.byId(id)) }
        function onSeeAll(section) { page.seeAll(section) }
    }

    Item {
        id: browse
        anchors.fill: parent
        visible: page.projectId === ""

        // What stands in until the header and the front page have been built.
        Label {
            visible: headerLoader.status !== Loader.Ready
            x: page.gutter
            y: 25
            text: qsTr("Discover")
            role: "display"
        }
        Skeleton {
            visible: headerLoader.status !== Loader.Ready
            x: 220
            y: 22
            width: Math.max(120, page.width - 220 - 330 - page.gutter)
            height: 44
            radius: 10
        }
        Skeleton {
            visible: frontLoader.status !== Loader.Ready && page.showFront
            x: page.areaX
            y: page.bodyTop
            width: Math.min(page.areaWidth, 480)
            height: 22
        }

        Loader {
            id: headerLoader
            width: parent.width
            height: page.headerHeight
            asynchronous: true
        }

        // Filters, as a column on wide windows
        Loader {
            id: filtersLoader
            visible: !page.favorites
            active: page.wide && frontLoader.status === Loader.Ready
            asynchronous: true
            x: page.gutter
            y: page.bodyTop - 4
            width: 208 + 14
            height: page.bodyHeight - y
        }

        Loader {
            id: toolbarLoader
            x: page.areaX
            y: page.bodyTop
            width: page.areaWidth
            active: !page.showFront || (frontLoader.status === Loader.Ready && (!page.wide || filtersLoader.status === Loader.Ready))
            asynchronous: true
            visible: !page.showFront && !page.favorites
        }

        Loader {
            id: resultsLoader
            x: page.areaX
            y: page.bodyTop + page.toolbarHeight + 12
            width: page.width - x
            height: page.bodyHeight - y
            active: toolbarLoader.active
            asynchronous: true
            visible: !page.showFront && !page.favorites
            onLoaded: if (page.warm.length === 0) page.warmUp()
        }

        // Built the first time Favorites is opened, then kept: going back to it is instant.
        Loader {
            id: favoritesLoader
            objectName: "favoritesPlace"
            x: page.gutter
            y: page.bodyTop
            width: page.width - page.gutter * 2
            height: page.bodyHeight - y
            active: page.favoritesWanted
            asynchronous: true
            visible: page.favorites
            onActiveChanged: if (active) setSource("DiscoverFavorites.qml", { host: page })
        }

        // Only built when something has gone wrong.
        Loader {
            x: page.areaX
            y: page.showFront ? page.bodyTop : page.bodyTop + page.toolbarHeight + 12
            width: page.areaWidth
            height: Math.min(380, page.bodyHeight - y)
            active: page.failed || (page.showFront && Discover.frontState === "error")
            sourceComponent: EmptyState {
                objectName: "discoverError"
                iconName: Discover.searchError === "rateLimited" ? "hourglass" : Discover.searchError === "server" ? "server-crash" : "wifi-off"
                // Only a lost connection gets the picture; the other two say something about the service.
                scene: Discover.searchError === "offline" || Discover.searchError === "" ? Qt.resolvedUrl("scene-offline.png") : ""
                title: page.errorTitle
                detail: page.errorDetail

                Button {
                    variant: "primary"
                    iconName: "refresh-cw"
                    text: qsTr("Try again")
                    onClicked: page.retry()
                }
                Button {
                    visible: page.source === "all" && Discover.searchError !== "offline"
                    text: qsTr("Search Modrinth only")
                    onClicked: page.source = "modrinth"
                }
            }
        }
        // The sites could not be reached and this is the copy from an earlier day.
        Row {
            id: savedLine
            objectName: "discoverSaved"
            visible: page.showFront && Discover.frontSaved && Discover.frontState === "ready"
            x: page.areaX
            y: page.bodyTop
            height: 28
            spacing: 8

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: "wifi-off"
                size: 15
                color: Theme.warning
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Showing saved results from %1. Modrinth and CurseForge can't be reached right now.").arg(Qt.formatDate(new Date(Discover.frontSavedAt), "d MMM"))
                role: "small"
                color: Theme.textMuted
            }
            Button {
                anchors.verticalCenter: parent.verticalCenter
                size: "sm"
                variant: "ghost"
                text: qsTr("Try again")
                onClicked: Discover.loadFront(page.type)
            }
        }
        Loader {
            id: frontLoader
            x: page.areaX
            y: page.bodyTop + (savedLine.visible ? 40 : 0)
            width: page.width - x
            height: page.bodyHeight - y
            active: headerLoader.status === Loader.Ready
            asynchronous: true
            visible: page.showFront && Discover.frontState !== "error"
        }
    }

    Loader {
        id: projectLoader
        width: parent.width
        height: page.bodyHeight
        active: page.projectId !== ""
        asynchronous: true
        visible: active
        onLoaded: item.forceActiveFocus()
    }

    // The install queue strip. It grows from the bottom edge and the page above
    // it gives up the same height.
    Item {
        id: dock
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: page.dockHeight
        clip: true
        z: 5

        Loader {
            id: trayLoader
            anchors.bottom: parent.bottom
            width: parent.width
            active: page.trayWanted || page.trayVisible
            asynchronous: true
        }
    }
    Connections {
        target: trayLoader.item
        function onProjectRequested(projectId) { page.showProject(projectId) }
        function onInstanceRequested(instanceId) { page.openInstance(Library.byId(instanceId)) }
        function onManualRequested(job) { page.openManual(job) }
    }
}
