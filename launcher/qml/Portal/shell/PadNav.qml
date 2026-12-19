import QtQuick
import Portal

// What a controller does in the launcher. The pad or the left stick moves the keyboard focus
// to the nearest thing in that direction; A presses it, B goes back or closes, X opens what it
// offers in a menu, Y searches the page, Start opens the command palette, View hops between
// the page, the sidebar and the top bar. LB and RB move between a page's tabs, LT and RT go a
// screen up or down, and the right stick scrolls. A text field opens the on-screen keyboard.
//
// Everything the controller can reach is what Tab can reach (Main.focusables): what is
// visible, enabled and says activeFocusOnTab. A page takes part of the controller for itself
// with padScroll(x, y) or padShoulder(step) on any item above the focused one (see Pad.qml).
QtObject {
    id: nav

    required property Item shell
    // The controller backend, when this build has one; scripted runs drive the same functions.
    property var pad: null
    property var keyboard: null

    readonly property var window: shell.Window.window

    function focused() {
        return window ? window.activeFocusItem : null
    }

    function within(item, outer) {
        for (let p = item; p; p = p.parent) {
            if (p === outer)
                return true
        }
        return false
    }

    // The item on the page the controller left for the sidebar or the top bar.
    property Item left: null

    function onScreen(item) {
        const r = rectOf(item)
        const flick = flickOf(item)
        const view = flick ? rectOf(flick) : { x: 0, y: 0, w: shell.width, h: shell.height }
        return r.y + r.h > view.y && r.y < view.y + view.h && r.x + r.w > view.x && r.x < view.x + view.w
    }

    function rectOf(item) {
        const at = item.mapToItem(null, 0, 0)
        return { x: at.x, y: at.y, w: item.width * item.scale, h: item.height * item.scale }
    }

    // What moves its own value or its own row with the arrow keys. Anything else gets the arrows
    // as moves between controls, even if it would take the key and do nothing with it.
    function usesArrows(item) {
        if (item.padArrows !== undefined)
            return item.padArrows === true
        if (item.stepSize !== undefined && item.value !== undefined && item.from !== undefined)
            return true
        return item.currentIndex !== undefined && item.count !== undefined && item.highlightFollowsCurrentItem !== undefined
    }

    // What hears the arrow first: the focused control when it moves its own value or row, else
    // the nearest thing it sits in that says padArrows (a list that moves between its rows itself
    // and lets go at its ends). Nothing else: the controller then moves to what is nearest.
    function arrowTaker(from, dir) {
        if (isText(from))
            return dir === "up" || dir === "down" ? from : null
        if (usesArrows(from))
            return from
        for (let p = from.parent; p && p !== shell; p = p.parent) {
            if (p.padArrows === true)
                return p
        }
        return null
    }

    function isText(item) {
        return item !== null && item.cursorPosition !== undefined && item.selectByMouse !== undefined && item.readOnly !== true
    }

    // ---- where the controller may go ----

    // Open popups (dialogs, menus, the palette) sit in the window's overlay, beside the shell.
    // The one that has the keyboard is where the controller stays until it closes. A popup that
    // never takes the keyboard (a toast sliding in) is passed by: it is pressed with the mouse.
    function topPopup() {
        const root = window ? window.contentItem : null
        if (!root)
            return null
        const now = focused()
        let found = null
        const layers = root.children
        for (let i = 0; i < layers.length; i++) {
            const layer = layers[i]
            if (within(shell, layer) || !layer.visible)
                continue
            const kids = layer.children
            for (let k = 0; k < kids.length; k++) {
                const popup = kids[k]
                if (popup !== keyboard && popup.visible && popup.opacity > 0.01 && within(now, popup))
                    found = popup
            }
        }
        return found
    }

    // What the controller may move between right now: the open popup's controls, else what
    // covers the whole window (setup on a first start), else the page, the sidebar and the top bar.
    // start is where the controller comes in when nothing it can reach has the keyboard: the
    // first thing in reading order, and on a page the page's own first, not the top bar.
    // What Tab reaches, less what the controller steps over: an item with padSkip (a web
    // page the right stick scrolls, which would keep the pad's arrows for itself).
    function skipped(item) {
        // The browser's own drawing item takes the keyboard, inside the view that is marked.
        for (let p = item, depth = 0; p && depth < 4; p = p.parent, depth++) {
            if (p.padSkip === true)
                return true
        }
        return false
    }

    function stops(root) {
        return shell.focusables(root, []).filter(i => !skipped(i))
    }

    function candidates() {
        const popup = topPopup()
        if (popup) {
            const items = stops(popup)
            return { root: popup, items: items, start: shell.inReading(items, popup)[0] || null }
        }
        const cover = shell.padCover()
        if (cover) {
            const items = stops(cover)
            return { root: cover, items: items, start: shell.inReading(items, cover)[0] || null }
        }
        const order = shell.pageOrder().filter(i => !skipped(i))
        const sideways = stops(shell.sidebarItem)
        // A page can name where the controller starts on it (padStart, an objectName).
        const here = shell.currentPage()
        const named = here && here.padStart ? order.find(i => i.objectName === here.padStart) : null
        const cards = shell.socialItem ? stops(shell.socialItem) : []
        return { root: shell, items: order.concat(sideways, stops(shell.topBarItem), cards), start: named || order[0] || sideways[0] || null }
    }

    // ---- moving ----

    function flickOf(item) {
        for (let p = item ? item.parent : null; p; p = p.parent) {
            if (p.contentY !== undefined && p.contentItem !== undefined && p.originY !== undefined && p.height > 0
                && (p.contentHeight > p.height + 1 || p.contentWidth > p.width + 1))
                return p
        }
        return null
    }

    // The way it points, from a to b: how far along, how far off to the side, or null when b is not that way.
    // loose: into another part of the window (the sidebar), where nothing need be level.
    function measure(a, b, dir, loose) {
        const ax = a.x + a.w / 2, ay = a.y + a.h / 2, bx = b.x + b.w / 2, by = b.y + b.h / 2
        let along, side, overlap
        if (dir === "down" || dir === "up") {
            if (dir === "down" ? by <= ay + 1 : by >= ay - 1)
                return null
            along = dir === "down" ? b.y - (a.y + a.h) : a.y - (b.y + b.h)
            overlap = Math.min(a.x + a.w, b.x + b.w) - Math.max(a.x, b.x)
            side = overlap > 0 ? 0 : Math.max(b.x - (a.x + a.w), a.x - (b.x + b.w))
            return { along: Math.max(0, along), side: side, center: Math.abs(bx - ax) }
        }
        if (dir === "right" ? bx <= ax + 1 : bx >= ax - 1)
            return null
        along = dir === "right" ? b.x - (a.x + a.w) : a.x - (b.x + b.w)
        overlap = Math.min(a.y + a.h, b.y + b.h) - Math.max(a.y, b.y)
        side = overlap > 0 ? 0 : Math.max(b.y - (a.y + a.h), a.y - (b.y + b.h))
        // Sideways means about level: not a jump to the far top or bottom of the window.
        if (!loose && side > Math.max(120, 2 * a.h))
            return null
        return { along: Math.max(0, along), side: side, center: Math.abs(by - ay) }
    }

    // The sidebar is reached by going left and the top bar by going up: going down the page
    // never drops into the sidebar beside it, and going along the top bar never into the page.
    function crosses(from, to, dir) {
        const a = shell.regionOf(from)
        const b = shell.regionOf(to)
        if (a === b || a === "" || b === "")
            return false
        const vertical = dir === "up" || dir === "down"
        if (vertical)
            return a === "sidebar" || b === "sidebar"
        return (a === "page" && b === "bar") || (a === "bar" && b === "page")
    }

    function nearest(from, a, dir, items) {
        let best = null
        let bestScore = Infinity
        // The card or row the focused button is part of, if that can be focused itself.
        const here = shell.regionOf(from)
        let holder = null
        for (const c of items) {
            if (c !== from && within(from, c) && (!holder || within(c, holder)))
                holder = c
        }
        for (let i = 0; i < items.length; i++) {
            const c = items[i]
            if (c === from || crosses(from, c, dir))
                continue
            // Out of a button to the card it is on: only sideways, and only past the buttons
            // beside it in the card. Up and down go on to the next card.
            if (within(from, c)) {
                if (c !== holder || dir === "up" || dir === "down")
                    continue
                const r = rectOf(c)
                const room = dir === "left" ? a.x - r.x : (r.x + r.w) - (a.x + a.w)
                if (room <= 0)
                    continue
                const score = room * 0.5 + 24
                if (score < bestScore) {
                    bestScore = score
                    best = c
                }
                continue
            }
            const m = measure(a, rectOf(c), dir, shell.regionOf(c) !== here)
            if (!m)
                continue
            // In line with where it starts counts for much more than close by: a row of cards
            // goes on along the row, a column down the column.
            const score = m.along + m.side * 4 + m.center * 0.05 + (m.side > 0 ? 40 : 0)
            if (score < bestScore) {
                bestScore = score
                best = c
            }
        }
        return best
    }

    function move(dir) {
        if (keyboard && keyboard.showing) {
            keyboard.move(dir)
            return
        }
        Pace.touch()
        const from = focused()
        const keys = { up: Qt.Key_Up, down: Qt.Key_Down, left: Qt.Key_Left, right: Qt.Key_Right }
        // A slider, a segmented control or a list with the keyboard uses the arrows itself; a
        // field only up and down (a list it filters), since left and right would move its caret.
        const taker = from && pad ? arrowTaker(from, dir) : null
        if (taker && pad.sendKey(taker, keys[dir], 0, false))
            return
        const pool = candidates()
        const inPool = from && pool.items.some(i => i === from || within(from, i))
        if (!from || !inPool || !within(from, pool.root)) {
            // Nothing the controller can see has the keyboard yet: start at the top of what it may reach.
            land(pool.start)
            return
        }
        // A list that let go of the arrow: from the row it is on, not from the whole list.
        const row = from.currentItem !== undefined && from.currentItem && from.currentItem.visible ? from.currentItem : null
        let a = rectOf(row || from)
        // Scrolled out of sight with the right stick: start from the edge of what shows.
        const flick = flickOf(from)
        if (flick) {
            const view = rectOf(flick)
            if (a.y + a.h < view.y || a.y > view.y + view.h)
                a = { x: a.x, y: dir === "up" ? view.y + view.h : view.y - 1, w: a.w, h: 1 }
        }
        let next = nearest(from, a, dir, pool.items)
        if (next && pool.root === shell) {
            const was = shell.regionOf(from)
            const now = shell.regionOf(next)
            if (was === "page" && now !== "page")
                left = from
            // Into the sidebar: the page that is open, whatever is level with where it came from.
            if (now === "sidebar" && was !== "sidebar") {
                const current = pool.items.find(i => i.objectName === "nav-" + shell.sidebarItem.current)
                if (current)
                    next = current
            }
            // Back into the page: where it was before it left, while that is still on show.
            if (now === "page" && was !== "page" && left && pool.items.indexOf(left) >= 0 && onScreen(left))
                next = left
        }
        if (next) {
            land(next)
            return
        }
        // Nothing that way: let what scrolls show more of itself, in case more is on its way in.
        if (flick)
            nudge(flick, dir, 0.6)
    }

    function land(item) {
        if (!item)
            return
        shell.stepping = true
        item.forceActiveFocus(Qt.TabFocusReason)
        shell.stepping = false
        shell.freshFocus = false
        reveal(item)
    }

    // Brings the item into view in every scrolling view it sits in, across as well as down. The
    // outermost view of each way glides; one inside it is set at once, so the glide of the outer
    // one cannot stop it half way.
    function reveal(item) {
        const views = []
        for (let p = item.parent; p; p = p.parent) {
            if (p.contentY !== undefined && p.contentItem !== undefined && p.originY !== undefined && p.height > 0)
                views.push(p)
        }
        const downs = views.filter(v => v.contentHeight > v.height + 1)
        const alongs = views.filter(v => v.contentWidth > v.width + 1)
        // Innermost first, each measured after the one inside it has moved.
        for (const p of views) {
            const at = item.mapToItem(p.contentItem, 0, 0)
            if (downs.indexOf(p) >= 0) {
                const top = at.y
                const bottom = top + item.height
                if (top < p.contentY + p.height * 0.12 || bottom > p.contentY + p.height - 24) {
                    const lowest = p.originY - p.topMargin
                    const highest = Math.max(lowest, p.originY + p.contentHeight - p.height + p.bottomMargin)
                    const to = Math.max(lowest, Math.min(highest, top - p.height * 0.35))
                    if (p === downs[downs.length - 1])
                        glide(p, "contentY", to)
                    else
                        p.contentY = to
                }
            }
            if (alongs.indexOf(p) >= 0) {
                const left = at.x
                const right = left + item.width
                if (left < p.contentX + 16 || right > p.contentX + p.width - 16) {
                    const lowest = p.originX - (p.leftMargin || 0)
                    const highest = Math.max(lowest, p.originX + p.contentWidth - p.width + (p.rightMargin || 0))
                    const to = Math.max(lowest, Math.min(highest, left - (p.width - item.width) / 2))
                    if (p === alongs[alongs.length - 1])
                        glide(p, "contentX", to)
                    else
                        p.contentX = to
                }
            }
        }
    }

    // A jump the app makes glides over `glide`, emphasized (Theme's Scrolling rule). One for
    // each way, so a shelf that slides along while the page moves down does both.
    property NumberAnimation glideDown: NumberAnimation {
        property: "contentY"
        duration: Theme.glide
        easing.type: Easing.BezierSpline
        easing.bezierCurve: Theme.emphasized
    }
    property NumberAnimation glideAlong: NumberAnimation {
        property: "contentX"
        duration: Theme.glide
        easing.type: Easing.BezierSpline
        easing.bezierCurve: Theme.emphasized
    }
    function glide(target, property, to) {
        const anim = property === "contentX" ? glideAlong : glideDown
        if (anim.running && anim.target === target && Math.abs(anim.to - to) < 1)
            return
        anim.stop()
        if (Theme.reduceMotion || Math.abs(target[property] - to) < 1) {
            target[property] = to
            return
        }
        anim.target = target
        anim.to = to
        anim.start()
    }
    function stopGliding() {
        glideDown.stop()
        glideAlong.stop()
    }

    function nudge(flick, dir, part) {
        const down = dir === "down" || dir === "right"
        const across = dir === "left" || dir === "right"
        if (across ? flick.contentWidth <= flick.width + 1 : flick.contentHeight <= flick.height + 1)
            return false
        const prop = across ? "contentX" : "contentY"
        const size = across ? flick.width : flick.height
        const lowest = across ? flick.originX - (flick.leftMargin || 0) : flick.originY - flick.topMargin
        const highest = Math.max(lowest, across ? flick.originX + flick.contentWidth - flick.width + (flick.rightMargin || 0)
                                                : flick.originY + flick.contentHeight - flick.height + flick.bottomMargin)
        const to = Math.max(lowest, Math.min(highest, flick[prop] + (down ? 1 : -1) * size * part))
        if (Math.abs(to - flick[prop]) < 1)
            return false
        glide(flick, prop, to)
        return true
    }

    // ---- buttons ----

    function button(name) {
        Pace.touch()
        if (keyboard && keyboard.showing && keyboard.button(name))
            return
        const from = focused()
        const was = pageKey()
        switch (name) {
        case "a": activate(from); break
        case "b": goBack(from); break
        case "x": offer(from); break
        case "y": search(); break
        case "start": if (!walledIn()) shell.summonPalette(); break
        case "back": if (!walledIn()) shell.hop(true); break
        case "lb": shoulder(from, -1); break
        case "rb": shoulder(from, 1); break
        case "lt": page(from, -1); break
        case "rt": page(from, 1); break
        }
        // A press that opens another page (a card, a link, back), now or once its press has
        // played: the controller goes in with it.
        if (name === "a" || name === "b" || name === "x")
            arrive.watch(was, pageStart, 2500)
    }

    // The keyboard is on something the controller can reach from here: inside what it may move
    // in (the open popup, setup, else the window), on or in something Tab stops at. Cheap: it
    // is asked every few frames while a page arrives.
    function reachable(item) {
        if (!item || !shown(item))
            return false
        const root = topPopup() || shell.padCover() || shell
        for (let p = item; p && p !== root; p = p.parent) {
            if (p.activeFocusOnTab === true)
                return true
        }
        return false
    }

    function activate(item) {
        if (!item || !within(item, shell.Window.window ? shell.Window.window.contentItem : null)) {
            move("down")
            return
        }
        if (isText(item)) {
            if (item.padPicks === true && pad)
                pad.sendKey(item, Qt.Key_Return, 0, false)
            else
                shell.openKeyboard(item)
            return
        }
        if (!pad)
            return
        // Its own Enter first (rows and cards say what Enter does), then what a screen reader
        // would press, then its own Space (a plain button), and Enter as the window hears it
        // last (a list that opens its current row).
        if (pad.sendKey(item, Qt.Key_Return, 0, false))
            return
        if (pad.press(item))
            return
        if (pad.sendKey(item, Qt.Key_Space, 0, false))
            return
        pad.sendKey(item, Qt.Key_Return, 0, true)
    }

    function goBack(item) {
        // Asked before the key: the dialog it closes is gone after it.
        const walled = walledIn()
        // Escape the way a key would: a popup or a sheet closes, a field lets go.
        if (pad && item && pad.sendKey(item, Qt.Key_Escape, 0, true))
            return
        if (!walled && shell.trailIndex > 0)
            shell.back()
    }

    function offer(item) {
        if (isText(item)) {
            shell.openKeyboard(item)
            return
        }
        if (!item || !pad)
            return
        if (pad.sendKey(item, Qt.Key_Menu, 0, false) || pad.sendKey(item, Qt.Key_Menu, 0, true))
            return
        pad.contextClick(item)
    }

    // A dialog or setup is open: the palette and the page behind it wait.
    function walledIn() {
        return topPopup() !== null || shell.padCover() !== null
    }

    function search() {
        if (walledIn()) {
            const field = focused()
            if (isText(field))
                shell.openKeyboard(field)
            return
        }
        const here = shell.currentPage()
        // A page, or the tab of one, that has nothing to search says so; then it is the palette.
        if (here && here.focusSearch && here.focusSearch() !== false) {
            const field = focused()
            if (isText(field))
                shell.openKeyboard(field)
            return
        }
        shell.summonPalette()
    }

    // The nearest thing above the focused item that wants this part of the controller.
    function claimant(item, name) {
        for (let p = item; p; p = p.parent) {
            if (typeof p[name] === "function")
                return p
        }
        return null
    }

    function tabsIn(root) {
        // Tabs on screen, the one nearest the top first.
        const out = []
        const walk = node => {
            if (!node || !node.visible || node.opacity < 0.01)
                return
            if (typeof node.step === "function" && node.tabs !== undefined && node.currentIndex !== undefined && node.width > 0)
                out.push(node)
            const kids = node.children
            for (let i = 0; i < kids.length; i++)
                walk(kids[i])
        }
        walk(root)
        out.sort((a, b) => rectOf(a).y - rectOf(b).y)
        return out
    }

    function shoulder(item, step) {
        const own = claimant(item, "padShoulder")
        if (own && own.padShoulder(step))
            return
        const popup = topPopup()
        const root = popup ? popup : shell.currentPage()
        const bars = root ? tabsIn(root) : []
        // The tabs the focus is in, else the tabs nearest the top.
        const bar = bars.find(b => within(item, b)) || bars[0]
        if (bar) {
            // Whatever had the keyboard may go with the tab it was on: then it goes to the new tab.
            if (bar.step(step))
                arrive.watch("", () => bar.currentTab(), 700)
            return
        }
        const was = pageKey()
        if (!popup && shell.stepPage(step))
            arrive.watch(was, pageStart, 2500)
    }

    // Seen: it and everything it sits in is showing.
    function shown(item) {
        for (let p = item; p; p = p.parent) {
            if (!p.visible || p.opacity < 0.01)
                return false
        }
        return true
    }

    function pageKey() {
        return shell.page + JSON.stringify(shell.pageArgs)
    }

    // The top of the page that is open, once it is built.
    function pageStart() {
        const start = candidates().start
        return start && shell.regionOf(start) === "page" ? start : null
    }

    // For a moment after a press that opens a page or a tab, the keyboard is kept somewhere the
    // controller can see: a page or a tab builds a little later and often hands the keyboard to
    // something of its own as it does. Given to something the controller can reach, it stays
    // there; given to nothing it can reach, it goes to `fallback`.
    property Timer arrive: Timer {
        // While not "", wait for the page to change from this one first.
        property string from: ""
        property var fallback: null
        property double until: 0
        property Item shownOnce: null
        function watch(fromKey, pick, ms) {
            from = fromKey
            fallback = pick
            until = Date.now() + ms
            shownOnce = null
            restart()
        }
        interval: 60
        repeat: true
        onTriggered: {
            if (Date.now() > until) {
                stop()
                return
            }
            if (from !== "") {
                if (nav.pageKey() === from)
                    return
                from = ""
                until = Date.now() + 1500
            }
            const now = nav.focused()
            if (nav.reachable(now)) {
                // Given quietly (by the page): given again the way Tab gives it, so its ring shows.
                if (now.visualFocus === false && shownOnce !== now) {
                    shownOnce = now
                    now.focus = false
                    nav.land(now)
                }
                return
            }
            // A page that knows better where to start (a sheet that is still opening) says so.
            const here = shell.currentPage()
            if (fallback === nav.pageStart && here && typeof here.padFocus === "function" && here.padFocus())
                return
            const to = fallback ? fallback() : null
            if (to)
                nav.land(to)
        }
    }

    // The page's own scrolling view, looked for once while the stick leans rather than every frame.
    property var flickFound: null
    property string flickPage: ""
    property double flickAt: 0
    function pageFlick() {
        const now = Date.now()
        if (flickPage !== shell.page || now - flickAt > 1000 || (flickFound && !flickFound.visible)) {
            flickFound = shell.mainFlick()
            flickPage = shell.page
        }
        flickAt = now
        return flickFound
    }

    function page(item, step) {
        const flick = flickOf(item) || pageFlick()
        if (!flick || !nudge(flick, step > 0 ? "down" : "up", 0.85))
            return
        // The keyboard comes along to what is now at the top of the view, once it has moved.
        settle.flick = flick
        settle.step = step
        settle.restart()
    }

    property Timer settle: Timer {
        property var flick: null
        property int step: 0
        interval: Theme.glide + 20
        onTriggered: {
            if (!flick)
                return
            const view = nav.rectOf(flick)
            const pool = nav.candidates().items.filter(i => nav.within(i, flick))
            let best = null
            let bestAt = Infinity
            for (const c of pool) {
                const r = nav.rectOf(c)
                // Whole, and clear of the edge, so its ring shows.
                if (r.y < view.y + 6 || r.y + r.h > view.y + view.h)
                    continue
                const at = r.y * 4 + r.x
                if (at < bestAt) {
                    bestAt = at
                    best = c
                }
            }
            if (best) {
                nav.shell.stepping = true
                best.forceActiveFocus(Qt.TabFocusReason)
                nav.shell.stepping = false
            }
        }
    }

    // ---- the right stick ----

    function scroll(x, y) {
        Pace.touch()
        const from = focused()
        const own = claimant(from, "padScroll")
        if (own && own.padScroll(x, y))
            return
        const flick = flickOf(from) || pageFlick()
        if (!flick)
            return
        // About a screen a second at full lean.
        const speed = 1600 / 60
        if (Math.abs(y) > 0.01 && flick.contentHeight > flick.height + 1) {
            const lowest = flick.originY - flick.topMargin
            const highest = Math.max(lowest, flick.originY + flick.contentHeight - flick.height + flick.bottomMargin)
            glideDown.stop()
            flick.contentY = Math.max(lowest, Math.min(highest, flick.contentY + y * speed))
        }
        if (Math.abs(x) > 0.01 && flick.contentWidth > flick.width + 1) {
            const lowest = flick.originX - (flick.leftMargin || 0)
            const highest = Math.max(lowest, flick.originX + flick.contentWidth - flick.width + (flick.rightMargin || 0))
            glideAlong.stop()
            flick.contentX = Math.max(lowest, Math.min(highest, flick.contentX + x * speed))
        }
    }

    property Connections fromPad: Connections {
        target: nav.pad
        ignoreUnknownSignals: true
        function onMove(direction, repeat) { nav.move(direction) }
        function onButton(name, repeat) { nav.button(name) }
        function onScroll(x, y) { nav.scroll(x, y) }
    }
}
