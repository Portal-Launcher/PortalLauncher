import QtQuick
import Portal
import Portal.Backend
import "../Dates.js" as Dates
import "store/StoreCovers.js" as Covers

// Discover: find modpacks, mods, resource packs, shaders and data packs on
// Modrinth and CurseForge and install them without leaving the window.
// args: { projectId, instanceId, type, query }
//   projectId   opens that project's page (an unknown one shows a not-found page)
//   instanceId  makes that instance the place installs go to; an unknown one is ignored
//   project     the old name for projectId, still read
//
// A project opens as a sheet that rises over the results. The results stay as
// they were underneath (scroll, filters, search), and on a wide window a strip
// of them stays beside the sheet with the open one marked.
//
// This file is only the page's state and what it does. Everything you see is
// its own file, loaded by name one after another in the frames after the page
// opens (compiled off the UI thread), so opening the page costs a title and a
// placeholder, and nothing waits on the rest.
FocusScope {
    id: page

    property var args: ({})

    signal navigate(string page, var args)
    // The same step of the trail, pointed somewhere else: stepping from one result to the next.
    signal replaceRequested(string page, var args)
    signal backRequested()
    signal openInstance(var instance)
    // A new instance to be made, with what goes into it afterwards.
    signal createRequested(var preset)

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
    // Which of the two Discover shows: the page put together for the player, or everything on the sites with the
    // search and the filters. Each is a step of its own, so Back goes between them.
    property bool browsing: false
    // Browse as it was last left, which the switch brings back.
    property var browseLeft: null
    property string searchText: ""
    property string appliedQuery: ""

    // Where things get installed, and whether results are held to what fits there
    property string contextId: ""
    property bool compatOnly: true
    // Leave out what the instance already has. Remembered for each kind of thing browsed.
    property bool hideInstalled: false
    property string projectId: ""

    // The project sheet is made once (when the first results are in, or when a project is
    // asked for) and kept, with the browser its description is read in.
    property bool sheetWanted: false
    // For a moment after the sheet is made it counts as on screen, though nothing of it is
    // drawn: the browser inside sets up its drawing then, not on the first click.
    property bool sheetWarming: false
    // The list the open project was opened from, for the strip beside the sheet and for
    // stepping to the result before or after: "results" (the search as it stands), "list"
    // (a shelf of the front page, held in nearList) or "" when it came from somewhere else.
    property string nearMode: ""
    property var nearList: []
    // The shelf's name when the project came from one on the front page.
    property string nearTitle: ""
    // How many there are in all, for "3 of 318": the search knows more than it has loaded.
    readonly property int nearTotal: nearMode === "results" ? Math.max(Discover.total, nearCount) : nearCount
    // Which way the last step went (1 down the list, -1 up), for the sheet's own small move.
    property int stepDir: 0
    readonly property int nearCount: nearMode === "results" ? Discover.results.count : nearList.length
    readonly property int nearIndex: projectId !== "" && nearCount > 0 ? findNear(projectId) : -1
    // The list beside an open project narrows with the window rather than going away, so a
    // window that is not full screen keeps it too.
    readonly property real stripWidth: width >= 1240 ? 288 : width >= 1060 ? 256 : 228
    // A strip of the results stays beside the sheet when the window has the room. Decided while
    // a project is open and kept while the sheet goes down, so the sheet does not jump on its way.
    property bool stripOn: false

    function syncStrip() {
        if (projectId !== "")
            // Only beside a project that is in the list: one opened by a link stands alone.
            stripOn = width >= 900 && nearMode !== "" && nearCount > 1 && findNear(projectId) >= 0
    }
    onWidthChanged: syncStrip()
    onNearCountChanged: syncStrip()
    onNearModeChanged: syncStrip()

    function nearAt(index) {
        if (index < 0 || index >= nearCount)
            return null
        return nearMode === "results" ? Discover.results.get(index).modelData : nearList[index]
    }

    // Where each result stands in the list, worked out once per list rather than on every look.
    readonly property var nearMemo: ({ key: "", ids: ({}) })
    function findNear(id) {
        // The first and last say whether it is still the same list when the count has not moved.
        const ends = nearCount > 0 ? (nearAt(0) || {}).id + "|" + (nearAt(nearCount - 1) || {}).id : ""
        const key = nearMode + "|" + nearCount + "|" + nearTitle + "|" + ends
        if (nearMemo.key !== key) {
            const ids = {}
            for (let i = 0; i < nearCount; i++) {
                const hit = nearAt(i)
                if (hit && ids[hit.id] === undefined)
                    ids[hit.id] = i
            }
            nearMemo.ids = ids
            nearMemo.key = key
        }
        const at = nearMemo.ids[id]
        return at === undefined ? -1 : at
    }

    // Notes where a project is being opened from. Only from the browse view: a project opened
    // from another project's page keeps the list the first one came from. What does not change
    // is not set again, so the strip keeps the rows it has.
    function setNear(id) {
        if (projectId !== "")
            return
        let mode = ""
        let list = []
        let title = ""
        if (!favorites && !showFront) {
            for (let i = 0; i < Discover.results.count; i++) {
                if (Discover.results.get(i).modelData.id === id) {
                    mode = "results"
                    break
                }
            }
        } else if (placeOn) {
            if (placeView && placeView.hits.some(h => h.id === id)) {
                mode = "list"
                list = placeView.hits
                title = placeView.title
            }
        } else if (!favorites) {
            const shelves = Storefront.page(type).sections.filter(s => s.items.length > 0 && s.items[0].hit)
                .map(s => ({ title: s.form === "lead" ? qsTr("Picked for you") : s.title, items: s.items.map(e => e.hit) }))
            for (const shelf of shelves) {
                if (shelf.items.some(h => h.id === id)) {
                    mode = "list"
                    list = shelf.items
                    title = shelf.title
                    break
                }
            }
        }
        if (nearTitle !== title)
            nearTitle = title
        if (mode === "list" && nearList !== list)
            nearList = list
        if (nearMode !== mode)
            nearMode = mode
    }

    // Which part of Discover something was found in, for counting what people install from where. One of a few fixed
    // names (PlayLedger::knownUse), never what was searched for.
    readonly property var foundBy: ({})
    function browsingIn() {
        if (favorites)
            return "favorites"
        if (placeOn)
            return place.kind === "collection" ? "collection" : "front"
        return showFront ? "front" : appliedQuery.trim() !== "" ? "search" : "browse"
    }
    function cameFrom(id) {
        // With a project open, anything else that can be installed is on that project's page.
        return projectId === "" ? browsingIn() : id !== projectId ? "related" : foundBy[id] || (args && args.from === "home" ? "home" : "link")
    }

    // What a project is opened with, without what was only meant for the one before it.
    function projectArgs(id) {
        const next = Object.assign({}, args)
        for (const once of ["project", "projectTab", "pick", "pickVersion", "update", "thenPlay", "playTarget", "addFavorites", "from"])
            delete next[once]
        next.projectId = id
        return next
    }

    // What the list is narrowed to is part of the step it was left on: going back there brings the list back as it was.
    readonly property var browseParts: ["source", "sort", "versions", "loaders", "categories", "environment", "openSource", "browsing", "compatOnly"]
    // The one written down or brought back last. What was changed on the page since then is newer, and stays.
    property string browseKept: ""

    function browseNow() {
        const now = { type: type, words: searchText }
        for (const part of browseParts)
            now[part] = page[part]
        return now
    }

    function keepBrowse() {
        const next = projectArgs(projectId)
        if (projectId === "")
            delete next.projectId
        else if (args.projectTab !== undefined)
            next.projectTab = args.projectTab
        const kept = browseNow()
        next.browse = kept
        next.type = type
        if (next.query !== undefined)
            next.query = searchText
        browseKept = JSON.stringify(kept)
        replaceRequested("discover", next)
    }

    // Nothing searched for and nothing narrowed down, with what of that is different.
    function plainBrowse(over) {
        const kept = { type: type, words: "", source: "all", sort: "relevance", versions: [], loaders: [], categories: [],
                       environment: "", openSource: false, browsing: false, compatOnly: true }
        return Object.assign(kept, over || {})
    }

    // From the page for the player to everything there is. `typed` when a word in the search field did it: with the
    // word gone again the page is back.
    function browseFrom(over, typed) {
        const next = plainBrowse(Object.assign({}, over, { type: type, browsing: true }))
        const left = Object.assign({}, args, { type: type, browse: plainBrowse() })
        delete left.query
        // What was picked already stays as it is while the step before it is written down.
        browseKept = JSON.stringify(left.browse)
        replaceRequested("discover", left)
        navigate("discover", { type: type, side: "browse", typed: typed === true, browse: next })
    }

    // Something is searched for or narrowed down, however that came about: only Browse can show it.
    function settleSide() {
        if (showFront && projectId === "" && (typed !== "" || filterCount > 0 || source !== "all"))
            browseFrom({ words: searchText, source: source, sort: sort, versions: versions, loaders: loaders, categories: categories,
                         environment: environment, openSource: openSource }, false)
    }

    // The switch at the top. Each side is found the way it was left.
    function showSide(browse) {
        if (browse) {
            if (browsing)
                return
            const was = browseLeft || {}
            // Categories and loaders belong to the kind they were picked for.
            const other = was.type !== type
            browseFrom(Object.assign({}, was, other ? { categories: [], loaders: [], sort: "relevance" } : {}), false)
            return
        }
        if (showFront && place === null)
            return
        if (browsing)
            keepBrowse()
        navigate("discover", { type: type, side: "front", browse: plainBrowse() })
    }

    function bringBack(kept) {
        const text = JSON.stringify(kept)
        if (text === browseKept)
            return
        if (browsing && !kept.browsing && context === null)
            browseLeft = browseNow()
        browseKept = text
        for (const part of browseParts) {
            if (JSON.stringify(page[part]) !== JSON.stringify(kept[part]))
                page[part] = kept[part]
        }
        if (kept.words !== searchText)
            setSearch(kept.words)
        if (!address)
            appliedQuery = typed
    }

    // Puts another result on the sheet in place of the open one.
    function stepTo(hit) {
        if (!hit || hit.id === projectId)
            return
        Discover.mark("click")
        foundBy[hit.id] = foundBy[projectId] || "link"
        const at = findNear(hit.id)
        stepDir = at >= 0 && nearIndex >= 0 ? (at > nearIndex ? 1 : -1) : 0
        replaceRequested("discover", projectArgs(hit.id))
        // The list underneath follows, so closing the sheet lands on the result last looked at.
        if (nearMode === "results" && at >= 0) {
            if (resultList) {
                resultList.currentIndex = at
                resultList.positionViewAtIndex(at, GridView.Contain)
            }
            if (at >= nearCount - 3 && Discover.hasMore && !Discover.loadingMore)
                Discover.loadMore()
        }
    }

    function step(by) {
        if (projectId === "" || nearIndex < 0)
            return false
        const to = nearAt(nearIndex + by)
        if (!to)
            return false
        stepTo(to)
        return true
    }

    // Esc, Back and the sheet's close button: back to where the project was opened from.
    function closeProject() {
        const was = projectId
        if (was === "")
            return
        backRequested()
        // Nothing to go back to (a link opened the project first): the results take its place.
        Qt.callLater(() => {
            if (page.enabled && page.projectId === was)
                page.browseInstead()
        })
    }

    // A controller arriving with a project open starts on the sheet, not at the top of the page.
    function padFocus() {
        if (projectId === "" || !projectView)
            return false
        projectView.focusStart()
        return true
    }

    function focusSheet() {
        if (projectId === "" || !projectView)
            return
        if (!Pad.active) {
            projectView.forceActiveFocus()
            return
        }
        // A controller stepping through the results beside the sheet, or already on the sheet,
        // stays where it is; one coming from anywhere else starts on the sheet's first button.
        const now = page.Window.activeFocusItem
        if (holds(stripLoader.item, now) || (holds(projectView, now) && now !== projectView))
            return
        projectView.focusStart()
    }

    function holds(outer, item) {
        for (let p = item; p && outer; p = p.parent) {
            if (p === outer)
                return true
        }
        return false
    }

    // What had the keyboard when a project was opened from the front page or Favorites, so
    // closing the sheet gives it back there and not to the top of the page.
    property Item focusOrigin: null

    onProjectIdChanged: {
        if (projectId === "")
            return
        sheetWanted = true
        syncStrip()
        if (projectView)
            projectView.open(projectId, stepDir)
        stepDir = 0
        Qt.callLater(focusSheet)
    }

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
    readonly property bool showFront: !favorites && context === null && !browsing && !address
    // A page behind the front page: a creator, a collection, all of a section (store/StorePlace.qml).
    readonly property var place: args && args.place ? args.place : null
    readonly property bool placeOn: place !== null && showFront
    onPlaceOnChanged: if (placeOn) placeWanted = true
    property bool placeWanted: false
    property bool placeFresh: false
    readonly property Item placeView: placeLoader.item
    readonly property bool busy: !showFront && !favorites && !address && (typed !== appliedQuery || Discover.searchState === "loading" || Discover.searchState === "idle")
    readonly property bool failed: !showFront && !favorites && !address && !busy && Discover.searchState === "error"
    readonly property bool empty: !showFront && !favorites && (address || !busy && Discover.searchState === "ready" && Discover.total === 0)
    readonly property bool trayVisible: Discover.queue.length > 0

    readonly property int gutter: 28
    readonly property bool wide: width >= 980
    // The filters have a column of their own. The front page has none, however wide the window is.
    readonly property bool filtersBeside: wide && !showFront
    readonly property real usable: Math.max(240, width - gutter * 2)
    // The front page has the whole width; the filters stand beside results only.
    readonly property real areaX: filtersBeside ? gutter + 208 + 28 : gutter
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

    // What went wrong with what is on screen: the front page and a search each have their own.
    readonly property string trouble: showFront ? Storefront.problem : Discover.searchError
    readonly property string errorTitle: page.trouble === "rateLimited" ? qsTr("Searching too fast") : page.trouble === "server" ? qsTr("%1 is having trouble").arg(sourceText) : qsTr("Can't reach %1").arg(sourceText)
    readonly property string errorDetail: page.trouble === "rateLimited" ? showFront ? qsTr("%1 asked us to slow down. Give it a minute, then try again.").arg(sourceText) : qsTr("%1 asked us to slow down. Trying again in %2 s. Your search and filters are kept.").arg(sourceText).arg(Discover.retryAfter)
        : page.trouble === "server" ? qsTr("The site had an error. Try again in a few minutes.")
        : qsTr("Check your connection. Your search, filters and install queue are kept.")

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
        if (address)
            return link === "" ? out : [{ label: ["project", "modpack", "version", "curseforgeId", "github"].indexOf(link) >= 0 ? qsTr("Open its page") : linkRead.hint, icon: "arrow-right", run: () => page.followLink("") }]
        if (context !== null && compatOnly)
            out.push({ label: qsTr("Include what doesn't fit %1").arg(context.name), icon: "", run: () => page.compatOnly = false })
        if (categories.length > 0)
            out.push({ label: categories.length === 1 ? qsTr("Remove %1").arg(Discover.categoryLabel(categories[0])) : qsTr("Remove the categories"), icon: "x", run: () => page.categories = [] })
        if (versions.length > 0)
            out.push({ label: versions.length === 1 ? qsTr("Remove %1").arg(versions[0]) : qsTr("Any game version"), icon: "x", run: () => page.versions = [] })
        if (loaders.length > 0)
            out.push({ label: loaders.length === 1 ? qsTr("Remove %1").arg(Discover.loaderLabel(loaders[0])) : qsTr("Any loader"), icon: "x", run: () => page.loaders = [] })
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
        const before = searchText
        searchText = text
        if (before !== text && typed !== "" && showFront) {
            browseFrom({ words: text }, true)
            return
        }
        // Typed on the page for the player and taken out again.
        if (before !== text && typed === "" && args.typed === true && browsing && projectId === "" && filterCount === 0 && source === "all") {
            debounce.stop()
            backRequested()
            return
        }
        if (!address) {
            debounce.restart()
            return
        }
        // Put in whole, a link is gone to at once; typed letter by letter it waits for Enter or the button, since
        // every beginning of one reads as one too.
        debounce.stop()
        let same = 0
        while (same < before.length && same < text.length && before[same] === text[same])
            same++
        let tail = 0
        while (tail < before.length - same && tail < text.length - same && before[before.length - 1 - tail] === text[text.length - 1 - tail])
            tail++
        if (link !== "" && text.length - same - tail > 3)
            Qt.callLater(followLink, /[\/.]/.test(before) ? "" : before)
    }

    function searchAccepted() {
        debounce.stop()
        if (link !== "")
            followLink("")
        else if (!address)
            appliedQuery = typed
    }

    // An address is a place, not words: nobody finds a mod called https://modrinth.com/mod/sodium. So it is never
    // searched for. `linkRead` says what it is; "" for a kind means Portal has nothing that opens it. A bare word
    // that could also be a share code stays a search.
    readonly property bool address: !favorites && /^((https?|modrinth|curseforge|portal):\/\/|(www\.)?(modrinth|curseforge|github)\.com\/)/i.test(typed)
    readonly property var linkRead: address ? WayIn.read(typed) : ({})
    readonly property string link: linkRead.kind || ""
    // The instance things were being added to when a link was followed: its page opens for that one. Nothing is
    // installed by pasting; the button on the page does that.
    property string linkContext: ""

    function followLink(words) {
        if (link === "")
            return
        const address = typed
        linkContext = contextId
        setSearch(words)
        appliedQuery = typed
        WayIn.act(address)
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

    // Where the page is, for when it is put away while nobody can see the window. A project that is open, an instance
    // that is being filled and a queue at work are more than that, and the page stays.
    function keep() {
        if (projectId !== "" || contextId !== "" || favorites || place !== null || address || pendingOpen !== null || Discover.queue.length > 0)
            return null
        return { browse: browseNow(), left: browseLeft, written: browseKept, applied: appliedQuery, asked: lastKey, packView: packView, otherView: otherView, view: view,
                 folded: foldedGroups, before: searchBefore, current: resultList ? resultList.currentIndex : -1,
                 frontAt: frontBack.place(), listAt: listBack.place() }
    }
    function takeBack(kept) {
        packView = kept.packView
        otherView = kept.otherView
        type = kept.browse.type
        browseKept = ""
        bringBack(kept.browse)
        view = kept.view
        browseKept = kept.written
        browseLeft = kept.left
        appliedQuery = kept.applied
        // What was found is still there, as far down as it was read, so it is not asked for again.
        lastKey = kept.asked
        foldedGroups = kept.folded
        searchBefore = kept.before
        returning = kept
        comeBack()
    }
    // The lists are made after the page is.
    property var returning: null
    function comeBack() {
        if (returning === null || !frontView || !resultList)
            return
        const kept = returning
        returning = null
        header.search.text = searchText
        resultList.currentIndex = kept.current
        listBack.go(kept.listAt)
        frontBack.go(kept.frontAt)
    }
    ScrollBack {
        id: frontBack
        view: page.frontView
    }
    ScrollBack {
        id: listBack
        view: page.resultList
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
            if (frontType !== type) {
                frontType = type
                Storefront.load(type)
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
            Storefront.retry()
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
        const versions = Discover.projectVersions
        return {
            parts: Discover.projectParts, marks: Discover.projectMarks(), near: { mode: nearMode, count: nearCount, index: nearIndex, strip: stripOn },
            // For a script that waits on the page instead of guessing how long it takes.
            hasResults: Discover.results.count > 0, sheetUp: sheet.shown === 1 && sheet.lift === 1 && projectView !== null, sheetDown: sheet.shown === 0,
            descriptionIn: Discover.projectParts.id === projectId && Discover.projectParts.description === "ready",
            versionsIn: Discover.projectParts.id === projectId && Discover.projectParts.versions === "ready",
            projectId: projectId, contextId: contextId, type: type, projectTab: projectView ? projectView.tab : "", packInstanceId: args.packInstanceId || "", dockHeight: dockHeight, trayVisible: trayVisible, showFront: showFront, browsing: browsing, large: projectView ? projectView.probeLarge() : null, place: place !== null ? place.kind : "",
            words: searchText, source: source, listY: resultList ? resultList.contentY : 0, frontY: frontView ? frontView.contentY : 0, placeY: placeView ? placeView.scrolled : 0,
            searchState: Discover.searchState, searchError: Discover.searchError, failedSource: Discover.failedSource, total: Discover.total,
            shown: Discover.results.count, rows: rows,
            frontState: Storefront.state, frontSaved: Storefront.saved, frontWaiting: Storefront.waiting,
            favorites: { count: Favorites.count, shown: Favorites.model.count, refresh: Favorites.refreshState, file: Favorites.fileState, lists: Favorites.lists.map(l => l.name + " (" + l.count + ")"),
                         starred: rows.map(r => Favorites.has(r.id)) },
            sections: Storefront.page(type).sections.map(s => s.key + ": " + s.title + " (" + s.items.length + ")"),
            projectState: Discover.projectState, projectError: Discover.projectError,
            project: project ? {
                title: project.title, author: project.author, versions: versions.length, gallery: project.gallery.length,
                links: project.links.map(l => l.kind), description: project.description.length,
                newest: versions.length > 0 ? versions[0].number : "",
                needs: versions.length > 0 ? versions[0].dependencies.map(d => d.title + " (" + d.kind + ")") : [],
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
        if (projectView && (a.projectTab === "versions" || a.projectTab === "reviews"))
            projectView.tab = a.projectTab
        const next = a.projectId || a.project || ""
        const known = next !== "" ? Discover.hit(next) : null
        // An instance the library does not have falls back to browsing with no
        // target. So does a modpack, which makes its own instance.
        let ctx = a.instanceId && Library.byId(a.instanceId) ? a.instanceId : ""
        const linked = linkContext
        if (next !== "" || a.query !== undefined)
            linkContext = ""
        if (ctx === "" && linked !== "" && a.type !== "modpack" && Library.byId(linked))
            ctx = linked
        if (known && known.type === "modpack")
            ctx = ""
        if (ctx !== contextId) {
            contextId = ctx
            compatOnly = true
        }
        // The instance page names what to add by its own word for it.
        const was = type
        const wanted = a.type || ({ mod: "mod", resourcepack: "resourcepack", shaderpack: "shader", datapack: "datapack" })[a.kind] || ""
        if (wanted && wanted !== type)
            type = wanted
        else if (known && known.type !== type && !(wanted && a.browse))
            // Opened from this page, a project of another kind leaves what is under it as it is.
            type = known.type
        if (contextId !== "" && type === "modpack")
            type = "mod"
        // Another kind empties the filters, so what was written down counts again. It is for the kind it was made with:
        // a mod opened out of a pack lies over mods.
        if (type !== was)
            browseKept = ""
        if (a.browse && a.browse.type === type)
            bringBack(a.browse)
        if (a.query !== undefined && a.query !== searchText) {
            setSearch(a.query)
            appliedQuery = typed
            if (typed !== "" && !address)
                browsing = true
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
        pendingOpen = next === "" ? null : a.update === true ? { update: true, thenPlay: a.thenPlay || "", playTarget: a.playTarget || ({}) } : a.pick === true && (linked === "" || ctx === "") ? { pick: true, version: a.pickVersion || "" } : null
        returnToSearch()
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
    onFrontViewChanged: comeBack()
    onResultListChanged: comeBack()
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
        const next = want.update ? Discover.updatePlan(project.id, "") : null
        const none = next !== null && next.versionId === ""
        // Nothing newer in the versions kept from last time: the list on its way may have it.
        if (none && !next.newest && Discover.projectParts.busy)
            return
        pendingOpen = null
        if (none && next.newest) {
            // It has the newest already, so the notice that led here is over.
            Discover.updatePack(project.id, "")
            const inst = want.thenPlay.length > 0 ? Library.byId(want.thenPlay) : null
            if (inst)
                Library.launch(inst, Object.assign({}, want.playTarget, { packChecked: true }))
            else
                App.toast("info", qsTr("No newer pack version could be found."))
        } else if (none && want.thenPlay.length === 0) {
            // The versions could not be read, and the page says so.
            return
        } else if (want.update) {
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
        function onProjectPartsChanged() {
            page.openPending()
        }
    }

    function restoreFocus() {
        if (projectId !== "")
            return
        // The sheet is out of sight and gives the keyboard back.
        if (projectView)
            projectView.focus = false
        if (resultList && resultList.visible && resultList.currentIndex >= 0) {
            // Getting the keyboard brings the whole row into view. One that is partly there stays where it was left.
            const y = resultList.contentY
            resultList.forceActiveFocus()
            const row = resultList.currentItem
            if (row && row.y + row.height > y && row.y < y + resultList.height)
                resultList.contentY = y
        } else if (focusOrigin && focusOrigin !== page && focusOrigin.visible && focusOrigin.enabled && !holds(projectView, focusOrigin))
            focusOrigin.forceActiveFocus(Qt.TabFocusReason)
        else
            page.forceActiveFocus()
        focusOrigin = null
    }

    // Opens a project on the sheet. `origin` is the result it was opened from, when
    // there is one: its icon and name move into the sheet's header.
    function showProject(hit, origin) {
        const id = typeof hit === "string" ? hit : hit.id
        if (id === "" || id === projectId)
            return
        takeAs(hit)
        const fromBrowse = projectId === ""
        // A field is left out: going back to it would only put the cursor there.
        const had = page.Window.activeFocusItem
        if (fromBrowse)
            focusOrigin = had && had.cursorPosition === undefined ? had : null
        setNear(id)
        foundBy[id] = fromBrowse ? browsingIn() : "related"
        Discover.mark("click")
        // Closing the sheet gives the keyboard back to the result it was opened from.
        if (nearMode === "results" && resultList) {
            const at = findNear(id)
            if (at >= 0)
                resultList.currentIndex = at
        }
        if (fromBrowse)
            keepBrowse()
        page.navigate("discover", projectArgs(id))
        if (fromBrowse && origin)
            fly(asHit(hit), origin)
    }

    function fly(hit, origin) {
        const view = projectView
        if (Theme.reduceMotion || !view || !hit || !origin || !origin.flightTitle || view.projectId !== hit.id)
            return
        const target = view.flightTarget()
        const shift = stripOn ? stripWidth : 0
        const title = origin.flightTitle
        const icon = origin.flightIcon && origin.flightIcon.visible ? origin.flightIcon : null
        const b = title.mapToItem(page, 0, 0)
        flight.titleFrom = Qt.rect(b.x, b.y, title.width, title.height)
        flight.fromFont = title.font
        flight.fromInk = title.color
        flight.hasIcon = icon !== null
        if (icon) {
            const a = icon.mapToItem(page, 0, 0)
            flight.iconFrom = Qt.rect(a.x, a.y, icon.width, icon.height)
        }
        flight.iconTo = Qt.rect(target.icon.x + shift, target.icon.y, target.icon.width, target.icon.height)
        flight.titleTo = Qt.rect(target.title.x + shift, target.title.y, target.title.width, target.title.height)
        flight.titleSize = target.titleSize
        flight.ink = target.ink
        flight.hit = hit
        flight.leftTitle = title
        flight.leftIcon = icon
        title.opacity = 0
        if (icon)
            icon.opacity = 0
        view.flyingIcon = icon !== null
        view.flying = true
        flight.visible = true
        glide.restart()
    }

    function asHit(hit) {
        return typeof hit === "string" ? Discover.hit(hit) : hit
    }
    // Many a data pack is there as a mod too: what is opened or put in is what its card said it is.
    function takeAs(hit) {
        if (hit && typeof hit !== "string")
            Discover.takeAs(hit)
    }

    // The main button of a result or project: installs straight away when it is
    // clear where to, asks otherwise, and picks up an install that is waiting.
    function install(hit, anchor) {
        hit = asHit(hit)
        takeAs(hit)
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
                Discover.install(hit.id, "", "", cameFrom(hit.id))
        } else if (contextId !== "") {
            const here = Discover.status(hit.id, contextId)
            if (here.state === "available" || here.state === "update")
                installInto(hit, contextId, "", anchor)
        } else {
            withPopup("picker", "DiscoverInstancePicker.qml", p => p.openFor(hit, anchor, ""))
        }
    }

    // A data pack goes into one world: with more than one there, that is asked first. One that changes the land for good
    // asks in any case.
    function installInto(hit, instanceId, version, anchor) {
        held = null
        // Which worlds there are is known once the folders have been read, a moment after the first look.
        if (hit.type === "datapack" && !Discover.contentReady(instanceId))
            held = { hit: hit, instanceId: instanceId, version: version, anchor: anchor }
        else if (hit.type === "datapack" && Discover.worldsOf(instanceId, hit.id).length > (Discover.changesLand(hit.id) ? 0 : 1))
            withPopup("picker", "DiscoverInstancePicker.qml", p => p.openWorlds(hit, anchor || page, version, instanceId))
        else
            Discover.install(hit.id, instanceId, version, cameFrom(hit.id))
    }

    property var held: null
    Connections {
        target: Discover
        enabled: page.held !== null
        function onRevisionChanged() {
            const wish = page.held
            if (Discover.contentReady(wish.instanceId))
                page.installInto(wish.hit, wish.instanceId, wish.version, wish.anchor)
        }
    }

    // All of a collection, or what of it is ticked, into an instance that is there.
    function addTogether(hits, title, collection) {
        withPopup("favoritesAdd", "FavoritesAddDialog.qml", d => d.openWith(hits, title, contextId, collection))
    }
    // The same into one that is made for it: its name, version and loader are filled in and can be changed.
    function makeWith(hits, title, collection) {
        const about = collection || {}
        const ground = Covers.groundOf(hits, about.game || "", about.loader || "")
        createRequested({ from: "game", minecraft: ground.minecraft, loader: ground.loader, name: title, adds: { hits: hits, title: title, oneOf: about.oneOf || 0 } })
    }
    // Lists made from collections, by name: what was starred only for them, so it can be taken back.
    readonly property var starredBy: ({})

    // Installs one particular version of a project from its page.
    function installVersion(hit, versionId, anchor) {
        hit = asHit(hit)
        takeAs(hit)
        if (hit.type === "modpack") {
            const made = Discover.status(hit.id, "")
            if (made.state === "available")
                Discover.install(hit.id, "", versionId, cameFrom(hit.id))
            else if (versionId === made.installedId)
                openInstance(Library.byId(made.instanceId))
            else
                openUpdate(hit, versionId)
        } else if (contextId !== "") {
            installInto(hit, contextId, versionId, anchor)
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
                const made = name === "filters" ? component.createObject(headerLoader.item.filtersButton, { host: page }) : component.createObject(page)
                if (name === "picker") {
                    made.picked.connect((instanceId, version, world) => Discover.install(made.hit.id, instanceId, version, page.cameFrom(made.hit.id), world))
                    made.makeRequested.connect(() => page.makeWith([made.hit], "", null))
                } else if (name === "favoritesAdd") {
                    made.makeRequested.connect(() => page.makeWith(made.hits, made.named, made.about))
                } else if (name === "update") {
                    made.openInstanceRequested.connect(id => page.openInstance(Library.byId(id)))
                }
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
        const files = ["DiscoverInstancePicker.qml", "DiscoverUpdateDialog.qml", "DiscoverBlockedDialog.qml", "DiscoverFilterPanel.qml", "DiscoverQueueTray.qml",
                       "store/StorePlace.qml", "FavoritesAddDialog.qml"]
        warm = files.map(f => Qt.createComponent(f, Component.Asynchronous))
        // The sheet and the browser inside it are made now, behind the results, so the
        // first project opened does not wait for either.
        sheetWanted = true
    }

    function openPlace(place) {
        if (place.kind === "collection")
            Together.used("collection.open")
        // Asked for anew it starts at its top; the way back finds it where it was left.
        placeFresh = true
        // A page behind another one goes back there, and its button says so.
        const next = Object.assign({}, place)
        if (!next.from && (placeOn || projectId !== ""))
            next.from = projectId === "" && (page.place.kind === "collections" || page.place.kind === "creators") ? page.place.kind : "page"
        // Favorites is a kind of its own here, and has no front page to stand behind.
        const open = projectId !== "" ? Discover.hit(projectId) : null
        const kind = !favorites ? type : open ? open.type : "modpack"
        // Words and filters would lie over the place, so they stay behind with the step that is left.
        keepBrowse()
        setSearch("")
        appliedQuery = ""
        clearFilters()
        browsing = false
        sort = "relevance"
        browseKept = ""
        navigate("discover", { type: kind, place: next })
    }
    // A collection that goes by the words that were searched for. It has no place among projects, so it stands above them.
    readonly property var found: showFront || favorites || address || context !== null || filterCount > 0 || source !== "all" || appliedQuery.trim() === "" || Storefront.revision < 0 ? ({})
        : Storefront.collectionFor(type, appliedQuery.trim())
    // The search is put away for it, and comes back with the way back.
    property var searchBefore: null
    function openFound(one) {
        searchBefore = { words: searchText, type: type }
        openPlace({ kind: "collection", id: one.id, from: "search" })
    }
    function returnToSearch() {
        const was = searchBefore
        if (was === null || args && args.place)
            return
        searchBefore = null
        if (was.type === type && searchText === "") {
            setSearch(was.words)
            appliedQuery = typed
        }
    }
    // By name only: the page can be gone back to long after what it was opened from.
    function openCreator(creator) {
        openPlace({ kind: "creator", creator: { key: creator.key, name: creator.name, face: creator.face || "" } })
    }
    function leavePlace() {
        const was = place
        if (was === null)
            return
        backRequested()
        // Nothing to go back to (a link opened it first): the front page takes its place.
        Qt.callLater(() => {
            if (page.enabled && page.place === was)
                page.navigate("discover", { type: was.from === "favorites" ? "favorites" : page.type })
        })
    }
    // A section that is a search: the results themselves, with everything that can be done to results.
    function browseAs(section) {
        browseFrom({ versions: section.version ? [section.version] : [], loaders: section.loader ? [section.loader] : [], sort: section.sort }, false)
    }

    function hitAt(index) {
        return resultsLoader.item ? resultsLoader.item.hitAt(index) : null
    }

    // True when the keyboard went somewhere: with nothing to go to it stays where it is.
    function focusResults() {
        if (favorites) {
            if (!favoritesView)
                return false
            favoritesView.focusList()
            return true
        }
        if (placeOn)
            return placeView ? placeView.focusFirst() : false
        if (showFront)
            return frontView ? frontView.focusFirst() : false
        if (foundLoader.wanted && foundLoader.item) {
            foundLoader.item.forceActiveFocus(Qt.TabFocusReason)
            return true
        }
        return focusList()
    }
    // Up from the first of them.
    function leaveList() {
        if (foundLoader.wanted && foundLoader.item)
            foundLoader.item.forceActiveFocus(Qt.BacktabFocusReason)
        else
            focusSearch()
    }
    // The projects themselves, below a collection that was found.
    function focusList() {
        if (Discover.results.count === 0 || !resultList)
            return false
        resultList.forceActiveFocus()
        if (resultList.currentIndex < 0)
            resultList.currentIndex = 0
        return true
    }

    function stepBack() {
        if (searchText.length > 0) {
            setSearch("")
            if (args.typed === true && browsing && filterCount === 0 && source === "all")
                backRequested()
            focusSearch()
            return true
        }
        if (browsing && context === null && !favorites) {
            showSide(false)
            return true
        }
        if (placeOn) {
            leavePlace()
            return true
        }
        return false
    }

    // For scripted runs of the lab.
    function lab(command) {
        Discover.lab(command)
        if (command.op === "openResult" && Discover.results.count > (command.index || 0))
            showProject(Discover.results.get(command.index || 0).modelData, resultList ? resultList.itemAtIndex(command.index || 0) : null)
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
        else if (command.op === "step")
            step(command.by || 1)
        else if (command.op === "pasteSearch" && header)
            header.search.text = command.text
        else if (command.op === "closeProject")
            closeProject()
        else if (command.op === "prefetch" && Discover.results.count > (command.index || 0))
            Discover.prefetch(Discover.results.get(command.index || 0).modelData.id, contextId)
        else if (command.op === "dataset")
            schedule()
        else if (projectView && (command.op === "tab" || command.op === "lightbox" || command.op === "items" || command.op === "focusBody"))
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
    onVisibleChanged: {
        if (!visible)
            return
        forceActiveFocus()
        // A page made since the last time takes its place now, while nobody is reading the old one.
        if (showFront && frontType === type)
            Storefront.load(type)
    }
    Component.onCompleted: {
        headerLoader.setSource("DiscoverHeader.qml", { host: page })
        frontLoader.setSource("store/StorePage.qml", { host: page })
        filtersLoader.setSource("DiscoverFilters.qml", { host: page })
        toolbarLoader.setSource("DiscoverToolbar.qml", { host: page })
        resultsLoader.setSource("DiscoverResults.qml", { host: page })
        projectLoader.setSource("DiscoverProject.qml", { host: page })
        stripLoader.setSource("DiscoverSheetStrip.qml", { host: page })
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
    onSourceChanged: {
        schedule()
        Qt.callLater(settleSide)
    }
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
    onShowFrontChanged: {
        schedule()
        Qt.callLater(settleSide)
    }
    onFilterCountChanged: Qt.callLater(settleSide)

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
                App.toast("info", job.kind === "modUpdate" ? qsTr("An update in %1 needs a file").arg(job.instanceName) : qsTr("%1 needs files from CurseForge").arg(job.title),
                          job.kind === "modUpdate" ? qsTr("It can only be downloaded from CurseForge's site. Open Discover to get it.") : qsTr("Open Discover to download them."))
        }
        function onQueueChanged() {
            if (Discover.queue.length > 0)
                page.trayWanted = true
        }
    }

    Connections {
        target: page.frontView
        function onOpened(hit, origin) { page.showProject(hit, origin) }
        function onInstallRequested(hit, anchor) { page.install(hit, anchor) }
        function onInstanceRequested(id) { page.openInstance(Library.byId(id)) }
        function onSeeAll(section) {
            if (section.form === "collections")
                page.openPlace({ kind: "collections" })
            else if (section.sort)
                page.browseAs(section)
            else
                page.openPlace({ kind: "section", key: section.key })
        }
        function onCollectionOpened(collection) { page.openPlace({ kind: "collection", id: collection.id }) }
        function onCreatorOpened(creator) { page.openCreator(creator) }
        function onCreatorsOpened() { page.openPlace({ kind: "creators" }) }
        function onKindOpened(key) {
            page.browseFrom({ categories: [key] }, false)
        }
    }

    // The neighbouring result from anywhere on the sheet, the browser included.
    Shortcut {
        sequences: ["Alt+Down"]
        enabled: page.enabled && page.visible && page.projectId !== "" && page.nearIndex >= 0
        onActivated: page.step(1)
    }
    Shortcut {
        sequences: ["Alt+Up"]
        enabled: page.enabled && page.visible && page.projectId !== "" && page.nearIndex >= 0
        onActivated: page.step(-1)
    }

    Item {
        id: browse
        anchors.fill: parent
        // Kept as it is under the sheet; not drawn once the sheet has covered it.
        visible: page.projectId === "" || sheet.shown < 1 || sheet.lift < 1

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
            // Where the front page's first picture comes, at its size.
            visible: frontLoader.status !== Loader.Ready && page.showFront && !page.placeOn
            x: page.areaX
            y: page.bodyTop
            width: page.width - page.areaX - page.gutter
            height: Math.round(Math.max(300, Math.min(520, width * 0.35)))
            radius: Theme.radiusLg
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
            visible: !page.favorites && !page.showFront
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

        // Made the first time a search finds one, then kept.
        Loader {
            id: foundLoader
            readonly property bool wanted: resultsLoader.visible && (page.found.id || "") !== ""
            property bool had: false
            onWantedChanged: if (wanted) had = true
            x: page.areaX
            y: page.bodyTop + page.toolbarHeight + 12
            width: page.areaWidth
            height: 84
            active: had
            visible: wanted
            onActiveChanged: if (active) setSource("store/StoreFound.qml", { host: page })
        }

        Loader {
            id: resultsLoader
            x: page.areaX
            y: page.bodyTop + page.toolbarHeight + 12 + (foundLoader.wanted ? foundLoader.height + 14 : 0)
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
            active: page.failed || (page.showFront && !page.placeOn && Storefront.state === "error")
            sourceComponent: EmptyState {
                objectName: "discoverError"
                iconName: page.trouble === "rateLimited" ? "hourglass" : page.trouble === "server" ? "server-crash" : "wifi-off"
                // Only a lost connection gets the picture; the other two say something about the service.
                art: page.trouble === "offline" || page.trouble === ""
                title: page.errorTitle
                detail: page.errorDetail

                Button {
                    variant: "primary"
                    iconName: "refresh-cw"
                    text: qsTr("Try again")
                    onClicked: page.retry()
                }
                Button {
                    visible: page.source === "all" && page.trouble !== "offline"
                    text: qsTr("Search Modrinth only")
                    onClicked: page.source = "modrinth"
                }
            }
        }
        // The sites could not be reached and this is the copy from an earlier day.
        Row {
            id: savedLine
            objectName: "discoverSaved"
            visible: page.showFront && (!page.placeOn || ["collection", "collections", "section"].indexOf(page.place.kind) >= 0) && Storefront.saved && Storefront.state === "ready"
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
                text: qsTr("Showing saved results from %1. Modrinth and CurseForge can't be reached right now.").arg(Dates.say(Storefront.savedAt, "day"))
                role: "small"
                color: Theme.textMuted
            }
            Button {
                anchors.verticalCenter: parent.verticalCenter
                size: "sm"
                variant: "ghost"
                text: qsTr("Try again")
                onClicked: Storefront.retry()
            }
        }
        Loader {
            id: frontLoader
            x: page.areaX
            y: page.bodyTop + (savedLine.visible ? 16 : -24)
            width: page.width - x
            height: page.bodyHeight - y
            active: headerLoader.status === Loader.Ready
            asynchronous: true
            visible: page.showFront && !page.placeOn && Storefront.state !== "error"
        }
        // Made the first time one is opened, then kept.
        Loader {
            id: placeLoader
            x: page.areaX
            y: page.bodyTop + (savedLine.visible ? 16 : -24)
            width: page.width - x
            height: page.bodyHeight - y
            active: page.placeWanted
            visible: page.placeOn
            onActiveChanged: if (active) setSource("store/StorePlace.qml", { host: page, place: Qt.binding(() => page.place !== null ? page.place : ({})) })
        }
        // A page was made while this one was being looked at: it waits to be asked for.
        Button {
            id: newer
            objectName: "discoverNewer"
            visible: opacity > 0
            opacity: page.showFront && !page.placeOn && Storefront.waiting ? 1 : 0
            anchors.horizontalCenter: parent.horizontalCenter
            y: page.bodyTop + 4
            variant: "primary"
            iconName: "arrow-up"
            text: qsTr("Show today's page")
            onClicked: {
                Storefront.showNew()
                if (page.frontView)
                    page.frontView.positionViewAtBeginning()
            }

            Behavior on opacity {
                NumberAnimation { duration: Theme.normal }
            }
        }
    }

    // The results under the sheet, dimmed while it comes and goes.
    Rectangle {
        anchors.fill: parent
        visible: sheet.shown > 0 && browse.visible
        color: Theme.alpha(Theme.window, 0.6 * sheet.shown)
        z: 1
    }

    // The results beside the sheet, on a wide window.
    Loader {
        id: stripLoader
        width: page.stripWidth
        height: page.bodyHeight
        active: page.sheetWanted
        asynchronous: true
        visible: page.stripOn && sheet.shown > 0
        opacity: sheet.shown
        enabled: page.projectId !== ""
        z: 2
    }

    // The project sheet. It rises over the results and goes down the way it came.
    Item {
        id: sheet

        readonly property bool up: page.projectId !== ""
        // Where it is (0 down, 1 up) and how much of it is seen; they move apart so it is solid
        // well before it has finished rising.
        property real lift: up ? 1 : 0
        property real shown: up ? 1 : 0
        readonly property real reveal: shown

        x: page.stripOn ? page.stripWidth : 0
        y: Math.round((1 - lift) * (up ? 32 : 12))
        width: page.width - x
        height: page.bodyHeight
        visible: shown > 0 || page.sheetWarming
        // Only while a project is open: one that is going lets the results have the pointer at once.
        enabled: up
        // While it warms up it is there at a hundredth, so the browser inside really draws.
        opacity: shown > 0 ? (up ? Theme.enterFrom + (1 - Theme.enterFrom) * shown : shown) : (page.sheetWarming ? 0.01 : 0)
        z: 2

        Timer {
            id: warmed
            interval: 3000
            onTriggered: page.sheetWarming = false
        }

        Behavior on lift {
            NumberAnimation {
                duration: sheet.up ? Theme.page : Theme.fast
                easing.type: Easing.BezierSpline
                easing.bezierCurve: sheet.up ? Theme.emphasized : Theme.exit
            }
        }
        Behavior on shown {
            NumberAnimation {
                duration: Theme.fast
                easing.type: Easing.BezierSpline
                easing.bezierCurve: sheet.up ? Theme.standard : Theme.exit
            }
        }
        // Down and out of sight: what the page still waited for is called off.
        onShownChanged: if (shown === 0 && page.projectId === "") Discover.closeProject()

        Rectangle {
            width: parent.width
            // Past the bottom edge while it rises, so the results never show under it.
            height: parent.height + 48
            color: Theme.window
        }
        // Nothing on the sheet's empty ground reaches the results underneath.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            hoverEnabled: true
            onWheel: wheel => wheel.accepted = true
        }

        // Until the sheet has been built, the first time: the same shape as its own header.
        Skeleton {
            visible: projectLoader.status !== Loader.Ready
            x: page.gutter
            y: 60
            width: 72
            height: 72
            radius: 18
        }
        Column {
            visible: projectLoader.status !== Loader.Ready
            x: page.gutter + 92
            y: 64
            spacing: 12

            Skeleton { width: 260; height: 28 }
            Skeleton { width: 180; height: 14 }
            Skeleton { width: 220; height: 14 }
        }

        Loader {
            id: projectLoader
            anchors.fill: parent
            active: page.sheetWanted
            asynchronous: true
            onLoaded: {
                page.sheetWarming = true
                warmed.restart()
                if (page.projectId === "")
                    return
                item.open(page.projectId, 0)
                if (Pad.active)
                    item.focusStart()
                else
                    item.forceActiveFocus()
            }
        }
    }

    // The icon and name of the result a project was opened from, on their way into the
    // sheet's header. Not made to move when motion is turned down.
    Item {
        id: flight

        property var hit: null
        property real t: 0
        property bool hasIcon: false
        property rect iconFrom
        property rect iconTo
        property rect titleFrom
        property rect titleTo
        property real titleSize: 30
        property font fromFont
        property color fromInk: Theme.text
        property color ink: Theme.text
        // The result's own icon and name, out of sight while their copies fly.
        property Item leftTitle: null
        property Item leftIcon: null

        function mix(from, to) {
            return from + (to - from) * t
        }
        // 0 before `a`, 1 after `b`, in between on a line.
        function span(a, b) {
            return Math.max(0, Math.min(1, (t - a) / (b - a)))
        }

        function land() {
            visible = false
            if (leftTitle)
                leftTitle.opacity = 1
            if (leftIcon)
                leftIcon.opacity = 1
            leftTitle = null
            leftIcon = null
            if (page.projectView)
                page.projectView.flying = false
        }

        anchors.fill: parent
        visible: false
        z: 3

        DiscoverIcon {
            visible: flight.hasIcon
            x: flight.mix(flight.iconFrom.x, flight.iconTo.x)
            y: flight.mix(flight.iconFrom.y, flight.iconTo.y)
            size: Math.max(1, flight.iconTo.width)
            transformOrigin: Item.TopLeft
            scale: flight.mix(flight.iconFrom.width / Math.max(1, flight.iconTo.width), 1)
            source: flight.hit ? flight.hit.icon : ""
            name: flight.hit ? flight.hit.title : ""
        }
        // The name leaves in the card's own face and arrives in the header's.
        Text {
            x: flight.mix(flight.titleFrom.x, flight.titleTo.x)
            y: flight.mix(flight.titleFrom.y, flight.titleTo.y)
            width: flight.titleFrom.width
            transformOrigin: Item.TopLeft
            scale: flight.mix(1, flight.titleSize / Math.max(1, flight.fromFont.pixelSize))
            opacity: 1 - flight.span(0.1, 0.55)
            text: flight.hit ? flight.hit.title : ""
            textFormat: Text.PlainText
            font: flight.fromFont
            color: flight.fromInk
            elide: Text.ElideRight
        }
        Label {
            x: flight.mix(flight.titleFrom.x, flight.titleTo.x)
            y: flight.mix(flight.titleFrom.y, flight.titleTo.y)
            width: flight.titleTo.width
            transformOrigin: Item.TopLeft
            scale: flight.mix(Math.max(1, flight.fromFont.pixelSize) / flight.titleSize, 1)
            opacity: flight.span(0.3, 0.75)
            text: flight.hit ? flight.hit.title : ""
            role: "display"
            font.pixelSize: flight.titleSize
            color: flight.ink
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            lineHeight: 1.0
        }

        NumberAnimation {
            id: glide
            target: flight
            property: "t"
            from: 0
            to: 1
            duration: Theme.page + 60
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Theme.emphasized
            onFinished: flight.land()
        }
    }
    // The sheet was closed, or another project put on it, while they were on their way.
    Connections {
        target: page
        function onProjectIdChanged() {
            if (flight.visible && (!flight.hit || flight.hit.id !== page.projectId)) {
                glide.stop()
                flight.land()
            }
        }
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
