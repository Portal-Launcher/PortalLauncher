import QtQuick
import Portal
import Portal.Backend
import Portal.Skin
import "../Format.js" as Format

// Skins: the figure on its stage, the saved skins and outfits beside it, and
// the editor that takes the page over while a skin is being painted.
Item {
    id: page

    property string mode: "browse"       // browse, edit
    property string tab: "skins"         // skins, capes, outfits, history
    property string historyKey: ""       // the history entry on the stage while the history tab is open
    property int lastHistoryUndo: 0
    property bool historyOpened: false
    // The history exists only where a backend keeps one.
    readonly property var history: Wardrobe.history !== undefined ? Wardrobe.history : null
    readonly property bool historyTab: tab === "history" && history !== null
    // Refreshed whenever the record changes, so the stage follows a row that moved or went.
    readonly property var historyPick: historyTab && historyKey !== "" && history.count >= 0 && history.wearingKey !== null ? history.entry(historyKey) : null
    property string selectedId: ""       // the saved skin on the stage, "" for the account's own
    property bool lookSlim: false        // arm style and cape the stage shows for it
    property string lookCapeId: ""
    property string failedId: ""         // the skin whose last wear request failed
    property string applyingOutfitId: ""
    property var problems: []            // [{ name, reason }] files that were refused
    property bool dropPreview: false     // lab: shows the drop target without a real drag

    property bool wide: false            // the stage has the page to itself
    property string sortBy: "recent"     // recent, name, worn
    property bool favoritesOnly: false
    property var marked: ({})            // skinId: true for cards picked for a shared action
    property string markAnchor: ""
    property int lastRemoved: 0          // what Undo brings back
    property var goneOutfits: ({})       // deleted outfits by the number in their message's Undo
    property int lastOutfit: 0
    property bool keptOffered: false     // the message about changes that were not saved has been shown
    property string wearAsked: ""        // the skin this page last asked to wear, until it is on or refused
    property bool keeping: false         // the account's own skin is being saved for a choice made about it
    property bool fromBehind: false      // the figure was turned round to show a cape
    // For scripted runs that check the clocks: how far an ordinary animation and the figure's pose
    // have run since a moment that was also read off the wall clock.
    property real clockRun: 0
    property double clockWall: 0
    property real clockPose: 0

    NumberAnimation {
        id: clockAnimation
        target: page
        property: "clockRun"
        from: 0
        to: 3600000
        duration: 3600000
    }
    // The same for the kind of animation that runs beside the renderer, which is what turns a Spinner.
    // Where it got to is only written back when it is stopped.
    property double clockStopWall: 0
    Item {
        id: clockMark
        width: 1
        height: 1

        XAnimator on x {
            id: clockAnimator
            running: false
            from: 0
            to: 3600000
            duration: 3600000
        }
    }

    readonly property bool tight: height < 660
    readonly property int gutter: tight ? 18 : 28
    readonly property int gap: tight ? 20 : 32
    readonly property real sideFull: Math.round(Math.max(316, Math.min(640, (width - gutter * 2 - gap) * 0.43)))
    // 0 with the shelf beside the stage, 1 with the stage alone.
    property real spread: wide ? 1 : 0
    readonly property real stageWidth: width - gutter * 2 - (1 - spread) * (gap + sideFull)
    readonly property real sideX: gutter + stageWidth + gap
    readonly property int markedCount: Object.keys(marked).length
    // What an action on the picked skins is for: a search can hide some of them, and nothing happens to those.
    readonly property var pickedIds: shownSkins.filter(s => marked[s.skinId] === true).map(s => s.skinId)

    Behavior on spread {
        NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }

    readonly property var skin: Wardrobe.skinById(selectedId)
    readonly property var lookCape: skin ? Wardrobe.capeById(lookCapeId) : Wardrobe.capeById(Wardrobe.current.capeId)
    readonly property bool sameSkinWorn: skin !== null && Wardrobe.current.skinId === skin.skinId && String(Wardrobe.current.file) === String(skin.file)
    readonly property bool worn: sameSkinWorn && Wardrobe.current.slim === lookSlim && Wardrobe.current.capeId === lookCapeId
    readonly property string wearState: {
        if (!skin) {
            if (Wardrobe.loading)
                return "loading"
            if (!Wardrobe.signedIn)
                return "signedOut"
            return String(Wardrobe.current.file) !== "" ? "unsaved" : "none"
        }
        if (!Wardrobe.signedIn)
            return "signedOut"
        if (Wardrobe.loading)
            return "loading"
        if (Wardrobe.applying)
            return Wardrobe.applyingSkinId === skin.skinId ? "busy" : "blocked"
        if (failedId === skin.skinId && Wardrobe.applyError !== "")
            return "failed"
        return worn ? "done" : "idle"
    }
    readonly property var shownSkins: {
        const words = search.text.trim().toLowerCase()
        let list = Wardrobe.skins
        if (words.length > 0)
            list = list.filter(s => s.name.toLowerCase().indexOf(words) >= 0)
        if (favoritesOnly)
            list = list.filter(s => s.favorite === true)
        if (sortBy === "name")
            list = list.slice().sort((a, b) => a.name.localeCompare(b.name))
        else if (sortBy === "worn")
            list = list.slice().sort((a, b) => (b.worn || 0) - (a.worn || 0) || b.added - a.added)
        return list
    }
    readonly property bool dialogOpen: nameDialog.opened || deleteDialog.opened || unsavedDialog.opened || playerDialog.opened
                                       || linkDialog.opened || launchDialog.opened || importDialog.opened || fillDialog.opened
                                       || clearHistoryDialog.opened

    // A click on a card: picks it, or with Ctrl or Shift (or while others are marked) marks it for a shared action.
    function cardClicked(target, modifiers) {
        const id = target.skinId
        if (modifiers & Qt.ShiftModifier) {
            const from = shownSkins.findIndex(s => s.skinId === (markAnchor !== "" ? markAnchor : selectedId))
            const to = shownSkins.findIndex(s => s.skinId === id)
            if (from >= 0 && to >= 0) {
                const next = Object.assign({}, marked)
                for (let i = Math.min(from, to); i <= Math.max(from, to); i++)
                    next[shownSkins[i].skinId] = true
                marked = next
                return
            }
        }
        if ((modifiers & Qt.ControlModifier) || markedCount > 0) {
            const next = Object.assign({}, marked)
            // The first Ctrl click also takes the card that was on the stage, the way file managers do.
            if (markedCount === 0 && selectedId !== id && shownSkins.some(s => s.skinId === selectedId))
                next[selectedId] = true
            if (next[id])
                delete next[id]
            else
                next[id] = true
            marked = next
            markAnchor = id
            return
        }
        markAnchor = id
        select(id)
    }

    function clearMarks() {
        marked = ({})
    }

    function deleteMarked() {
        const ids = pickedIds
        if (ids.length === 0)
            return
        const next = Object.assign({}, marked)
        for (const id of ids)
            delete next[id]
        marked = next
        Wardrobe.removeMany(ids)
    }

    function favoriteMarked() {
        const ids = pickedIds
        const all = ids.every(id => (Wardrobe.skinById(id) || {}).favorite === true)
        for (const id of ids)
            Wardrobe.setFavorite(id, !all)
    }

    function paste() {
        const got = Wardrobe.paste()
        if (got.indexOf("name:") === 0)
            playerDialog.lookFor(got.substring(5))
        else if (got === "")
            App.toast("info", qsTr("No skin to paste"), qsTr("Copy a 64 by 64 PNG, a link to one, or a player name first."))
    }

    function takePhoto(size, shape, how) {
        const tall = Math.max(64, Math.min(4096, size))
        const across = shape === "portrait" ? Math.round(tall * 3 / 4) : tall
        stage.view.takePhoto(across, tall, how)
    }

    // LB and RB: Skins, Capes, Outfits and History, as the switch above the shelf picks them. The keyboard
    // goes with the shelf it was on, to the switch, since what it was on is gone.
    function padShoulder(step) {
        if (mode !== "browse" || wide)
            return false
        const order = tabs.options.map(o => o.value)
        const to = Math.max(0, Math.min(order.length - 1, order.indexOf(tab) + step))
        if (order[to] === tab)
            return false
        const onShelf = Pad.within(shelfArea)
        tab = order[to]
        clearMarks()
        if (onShelf)
            tabs.forceActiveFocus(Qt.TabFocusReason)
        return true
    }

    function focusSearch() {
        if (mode !== "browse")
            return
        tab = "skins"
        search.forceActiveFocus()
        search.selectAll()
    }

    function select(skinId) {
        const s = Wardrobe.skinById(skinId)
        if (!s) {
            selectedId = ""
            return
        }
        lookSlim = s.slim
        lookCapeId = s.capeId
        selectedId = skinId
    }

    // The skin on the stage as one of the wardrobe's. Arms and a cape belong to a saved skin, so the
    // account's own is saved the moment one of them is picked for it.
    function keptSkin() {
        if (skin || wearState !== "unsaved")
            return skin
        keeping = true
        const kept = Wardrobe.addCurrent()
        keeping = false
        if (!kept)
            return null
        select(kept.skinId)
        App.toast("success", qsTr("Saved to your skins as %1").arg(kept.name), "")
        return Wardrobe.skinById(kept.skinId)
    }

    function pickArms(slim) {
        const kept = keptSkin()
        if (!kept)
            return
        lookSlim = slim
        Wardrobe.setArmStyle(kept.skinId, slim)
    }

    function pickCape(capeId) {
        const kept = keptSkin()
        if (!kept)
            return
        lookCapeId = capeId
        Wardrobe.setCape(kept.skinId, capeId)
        showBack(capeId !== "" || tab === "capes")
    }

    // A cape hangs on the back, so that is where the figure turns while one is being picked.
    function showBack(on) {
        if (on && !fromBehind)
            stage.view.turnTo(204, 10)
        else if (!on && fromBehind)
            stage.view.resetView()
        fromBehind = on
    }
    onTabChanged: showBack(tab === "capes")

    // What the account wears if that is saved here, otherwise the newest skin.
    function selectDefault() {
        if (Wardrobe.loading) {
            selectedId = ""
            return
        }
        const mine = Wardrobe.current.skinId
        if (mine !== "" && Wardrobe.skinById(mine)) {
            select(mine)
            lookSlim = Wardrobe.current.slim
            lookCapeId = Wardrobe.current.capeId
        } else if (String(Wardrobe.current.file) === "" && Wardrobe.skins.length > 0) {
            select(Wardrobe.skins[0].skinId)
        } else {
            selectedId = ""
        }
    }

    function wear() {
        if (!skin || Wardrobe.applying || !Wardrobe.signedIn)
            return
        failedId = ""
        applyingOutfitId = ""
        wearAsked = skin.skinId
        Wardrobe.wear(skin.skinId, lookSlim, lookCapeId)
    }

    // Puts an outfit on the stage without wearing it.
    function showOutfit(outfit) {
        const s = Wardrobe.skinById(outfit.skinId)
        if (!s)
            return false
        selectedId = s.skinId
        lookSlim = outfit.slim
        lookCapeId = outfit.capeId
        return true
    }

    function wearOutfit(outfit) {
        if (Wardrobe.applying || !showOutfit(outfit))
            return
        if (!Wardrobe.signedIn) {
            App.toast("info", qsTr("Sign in to wear outfits"), qsTr("You can still preview the outfit."))
            return
        }
        failedId = ""
        applyingOutfitId = outfit.outfitId
        wearAsked = outfit.skinId
        Wardrobe.wearOutfit(outfit.outfitId)
    }

    function addFile(file) {
        Wardrobe.addFromFile(file)
    }

    // ---- the history

    onHistoryTabChanged: {
        if (historyTab) {
            historyOpened = true
            // The figure on the stage starts as the newest entry, which is what is worn now.
            if (historyKey === "" || history.indexOfKey(historyKey) < 0)
                historyKey = history.keyAt(0)
        }
        Wardrobe.historyShown(visible && historyTab)
    }
    onVisibleChanged: {
        if (history !== null)
            Wardrobe.historyShown(visible && historyTab)
        offerKeptEdit()
    }

    Connections {
        target: page.history
        // An entry that was taken out leaves the stage to the newest one; the first sighting fills an empty stage.
        function onCountChanged() {
            if (page.historyTab && (page.historyKey === "" || page.history.indexOfKey(page.historyKey) < 0))
                page.historyKey = page.history.keyAt(0)
        }
        function onRemoved(token, count) {
            page.lastHistoryUndo = token
            App.toastAction("info", qsTr("Removed %Ln skins from the history", "", count),
                            count === 1 ? qsTr("Its picture was deleted from this PC.") : qsTr("Their pictures were deleted from this PC."), qsTr("Undo"), "wardrobe.historyBack:" + token)
        }
    }

    function wearFromHistory(key) {
        const entry = history.entry(key)
        if (!entry || Wardrobe.applying)
            return
        historyKey = key
        if (!Wardrobe.signedIn) {
            App.toast("info", qsTr("Sign in to wear skins"), qsTr("You can still preview the skin."))
            return
        }
        failedId = ""
        wearAsked = ""
        historyWearing = key
        Wardrobe.wearFromHistory(key)
    }
    property string historyWearing: ""   // the history entry this page asked to wear, until it is on or refused

    function keepFromHistory(key) {
        const entry = history.entry(key)
        if (!entry)
            return null
        const had = entry.shelfSkinId
        const skin = Wardrobe.keepFromHistory(key)
        if (skin && had === "")
            App.toastAction("success", qsTr("Saved to your skins as %1").arg(skin.name), "", qsTr("Show"), "wardrobe.showSkin:" + skin.skinId)
        else if (skin)
            App.toastAction("info", qsTr("Already in your skins as %1").arg(skin.name), "", qsTr("Show"), "wardrobe.showSkin:" + skin.skinId)
        return skin
    }

    function editFromHistory(key) {
        const skin = Wardrobe.keepFromHistory(key)
        if (!skin)
            return
        tab = "skins"
        edit(skin)
    }

    function showSkinMenu(target, item, x, y) {
        select(target.skinId)
        skinMenu.skin = target
        skinMenu.popup(item, x, y)
    }

    function edit(target) {
        if (!target)
            return
        select(target.skinId)
        if (!editor.load(target)) {
            App.toast("error", qsTr("%1 could not be opened").arg(target.name), editor.document.error)
            return
        }
        if (Wardrobe.holdEdit(target.skinId, editor.document) === true) {
            editor.swatches = editor.document.palette(16)
            App.toast("info", qsTr("Your changes to %1 were restored").arg(target.name), qsTr("They are not saved yet."))
        }
        mode = "edit"
        editor.forceActiveFocus()
    }

    // Portal was closed on a drawing: said once, when the page is in front and the skins are there.
    function offerKeptEdit() {
        if (keptOffered || !visible || mode !== "browse" || Wardrobe.loading || typeof Wardrobe.keptEdit !== "function")
            return
        keptOffered = true
        const kept = Wardrobe.skinById(Wardrobe.keptEdit())
        if (kept)
            App.toastAction("info", qsTr("You have unsaved changes to %1").arg(kept.name), qsTr("Portal closed before they were saved."), qsTr("Keep editing"), "wardrobe.keptEdit:" + kept.skinId)
    }

    function saveEdits() {
        if (!editor.skin)
            return false
        if (!Wardrobe.saveEdited(editor.skin.skinId, editor.document)) {
            // Without the document's own error the backend has already said what went wrong.
            if (editor.document.error)
                App.toast("error", qsTr("%1 was not saved").arg(editor.skin.name), editor.document.error)
            return false
        }
        editor.skin = Wardrobe.skinById(editor.skin.skinId)
        lookSlim = editor.skin.slim
        App.toast("success", qsTr("Saved %1").arg(editor.skin.name), page.worn ? "" : qsTr("Press Wear this skin to put the new version on your account."))
        return true
    }

    function leaveEditor(force) {
        if (editor.modified && !force) {
            unsavedDialog.open()
            return
        }
        Wardrobe.releaseEdit()
        mode = "browse"
        shelf.focusQuietly()
    }

    function saveLook() {
        const kept = keptSkin()
        if (kept)
            askName("outfit", qsTr("Name this outfit"), qsTr("Save outfit"), kept.name, kept)
    }

    function askName(purpose, title, confirm, initial, subject) {
        nameDialog.purpose = purpose
        nameDialog.subject = subject || null
        nameDialog.title = title
        nameDialog.confirmText = confirm
        nameDialog.ask(initial)
    }

    function dismissProblems() {
        problems = []
    }

    // What a scripted run can ask the page about itself.
    function probe() {
        return {
            mode: mode,
            tab: tab,
            selected: selectedId,
            skins: Wardrobe.skins.length,
            hasUnsavedEdits: Wardrobe.hasUnsavedEdits,
            unsavedSkinName: Wardrobe.unsavedSkinName,
            focusItem: String(Window.window ? Window.window.activeFocusItem : ""),
            pageFocus: activeFocus,
            stageResting: stage.view.resting,
            stageYaw: stage.view.yaw,
            stagePitch: stage.view.pitch,
            stageDrawing: stage.view.animating,
            stageFrames: stage.view.framesDrawn(),
            clock: { wallMs: Date.now() - clockWall, animationMs: clockRun, poseMs: (stage.view.poseClock() - clockPose) * 1000,
                     animatorMs: clockMark.x, animatorWallMs: clockStopWall },
            paintCost: editor.painter.cost(),
            wide: wide,
            marked: markedCount,
            shown: shownSkins.length,
            found: Wardrobe.found.length,
            lastCopy: typeof Wardrobe.lab === "function" ? Wardrobe.lab({ op: "lastCopy" }) : null,
            // What the real backend holds and the last request its test double was handed (null with the lab's fake).
            backend: typeof Wardrobe.lab === "function" ? Wardrobe.lab({ op: "state" }) : null,
            lastWear: typeof Wardrobe.lab === "function" ? Wardrobe.lab({ op: "lastWear" }) : null,
            signedIn: Wardrobe.signedIn,
            loading: Wardrobe.loading,
            current: Wardrobe.current.skinId,
            applying: Wardrobe.applying,
            applyError: Wardrobe.applyError,
            outfits: Wardrobe.outfits.length,
            capes: Wardrobe.capes.length,
            history: history && typeof Wardrobe.lab === "function" ? Wardrobe.lab({ op: "history" }) : null,
            historyKey: historyKey,
            historyRows: historyLoader.item ? historyLoader.item.list.count : 0
        }
    }

    // Scripted runs reach the page and the fake backend through this.
    function lab(c) {
        switch (c.op) {
        case "focusStage": stage.forceActiveFocus(); break
        case "saveUnsaved": Wardrobe.saveUnsavedEdits(); break
        case "discardUnsaved": Wardrobe.discardUnsavedEdits(); break
        case "select": select(c.skinId); break
        case "tab": tab = c.name; break
        case "edit": edit(Wardrobe.skinById(c.skinId || selectedId)); break
        case "browse": leaveEditor(true); break
        case "drop": addFile(String(c.file).indexOf(":") > 0 ? c.file : Wardrobe.skinDir + c.file); break
        case "dropPreview": dropPreview = c.on !== false; break
        case "pose": stage.pose = c.name; break
        case "wide": wide = c.on !== false; break
        case "clock":
            if (c.on === false) {
                clockStopWall = Date.now() - clockWall
                clockAnimator.stop()
                clockAnimation.stop()
            } else {
                clockWall = Date.now()
                clockPose = stage.view.poseClock()
                clockAnimation.restart()
                clockAnimator.restart()
            }
            break
        case "historyPick": historyKey = c.key || history.keyAt(c.row || 0); historyLoader.item.reveal(historyKey); break
        case "historyMenu": {
            const row = c.row || 0
            historyKey = history.keyAt(row)
            historyMenu.key = historyKey
            historyLoader.item.reveal(historyKey)
            const item = historyLoader.item.list.itemAtIndex(row)
            historyMenu.popup(item || historyLoader.item, (item ? item.width : 300) - 250, 44)
            break
        }
        case "historyWear": wearFromHistory(history.keyAt(c.row || 0)); break
        case "historyKeep": return keepFromHistory(history.keyAt(c.row || 0))
        case "historyEdit": editFromHistory(history.keyAt(c.row || 0)); break
        case "historyRemove": history.remove(history.keyAt(c.row || 0)); break
        case "historyUndo": history.undo(lastHistoryUndo); break
        case "historyFill": fillDialog.look(); break
        case "historyFillAll": {
            const all = {}
            for (const f of fillDialog.fresh)
                all[f.key] = true
            fillDialog.picked = all
            break
        }
        case "historyClear": clearHistoryDialog.open(); break
        case "historyScroll": historyLoader.item.list.positionViewAtIndex(c.row || 0, ListView.Beginning); break
        case "historyHover": {
            const item = historyLoader.item.list.itemAtIndex(c.row || 0)
            return item ? item.objectName : ""
        }
        case "capeTray": tab = "capes"; break
        case "cape": lookCapeId = c.id; break
        case "sort": sortBy = c.by; break
        case "favorites": favoritesOnly = c.on !== false; break
        case "zoom": stage.view.zoomBy(c.by || 1.5); break
        case "wings": stage.showElytra = c.on !== false; stage.spreadWings = c.spread === true; break
        case "photo": takePhoto(c.size || 1024, c.shape || "square", c.how || "save"); break
        case "paste": paste(); break
        case "import": Wardrobe.scanOtherLaunchers(); importDialog.open(); break
        case "mark": cardClicked(Wardrobe.skinById(c.skinId), Qt.ControlModifier); break
        case "deleteMarked": deleteMarked(); break
        case "undoLast": Wardrobe.undoRemove(lastRemoved); break
        case "undoOutfit": App.toastActionTriggered("wardrobe.outfitBack:" + lastOutfit); break
        case "turntable": stage.turntable = c.on !== false; break
        case "layer": stage[c.name] = c.on !== false; break
        case "view": c.reset ? stage.view.resetView() : stage.view.turnTo(c.yaw || 0, c.pitch || 0); break
        case "stageSet": stage.view[c.name] = c.value; break
        case "tool": editor.tool = c.name; break
        case "hidePart": editor.togglePart(c.name); break
        case "resetPaintCost": editor.painter.resetCost(); break
        case "exportEdited": Wardrobe.exportEdited(editor.document, c.name || "Edited"); break
        case "brush": editor.brush = c.size; break
        case "paintOn": editor.surface = c.name; break
        case "mirror": editor.document.mirror = c.on !== false; break
        case "parts": editor.showParts = c.on !== false; break
        case "color": editor.colors.setColor(Qt.color(c.hex)); break
        case "editorView": editor.modelView.turnTo(c.yaw || 0, c.pitch || 0); break
        case "editorTurntable": editor.modelView.turntable = c.on !== false; break
        case "loading":
            // The backend owns this state, and both the fake and the real one answer the same lab command.
            Wardrobe.lab(c)
            selectDefault()
            break
        case "dialog":
            if (c.name === "player")
                playerDialog.open()
            else if (c.name === "link")
                linkDialog.open()
            else if (c.name === "launch")
                launchDialog.show(Wardrobe.outfitById(c.outfitId))
            else if (c.name === "delete")
                deleteDialog.show(Wardrobe.skinById(c.skinId || selectedId))
            break
        default: {
            const answer = Wardrobe.lab(c)
            if (c.op === "dataset" || c.op === "signedIn")
                selectDefault()
            return answer
        }
        }
    }

    Component.onCompleted: {
        // The lab's fake backend borrows a document to check files. The real one checks them itself.
        if (Wardrobe.inspector !== undefined)
            Wardrobe.inspector = inspector
        selectDefault()
        offerKeptEdit()
    }

    SkinDocument {
        id: inspector
    }

    Connections {
        target: Wardrobe

        function onWearSucceeded(skin) {
            page.failedId = ""
            const asked = page.wearAsked === skin.skinId
            page.wearAsked = ""
            if (page.historyWearing !== "") {
                const fromHistory = page.historyWearing
                page.historyWearing = ""
                if (page.historyTab && page.historyKey === fromHistory && page.mode === "browse")
                    stage.greet()
                else
                    App.toast("success", qsTr("Wearing %1").arg(skin.name), qsTr("Minecraft shows it the next time you join a world."))
                return
            }
            if (page.mode === "browse" && page.selectedId === skin.skinId)
                stage.greet()
            else if (asked && page.visible)
                // Done while something else was on the stage, so the stage cannot say it.
                App.toast("success", qsTr("Wearing %1").arg(skin.name), qsTr("Minecraft shows it the next time you join a world."))
        }
        function onWearFailed(skin, reason) {
            page.wearAsked = ""
            page.failedId = skin.skinId
            if (page.historyWearing !== "") {
                page.historyWearing = ""
                App.toast("error", qsTr("Couldn't change to that skin"), reason)
                return
            }
            if (page.selectedId !== skin.skinId || page.mode !== "browse")
                App.toast("error", qsTr("Couldn't change to %1").arg(skin.name), reason)
        }
        function onSkinAdded(skin) {
            if (page.keeping)
                return
            page.tab = "skins"
            search.clear()
            page.select(skin.skinId)
            Qt.callLater(shelf.reveal, skin.skinId)
        }
        function onAddFailed(what, reason) {
            if (linkDialog.opened)
                return
            page.problems = page.problems.concat([{ name: what, reason: reason }]).slice(-4)
            problemTimer.restart()
        }
        function onFileChosen(purpose, file) {
            if (purpose === "add") {
                page.addFile(file)
            } else if (purpose === "replace" && page.mode === "edit") {
                if (!editor.replaceTexture(file))
                    App.toast("error", qsTr("The texture was not replaced"), editor.document.error)
            }
        }
        function onSkinsRemoved(token, names) {
            page.lastRemoved = token
            const title = names.length === 1 ? qsTr("Deleted %1").arg(names[0]) : qsTr("Deleted %Ln skins", "", names.length)
            App.toastAction("info", title, "", qsTr("Undo"), "wardrobe.undo:" + token)
        }
        function onPhotoSaved(path) {
            App.toast("success", qsTr("Photo saved"), path)
        }
        function onExported(skin, path) {
            App.toast("success", qsTr("Exported %1").arg(skin.name), path)
        }
        function onSkinsChanged() {
            if (page.selectedId !== "" && !Wardrobe.skinById(page.selectedId))
                page.selectDefault()
        }
        function onLoadingChanged() {
            if (!Wardrobe.loading && page.selectedId === "")
                page.selectDefault()
            page.offerKeptEdit()
        }
        // The open edit was saved, or thrown away below, from outside the page.
        function onEditSaved(skin) {
            if (page.mode !== "edit")
                return
            editor.skin = skin
            page.lookSlim = skin.slim
        }
        function onEditsDiscarded() {
            if (page.mode === "edit")
                page.leaveEditor(true)
        }
    }

    Timer {
        id: problemTimer
        interval: 12000
        onTriggered: page.dismissProblems()
    }

    Connections {
        target: App
        function onToastActionTriggered(actionKey) {
            if (actionKey.indexOf("wardrobe.historyBack:") === 0) {
                page.history.undo(parseInt(actionKey.substring(21)))
            } else if (actionKey.indexOf("wardrobe.showSkin:") === 0) {
                page.tab = "skins"
                page.select(actionKey.substring(18))
                Qt.callLater(shelf.reveal, actionKey.substring(18))
            } else if (actionKey.indexOf("wardrobe.undo:") === 0) {
                Wardrobe.undoRemove(parseInt(actionKey.substring(14)))
            } else if (actionKey.indexOf("wardrobe.keptEdit:") === 0) {
                if (page.mode === "browse")
                    page.edit(Wardrobe.skinById(actionKey.substring(18)))
            } else if (actionKey.indexOf("wardrobe.outfitBack:") === 0) {
                const token = actionKey.substring(20)
                const gone = page.goneOutfits[token]
                if (!gone)
                    return
                delete page.goneOutfits[token]
                if (!Wardrobe.restoreOutfit(gone))
                    App.toast("error", qsTr("The outfit could not be restored"), qsTr("Its skin is no longer in your wardrobe."))
            }
        }
    }

    Connections {
        target: stage.view
        function onPhotoTaken(image, purpose) {
            if (purpose === "copy") {
                if (Wardrobe.copyPhoto(image))
                    App.toast("success", qsTr("Photo copied"), qsTr("Paste it anywhere. The background is see-through."))
                else
                    App.toast("error", qsTr("The photo could not be taken"), "")
            } else {
                Wardrobe.savePhoto(image, page.skin ? page.skin.name : qsTr("My skin"), stage.pose)
            }
        }
    }

    Shortcut {
        enabled: page.visible && page.mode === "browse" && !page.dialogOpen && !search.activeFocus
        sequences: [StandardKey.Paste]
        onActivated: page.paste()
    }
    Shortcut {
        enabled: page.visible && page.mode === "browse" && !page.dialogOpen && (page.wide || page.markedCount > 0)
        sequence: "Escape"
        onActivated: page.markedCount > 0 ? page.clearMarks() : page.wide = false
    }
    Shortcut {
        enabled: page.visible && page.mode === "browse" && !page.dialogOpen && page.tab === "skins" && !search.activeFocus
        sequences: [StandardKey.SelectAll]
        onActivated: {
            const next = {}
            for (const s of page.shownSkins)
                next[s.skinId] = true
            page.marked = next
        }
    }

    // The head follows the pointer while it is on the stage or near it.
    HoverHandler {
        id: gaze
        enabled: page.mode === "browse"
        readonly property bool near: hovered && point.position.x < stage.x + stage.width + 180
        onPointChanged: stage.view.lookTarget = stage.view.mapFromItem(page, point.position)
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.window
    }

    // Browsing: the stage, and beside it what is on it and what else there is
    Item {
        id: browse
        anchors.fill: parent
        visible: page.mode === "browse"

        SkinStage {
            id: stage
            objectName: "wardrobeStage"
            x: page.gutter
            y: page.gutter
            width: page.stageWidth
            height: parent.height - page.gutter * 2
            // On the history tab the stage shows the entry picked there, with the cape it was worn with if the account still has it.
            readonly property var pickCape: page.historyPick && page.historyPick.capeId !== "" ? Wardrobe.capeById(page.historyPick.capeId) : null
            skinFile: page.historyPick ? page.historyPick.file : page.skin ? page.skin.file : Wardrobe.loading ? "" : Wardrobe.current.file
            capeFile: page.historyPick ? (pickCape ? pickCape.file : "") : page.lookCape ? page.lookCape.file : ""
            slim: page.historyPick ? page.historyPick.slim : page.skin ? page.lookSlim : Wardrobe.current.slim
            title: page.historyPick ? page.historyPick.title : page.skin ? page.skin.name : ""
            // Beside the shelf the details say it already.
            worn: page.historyPick ? page.historyPick.wearing : page.wide && (page.worn || (!page.skin && page.wearState === "unsaved"))
            busy: page.wearState === "loading" && !page.skin
            looking: gaze.near && !Theme.reduceMotion
            compact: page.tight
            wide: page.wide
            onWideRequested: on => page.wide = on
            onPhotoRequested: (size, shape, how) => page.takePhoto(size, shape, how)
        }

        Item {
            id: side
            x: page.sideX
            y: page.gutter
            width: page.sideFull
            height: parent.height - y
            opacity: 1 - page.spread
            visible: opacity > 0
            enabled: !page.wide

            SkinDetails {
                id: details
                // The history needs the height, and what it would say is about the shelf, not the history.
                visible: !page.historyTab
                width: parent.width
                compact: page.tight
                skin: page.skin
                slim: page.skin ? page.lookSlim : Wardrobe.current.slim
                capeId: page.skin ? page.lookCapeId : Wardrobe.current.capeId
                wearState: page.wearState
                // The skin is already on the account and only its arms or cape were changed here.
                wearLabel: page.sameSkinWorn ? qsTr("Apply this change") : qsTr("Wear this skin")
                onArmStylePicked: slim => page.pickArms(slim)
                onCapePicked: capeId => page.pickCape(capeId)
                onAllCapesRequested: page.tab = "capes"
                onWearRequested: page.wear()
                onEditRequested: page.edit(page.skin)
                onMenuRequested: (item, x, y) => page.showSkinMenu(page.skin, item, x, y)
                onFavoriteToggled: Wardrobe.setFavorite(page.selectedId, !(page.skin.favorite === true))
                onSaveCurrentRequested: {
                    const saved = Wardrobe.addCurrent()
                    if (saved)
                        page.select(saved.skinId)
                }
                onSignInRequested: Wardrobe.signIn()
            }

            // The shelf's own bar: which list, finding and ordering, adding
            Item {
                id: shelfBar
                y: details.visible ? details.height + (page.tight ? 16 : 32) : 0
                width: parent.width
                // Tabs, filter, both small buttons and Add on one line; the tabs are longer in some languages.
                readonly property real addNeeds: addWidth.implicitWidth + 60
                readonly property bool addWord: page.sideFull >= 360 && tabs.width + 10 + addNeeds <= width
                readonly property bool oneRow: page.sideFull >= 430 && tabs.width + 10 + 110 + 10 + 2 * Theme.controlHeight + 8 + addNeeds <= width
                readonly property bool finding: page.tab === "skins" && Wardrobe.skins.length > 0
                // Four tabs fill a narrow line by themselves; what stands beside them goes under them then.
                readonly property real toolNeeds: page.tab === "capes" ? (Wardrobe.capes.length > 0 ? backSwitch.implicitWidth : 0)
                                                : page.tab === "outfits" ? (Wardrobe.outfits.length > 0 ? addNeeds : 0)
                                                : page.historyTab ? 2 * Theme.controlHeight + 4 : Theme.controlHeight
                readonly property bool toolsBeside: tabs.width + 10 + toolNeeds <= width
                readonly property real under: Theme.controlHeight + 8
                height: oneRow || !finding && toolsBeside ? Theme.controlHeight : Theme.controlHeight * 2 + 8

                Label {
                    id: addWidth
                    visible: false
                    role: "strong"
                    text: page.tab === "outfits" ? newOutfitButton.word : addButton.word
                }
                readonly property var places: {
                    const out = [
                        { value: "skins", label: qsTr("Skins"), count: Wardrobe.skins.length },
                        { value: "capes", label: qsTr("Capes"), count: Wardrobe.capes.length },
                        { value: "outfits", label: qsTr("Outfits"), count: Wardrobe.outfits.length }
                    ]
                    if (page.history !== null)
                        out.push({ value: "history", label: qsTr("History"), count: page.history.count })
                    return out
                }
                // As wide as the tabs are with their counts, which they lose where that is too much.
                Segmented {
                    id: gauge
                    visible: false
                    options: shelfBar.places
                }
                Segmented {
                    id: tabs
                    objectName: "wardrobeTabs"
                    value: page.tab
                    options: {
                        const counted = gauge.implicitWidth <= shelfBar.width
                        return shelfBar.places.map(p => counted ? p : { value: p.value, label: p.label })
                    }
                    onPicked: v => {
                        page.tab = v
                        page.clearMarks()
                        value = Qt.binding(() => page.tab)
                    }
                }

                // Beside Add where the line has room for all of it, else beside the filter below.
                Row {
                    id: finders
                    x: (shelfBar.oneRow || !shelfBar.toolsBeside ? shelfTools.x - 4 : parent.width) - width
                    y: shelfBar.oneRow ? 0 : Theme.controlHeight + 8
                    height: Theme.controlHeight
                    spacing: 4

                    IconButton {
                        objectName: "favoritesOnly"
                        // With no skins there is nothing to narrow down or put in order.
                        visible: page.tab === "skins" && Wardrobe.skins.length > 0
                        iconName: "star"
                        active: page.favoritesOnly
                        tip: page.favoritesOnly ? qsTr("Show every skin") : qsTr("Show favorites only")
                        onClicked: page.favoritesOnly = !page.favoritesOnly
                    }
                    IconButton {
                        id: sortButton
                        objectName: "sortButton"
                        visible: page.tab === "skins" && Wardrobe.skins.length > 0
                        iconName: "arrow-up-down"
                        active: page.sortBy !== "recent"
                        tip: qsTr("Order")
                        onClicked: sortMenu.popup(sortButton, sortButton.width - 220, sortButton.height + 6)

                        Menu {
                            id: sortMenu

                            MenuItem {
                                text: qsTr("Newest first")
                                iconName: page.sortBy === "recent" ? "check" : ""
                                onTriggered: page.sortBy = "recent"
                            }
                            MenuItem {
                                objectName: "sortName"
                                text: qsTr("By name")
                                iconName: page.sortBy === "name" ? "check" : ""
                                onTriggered: page.sortBy = "name"
                            }
                            MenuItem {
                                text: qsTr("Last worn first")
                                iconName: page.sortBy === "worn" ? "check" : ""
                                onTriggered: page.sortBy = "worn"
                            }
                        }
                    }
                }
                Row {
                    id: shelfTools
                    // On a line of their own they begin where the tabs do.
                    x: shelfBar.oneRow || shelfBar.toolsBeside || shelfBar.finding ? parent.width - width : 0
                    y: shelfBar.oneRow || shelfBar.toolsBeside ? 0 : shelfBar.under
                    height: Theme.controlHeight
                    spacing: 4

                    Button {
                        id: addButton
                        objectName: "addSkinButton"
                        visible: page.tab === "skins"
                        iconName: "plus"
                        readonly property string word: qsTr("Add")
                        text: shelfBar.addWord ? word : ""
                        tip: qsTr("Add a skin. You can also drop a PNG anywhere, or paste one.")
                        onClicked: addMenu.popup(addButton, addButton.width - 250, addButton.height + 6)

                        Menu {
                            id: addMenu

                            MenuItem {
                                objectName: "addFromFile"
                                text: qsTr("From a file")
                                iconName: "file-image"
                                onTriggered: Wardrobe.chooseFile("add")
                            }
                            MenuItem {
                                objectName: "addFromPlayer"
                                text: qsTr("From a player name")
                                iconName: "user-search"
                                onTriggered: playerDialog.open()
                            }
                            MenuItem {
                                objectName: "addFromLink"
                                text: qsTr("From a link")
                                iconName: "link"
                                onTriggered: linkDialog.open()
                            }
                            MenuItem {
                                objectName: "addFromClipboard"
                                text: qsTr("Paste from the clipboard")
                                iconName: "clipboard-paste"
                                onTriggered: page.paste()
                            }
                            MenuItem {
                                objectName: "addFromLaunchers"
                                text: qsTr("From another launcher")
                                iconName: "import"
                                onTriggered: {
                                    Wardrobe.scanOtherLaunchers()
                                    importDialog.open()
                                }
                            }
                            MenuSeparator {}
                            MenuItem {
                                text: qsTr("Save the skin I am wearing")
                                iconName: "user-round"
                                enabled: Wardrobe.signedIn && !Wardrobe.loading && String(Wardrobe.current.file) !== ""
                                         && !Wardrobe.skinById(Wardrobe.current.skinId)
                                onTriggered: {
                                    const saved = Wardrobe.addCurrent()
                                    if (saved)
                                        page.select(saved.skinId)
                                }
                            }
                        }
                    }
                    // The same cape as it looks on an elytra. The Layers menu on the stage has it too.
                    Segmented {
                        id: backSwitch
                        objectName: "capeOrElytra"
                        visible: page.tab === "capes" && Wardrobe.capes.length > 0
                        value: stage.showElytra
                        options: [
                            { value: false, label: qsTr("Cape") },
                            { value: true, label: qsTr("Elytra") }
                        ]
                        onPicked: v => {
                            stage.showElytra = v
                            stage.showCape = true
                            value = Qt.binding(() => stage.showElytra)
                        }
                    }
                    IconButton {
                        objectName: "historyLook"
                        visible: page.historyTab && page.history.state === "ready"
                        iconName: "search"
                        tip: qsTr("Look on this PC for skins worn before")
                        onClicked: fillDialog.look()
                    }
                    IconButton {
                        id: historyMoreButton
                        objectName: "historyMoreButton"
                        visible: page.historyTab && page.history.state === "ready" && page.history.count > 0
                        iconName: "ellipsis"
                        tip: qsTr("More")
                        onClicked: historyBarMenu.popup(historyMoreButton, historyMoreButton.width - 240, historyMoreButton.height + 6)

                        Menu {
                            id: historyBarMenu

                            MenuItem {
                                text: qsTr("Look on this PC")
                                iconName: "search"
                                onTriggered: fillDialog.look()
                            }
                            MenuSeparator {}
                            MenuItem {
                                objectName: "historyClear"
                                text: qsTr("Clear the history")
                                iconName: "trash-2"
                                destructive: true
                                onTriggered: clearHistoryDialog.open()
                            }
                        }
                    }
                    Button {
                        id: newOutfitButton
                        objectName: "newOutfitButton"
                        readonly property string word: qsTr("Save this look")
                        // With no outfits the place of the first one has this button in it; once is enough.
                        visible: page.tab === "outfits" && Wardrobe.outfits.length > 0
                        enabled: page.skin !== null || page.wearState === "unsaved"
                        iconName: "bookmark-plus"
                        text: word
                        tip: enabled ? qsTr("Save this skin, arm style and cape as an outfit") : ""
                        onClicked: page.saveLook()
                    }
                }

                SearchField {
                    id: search
                    objectName: "skinSearch"
                    visible: page.tab === "skins" && Wardrobe.skins.length > 0
                    x: shelfBar.oneRow ? tabs.width + 10 : 0
                    y: shelfBar.oneRow ? 0 : Theme.controlHeight + 8
                    width: finders.x - 10 - x
                    placeholderText: qsTr("Filter skins")

                    // Esc empties the filter before it does anything else.
                    Shortcut {
                        enabled: search.activeFocus && search.text.length > 0
                        sequence: "Escape"
                        onActivated: search.text = ""
                    }

                    Keys.onDownPressed: {
                        shelf.list.forceActiveFocus()
                        shelf.moveSelection(0)
                    }
                }

                // Several cards are marked: the bar becomes what can be done with them.
                Rectangle {
                    id: markBar
                    objectName: "markBar"
                    // As wide as the panels above and below it, and over the first row only: on two
                    // rows the filter stays usable under it, and a bar twice as tall said nothing more.
                    y: -4
                    width: parent.width
                    height: Theme.controlHeight + 8
                    visible: page.markedCount > 0 && page.tab === "skins"
                    radius: Theme.radius
                    color: Theme.raised
                    border.width: 1
                    border.color: Theme.accentLine

                    Label {
                        x: 14
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("%Ln skins picked", "", page.pickedIds.length)
                        role: "strong"
                    }
                    Row {
                        anchors.right: parent.right
                        anchors.rightMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4

                        IconButton {
                            iconName: "star"
                            tip: qsTr("Add or remove favorite")
                            enabled: page.pickedIds.length > 0
                            onClicked: page.favoriteMarked()
                        }
                        Button {
                            objectName: "deleteMarked"
                            variant: "danger"
                            size: "sm"
                            iconName: "trash-2"
                            text: qsTr("Delete")
                            tip: qsTr("You can undo this")
                            enabled: page.pickedIds.length > 0
                            onClicked: page.deleteMarked()
                        }
                        IconButton {
                            iconName: "x"
                            tip: qsTr("Stop picking")
                            shortcut: "Esc"
                            onClicked: page.clearMarks()
                        }
                    }
                }
            }

            // Starts a little above its first row: the lists keep that much clear at their
            // top so a card can lift on hover.
            Item {
                id: shelfArea
                y: shelfBar.y + shelfBar.height + 4
                width: parent.width
                height: parent.height - y

                // Files that were refused, said plainly
                Rectangle {
                    id: problemBar
                    objectName: "problemBar"
                    y: 8
                    width: parent.width
                    height: visible ? problemColumn.implicitHeight + 24 : 0
                    visible: page.problems.length > 0 && page.tab === "skins"
                    radius: Theme.radiusLg
                    color: Theme.alpha(Theme.danger, Theme.dark ? 0.1 : 0.07)
                    border.width: 1
                    border.color: Theme.alpha(Theme.danger, 0.4)

                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: page.problems.length > 0 ? qsTr("%1 was not added. %2").arg(page.problems[0].name).arg(page.problems[0].reason) : ""

                    Icon {
                        x: 14
                        y: 13
                        name: "circle-alert"
                        size: 16
                        color: Theme.danger
                    }
                    Column {
                        id: problemColumn
                        x: 40
                        y: 12
                        width: parent.width - 40 - 44
                        spacing: 8

                        Repeater {
                            model: page.problems

                            Column {
                                required property var modelData
                                width: problemColumn.width
                                spacing: 2

                                Label {
                                    width: parent.width
                                    text: qsTr("%1 was not added").arg(parent.modelData.name)
                                    role: "strong"
                                    elide: Text.ElideMiddle
                                }
                                Label {
                                    width: parent.width
                                    text: parent.modelData.reason
                                    role: "small"
                                    color: Theme.textMuted
                                    wrapMode: Text.WordWrap
                                    elide: Text.ElideNone
                                }
                            }
                        }
                    }
                    IconButton {
                        anchors.right: parent.right
                        anchors.rightMargin: 6
                        y: 6
                        extent: 28
                        iconName: "x"
                        iconSize: 14
                        tip: qsTr("Dismiss")
                        onClicked: page.dismissProblems()
                    }
                }

                SkinShelf {
                    id: shelf
                    y: problemBar.visible ? problemBar.y + problemBar.height : 0
                    width: parent.width
                    height: parent.height - y
                    visible: page.tab === "skins" && page.shownSkins.length > 0
                    skins: page.shownSkins
                    selectedId: page.selectedId
                    marked: page.marked
                    menuSkinId: skinMenu.opened && skinMenu.skin ? skinMenu.skin.skinId : ""
                    onPicked: (skin, modifiers) => page.cardClicked(skin, modifiers)
                    onWearRequested: skin => {
                        page.select(skin.skinId)
                        page.wear()
                    }
                    onMenuRequested: (skin, item, x, y) => page.showSkinMenu(skin, item, x, y)
                    onRenameRequested: skin => page.askName("rename", qsTr("Rename skin"), qsTr("Rename"), skin.name, skin)
                    onDeleteRequested: skin => deleteDialog.show(skin)
                    onDeleteMarkedRequested: page.deleteMarked()
                    onFavoriteToggled: skin => Wardrobe.setFavorite(skin.skinId, !(skin.favorite === true))
                }

                // Nothing saved: the stage already shows the one figure there is, so this side is
                // the ways a skin can come in, each one a click.
                Flickable {
                    id: waysIn
                    objectName: "noSkins"
                    y: problemBar.visible ? problemBar.y + problemBar.height + 12 : 8
                    width: parent.width
                    height: parent.height - y - 12
                    visible: page.tab === "skins" && Wardrobe.skins.length === 0 && !Wardrobe.loading
                    clip: true
                    contentHeight: waysColumn.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    interactive: contentHeight > height

                    readonly property var ways: [
                        { key: "file", title: qsTr("From a file"), detail: qsTr("Pick a PNG, or drop one on this page"), hint: "" },
                        { key: "player", title: qsTr("From a player"), detail: qsTr("Any Java player's skin, by name"), hint: "" },
                        { key: "paste", title: qsTr("Paste"), detail: qsTr("A picture, a link or a name"), hint: "" },
                        { key: "launchers", title: qsTr("From another launcher"), detail: qsTr("Skins saved by other launchers"), hint: "" }
                    ]

                    function take(key) {
                        if (key === "file")
                            Wardrobe.chooseFile("add")
                        else if (key === "player")
                            playerDialog.open()
                        else if (key === "paste")
                            page.paste()
                        else if (key === "launchers") {
                            Wardrobe.scanOtherLaunchers()
                            importDialog.open()
                        }
                    }

                    // A plain list of the ways in, one line each, under the one fact that matters:
                    // there is nothing saved yet. No pictures per row; the stage beside it is the picture.
                    Column {
                        id: waysColumn
                        width: parent.width
                        spacing: 0

                        Label {
                            width: parent.width
                            text: qsTr("No skins in the wardrobe")
                            role: "title"
                        }
                        Label {
                            width: parent.width
                            topPadding: 4
                            bottomPadding: 14
                            text: qsTr("A saved skin keeps its arm style and cape.")
                            role: "small"
                            color: Theme.textMuted
                            wrapMode: Text.WordWrap
                            elide: Text.ElideNone
                        }

                        WayList {
                            width: parent.width
                            ways: waysIn.ways
                            onPicked: key => waysIn.take(key)
                        }
                    }
                }

                EmptyState {
                    width: parent.width
                    height: parent.height - 28
                    visible: page.tab === "skins" && Wardrobe.skins.length > 0 && page.shownSkins.length === 0
                    quiet: true
                    iconName: search.text.trim().length > 0 ? "search-x" : "star"
                    title: search.text.trim().length > 0 ? qsTr("No skin is called \"%1\"").arg(search.text.trim()) : qsTr("No favorites yet")
                    detail: search.text.trim().length > 0 ? qsTr("The filter looks at skin names only.") : qsTr("Press the star on a skin to keep it here.")

                    Button {
                        iconName: "x"
                        text: search.text.trim().length > 0 ? qsTr("Clear the filter") : qsTr("Show every skin")
                        onClicked: {
                            search.clear()
                            page.favoritesOnly = false
                        }
                    }
                }

                CapeShelf {
                    id: capeShelf
                    anchors.fill: parent
                    visible: page.tab === "capes"
                    capes: visible || seen ? Wardrobe.capes : []
                    // Its pictures are only drawn once somebody has been here.
                    property bool seen: false
                    onVisibleChanged: if (visible) seen = true
                    capeId: details.capeId
                    skinFile: page.skin ? page.skin.file : Wardrobe.current.file
                    slim: details.slim
                    onPicked: capeId => page.pickCape(capeId)
                    onSignInRequested: Wardrobe.signIn()
                }

                OutfitShelf {
                    id: outfitShelf
                    anchors.fill: parent
                    visible: page.tab === "outfits" && Wardrobe.outfits.length > 0
                    outfits: Wardrobe.outfits
                    applyingId: page.applyingOutfitId
                    menuOutfitId: outfitMenu.opened && outfitMenu.outfit ? outfitMenu.outfit.outfitId : ""
                    skinId: page.selectedId
                    slim: page.lookSlim
                    capeId: page.lookCapeId
                    onPicked: outfit => page.showOutfit(outfit)
                    onWearRequested: outfit => page.wearOutfit(outfit)
                    onMenuRequested: (outfit, item, x, y) => {
                        outfitMenu.outfit = outfit
                        outfitMenu.popup(item, x, y)
                    }
                }

                // Where the first outfit will stand, holding the look on the stage.
                OutfitSlot {
                    objectName: "noOutfits"
                    width: parent.width
                    height: parent.height - 28
                    visible: page.tab === "outfits" && Wardrobe.outfits.length === 0
                    skin: page.skin
                    slim: page.lookSlim
                    capeFile: page.lookCape ? page.lookCape.file : ""
                    capeName: page.lookCape ? page.lookCape.name : ""
                    canTie: Wardrobe.canTieOutfits !== false
                    onSaveRequested: page.saveLook()
                }

                Loader {
                    id: historyLoader
                    anchors.fill: parent
                    // Made the first time the tab is opened, so the page costs nothing more until then.
                    active: page.history !== null && page.historyOpened
                    visible: page.historyTab
                    sourceComponent: SkinHistoryList {
                        selectedKey: page.historyKey
                        menuKey: historyMenu.opened ? historyMenu.key : ""
                        onPicked: key => page.historyKey = key
                        onWearRequested: key => page.wearFromHistory(key)
                        onEditRequested: key => page.editFromHistory(key)
                        onKeepRequested: key => page.keepFromHistory(key)
                        onRemoveRequested: key => page.history.remove(key)
                        onMenuRequested: (key, item, x, y) => {
                            page.historyKey = key
                            historyMenu.key = key
                            historyMenu.popup(item, x, y)
                        }
                        onFillRequested: fillDialog.look()
                    }
                }
            }
        }
    }

    // Editing takes over the whole page
    SkinEditor {
        id: editor
        objectName: "skinEditor"
        anchors.fill: parent
        visible: page.mode === "edit"
        blocked: page.dialogOpen
        onCloseRequested: page.leaveEditor(false)
        onSaveRequested: page.saveEdits()
        onSaveAsRequested: page.askName("saveAs", qsTr("Save as a new skin"), qsTr("Save"), qsTr("%1 edited").arg(editor.skin ? editor.skin.name : ""), editor.skin)
        onReplaceRequested: Wardrobe.chooseFile("replace")
        onExportRequested: Wardrobe.exportEdited(editor.document, editor.skin ? editor.skin.name : qsTr("Skin"))
    }

    // Menus and dialogs
    Menu {
        id: skinMenu

        property var skin: null
        readonly property bool isWorn: skin !== null && Wardrobe.current.skinId === skin.skinId

        MenuItem {
            text: qsTr("Wear")
            iconName: "shirt"
            enabled: Wardrobe.signedIn && !Wardrobe.applying && !Wardrobe.loading
            onTriggered: {
                page.select(skinMenu.skin.skinId)
                page.wear()
            }
        }
        MenuItem {
            objectName: "skinMenuEdit"
            text: qsTr("Edit")
            iconName: "pencil"
            onTriggered: page.edit(skinMenu.skin)
        }
        // The star on a card shows under the pointer; from the keyboard or a controller it is here.
        MenuItem {
            objectName: "skinMenuFavorite"
            text: skinMenu.skin && skinMenu.skin.favorite === true ? qsTr("Remove from favorites") : qsTr("Add to favorites")
            iconName: "star"
            onTriggered: Wardrobe.setFavorite(skinMenu.skin.skinId, !(skinMenu.skin.favorite === true))
        }
        // What Ctrl and a click start: several skins picked for one action. Enter then picks or drops the others.
        MenuItem {
            objectName: "skinMenuMark"
            visible: page.markedCount === 0
            height: visible ? implicitHeight : 0
            enabled: visible
            text: qsTr("Pick several")
            iconName: "check-square"
            onTriggered: page.cardClicked(skinMenu.skin, Qt.ControlModifier)
        }
        MenuSeparator {}
        MenuItem {
            objectName: "skinMenuRename"
            text: qsTr("Rename")
            iconName: "pen-line"
            onTriggered: page.askName("rename", qsTr("Rename skin"), qsTr("Rename"), skinMenu.skin.name, skinMenu.skin)
        }
        MenuItem {
            objectName: "skinMenuDuplicate"
            text: qsTr("Duplicate")
            iconName: "copy"
            onTriggered: Wardrobe.duplicate(skinMenu.skin.skinId)
        }
        MenuItem {
            text: qsTr("Save as an outfit")
            iconName: "bookmark-plus"
            onTriggered: page.askName("outfit", qsTr("Name this outfit"), qsTr("Save outfit"), skinMenu.skin.name, skinMenu.skin)
        }
        MenuItem {
            objectName: "skinMenuExport"
            text: qsTr("Export PNG")
            iconName: "download"
            onTriggered: Wardrobe.exportSkin(skinMenu.skin.skinId)
        }
        MenuSeparator {}
        MenuItem {
            objectName: "skinMenuDelete"
            text: qsTr("Delete")
            iconName: "trash-2"
            destructive: true
            onTriggered: deleteDialog.show(skinMenu.skin)
        }
    }

    // A card's menu button goes away with the card's lift, so the menu opened from it from the keyboard
    // can come back to nothing: then the keyboard goes back to the grid.
    Connections {
        target: skinMenu
        function onClosed() {
            const win = page.Window.window
            const item = win ? win.activeFocusItem : null
            if (shelf.visible && shelf.keyNav && (item === null || item === win.contentItem))
                shelf.list.forceActiveFocus()
        }
    }

    Menu {
        id: outfitMenu

        property var outfit: null

        MenuItem {
            text: qsTr("Wear")
            iconName: "shirt"
            enabled: Wardrobe.signedIn && !Wardrobe.applying && !Wardrobe.loading
            onTriggered: page.wearOutfit(outfitMenu.outfit)
        }
        MenuItem {
            objectName: "outfitMenuLaunch"
            visible: Wardrobe.canTieOutfits !== false
            text: qsTr("Wear when an instance launches")
            iconName: "play"
            onTriggered: launchDialog.show(outfitMenu.outfit)
        }
        MenuItem {
            text: qsTr("Rename")
            iconName: "pen-line"
            onTriggered: page.askName("renameOutfit", qsTr("Rename outfit"), qsTr("Rename"), outfitMenu.outfit.name, outfitMenu.outfit)
        }
        MenuSeparator {}
        MenuItem {
            objectName: "outfitMenuDelete"
            text: qsTr("Delete")
            iconName: "trash-2"
            destructive: true
            onTriggered: {
                const gone = outfitMenu.outfit
                page.lastOutfit++
                page.goneOutfits[page.lastOutfit] = gone
                Wardrobe.removeOutfit(gone.outfitId)
                App.toastAction("info", qsTr("Deleted the outfit %1").arg(gone.name), qsTr("Its skin is still in your wardrobe."), qsTr("Undo"), "wardrobe.outfitBack:" + page.lastOutfit)
            }
        }
    }

    NameDialog {
        id: nameDialog

        property string purpose: ""
        property var subject: null

        onSubmitted: name => {
            if (purpose === "rename") {
                const was = subject.skinId
                const onStage = page.selectedId === was
                const renamed = Wardrobe.rename(was, name)
                // The list changed under the stage while renaming, so what was on it has to be put back.
                if (renamed && onStage)
                    page.select(renamed.skinId)
            } else if (purpose === "renameOutfit") {
                Wardrobe.renameOutfit(subject.outfitId, name)
            } else if (purpose === "outfit") {
                const own = subject.skinId === page.selectedId
                Wardrobe.saveOutfit(name, subject.skinId, own ? page.lookSlim : subject.slim, own ? page.lookCapeId : subject.capeId)
                page.tab = "outfits"
            } else if (purpose === "saveAs") {
                const made = Wardrobe.saveAsNew(editor.document, name)
                if (!made) {
                    App.toast("error", qsTr("%1 was not saved").arg(name), editor.document.error)
                    return
                }
                page.leaveEditor(true)
            }
        }
    }

    Dialog {
        id: deleteDialog

        property var skin: null
        readonly property int outfitCount: skin ? Wardrobe.outfits.filter(o => o.skinId === skin.skinId).length : 0
        readonly property bool isWorn: skin !== null && Wardrobe.current.skinId === skin.skinId && Wardrobe.accountSkinStays === true

        function show(target) {
            if (!target)
                return
            skin = target
            open()
        }

        title: skin ? qsTr("Delete %1?").arg(skin.name) : ""
        subtitle: {
            const lines = []
            if (isWorn)
                return qsTr("This skin is on your account right now. Wear another skin first, then delete this one.")
            if (skin && Wardrobe.current.skinId === skin.skinId)
                lines.push(qsTr("Your account keeps wearing it until you wear something else."))
            if (outfitCount > 0)
                lines.push(qsTr("%Ln outfits use this skin and are deleted with it.", "", outfitCount))
            lines.push(qsTr("The skin file is removed from this PC. You can undo it right after."))
            return lines.join(" ")
        }

        actions: [
            Button {
                text: qsTr("Cancel")
                onClicked: deleteDialog.close()
            },
            Button {
                objectName: "deleteConfirm"
                variant: "danger"
                enabled: !deleteDialog.isWorn
                text: qsTr("Delete")
                onClicked: {
                    Wardrobe.removeMany([deleteDialog.skin.skinId])
                    deleteDialog.close()
                }
            }
        ]
    }

    Dialog {
        id: unsavedDialog
        objectName: "unsavedDialog"

        title: editor.skin ? qsTr("Save your changes to %1?").arg(editor.skin.name) : ""
        subtitle: qsTr("You have unsaved changes to this skin. They're lost if you leave now.")

        actions: [
            Button {
                objectName: "unsavedDiscard"
                variant: "ghost"
                text: qsTr("Discard")
                onClicked: {
                    unsavedDialog.close()
                    page.leaveEditor(true)
                }
            },
            Button {
                text: qsTr("Keep editing")
                onClicked: unsavedDialog.close()
            },
            Button {
                objectName: "unsavedSave"
                variant: "primary"
                text: qsTr("Save")
                onClicked: {
                    unsavedDialog.close()
                    if (page.saveEdits())
                        page.leaveEditor(true)
                }
            }
        ]
    }

    Menu {
        id: historyMenu
        objectName: "historyMenu"

        property string key: ""
        readonly property var entry: key !== "" && page.history ? page.history.entry(key) : null

        MenuItem {
            objectName: "historyMenuWear"
            text: qsTr("Wear")
            iconName: "shirt"
            enabled: historyMenu.entry !== null && !historyMenu.entry.wearing && Wardrobe.signedIn && !Wardrobe.applying && !Wardrobe.loading
            onTriggered: page.wearFromHistory(historyMenu.key)
        }
        MenuItem {
            objectName: "historyMenuKeep"
            text: historyMenu.entry && historyMenu.entry.shelfSkinId !== "" ? qsTr("Show in my skins") : qsTr("Save to my skins")
            iconName: historyMenu.entry && historyMenu.entry.shelfSkinId !== "" ? "arrow-right" : "bookmark-plus"
            onTriggered: {
                const entry = historyMenu.entry
                if (entry && entry.shelfSkinId !== "")
                    App.toastActionTriggered("wardrobe.showSkin:" + entry.shelfSkinId)
                else
                    page.keepFromHistory(historyMenu.key)
            }
        }
        MenuItem {
            objectName: "historyMenuEdit"
            text: qsTr("Open in the editor")
            iconName: "pencil"
            onTriggered: page.editFromHistory(historyMenu.key)
        }
        MenuSeparator {}
        MenuItem {
            objectName: "historyMenuRemove"
            text: qsTr("Remove from the history")
            iconName: "trash-2"
            destructive: true
            onTriggered: page.history.remove(historyMenu.key)
        }
    }

    HistoryFillDialog {
        id: fillDialog
    }

    Dialog {
        id: clearHistoryDialog
        objectName: "clearHistoryDialog"

        title: qsTr("Clear the skin history?")
        subtitle: page.history ? qsTr("%Ln skins and their pictures are deleted from this PC. Saved skins and your account do not change. You can undo it right after.", "", page.history.count) : ""

        actions: [
            Button {
                text: qsTr("Cancel")
                onClicked: clearHistoryDialog.close()
            },
            Button {
                objectName: "clearHistoryConfirm"
                variant: "danger"
                text: qsTr("Clear")
                onClicked: {
                    clearHistoryDialog.close()
                    page.history.clearAll()
                }
            }
        ]
    }

    AddPlayerDialog {
        id: playerDialog
    }

    AddLinkDialog {
        id: linkDialog
    }

    OutfitLaunchDialog {
        id: launchDialog
    }

    LauncherSkinsDialog {
        id: importDialog
    }

    // Dropping PNG files anywhere on the page adds them.
    DropArea {
        id: drop
        anchors.fill: parent
        enabled: page.mode === "browse"
        keys: ["text/uri-list", "text/plain"]
        onDropped: event => {
            if (event.hasUrls) {
                for (const url of event.urls)
                    page.addFile(url)
            } else if (event.hasText) {
                // A player name or a link dragged in as text.
                const got = Wardrobe.addFromText(event.text)
                if (got.indexOf("name:") === 0)
                    playerDialog.lookFor(got.substring(5))
            }
            event.accept(Qt.CopyAction)
        }
    }

    Rectangle {
        objectName: "dropTarget"
        anchors.fill: parent
        anchors.margins: 12
        radius: Theme.radiusXl
        color: Theme.alpha(Theme.window, 0.9)
        border.width: 2
        border.color: Theme.accent
        opacity: (drop.containsDrag || page.dropPreview) && page.mode === "browse" ? 1 : 0
        visible: opacity > 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.fast }
        }

        Column {
            anchors.centerIn: parent
            spacing: 10

            Icon {
                anchors.horizontalCenter: parent.horizontalCenter
                name: "image-up"
                size: 34
                color: Theme.accentText
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Drop to add to your wardrobe")
                role: "heading"
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Skin PNG files, a link to one, or a player name")
                color: Theme.textMuted
            }
        }
    }
}
