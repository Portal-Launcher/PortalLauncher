.pragma library

// Looks over what is on screen under one item for words that do not fit: text painted wider than the
// room it was given without being cut, text running over the edge of the box around it, and words or
// buttons drawn on top of each other. Scripted runs call it after each step of a walk, so a name
// longer than the ones the screens were drawn with fails a check instead of waiting to be seen.

function isText(item) {
    return item.contentWidth !== undefined && item.elide !== undefined && item.text !== undefined && item.wrapMode !== undefined
}

function isPressable(item) {
    return typeof item.clicked === "function" && item.hovered !== undefined && !isText(item)
}

function shown(item) {
    return item.visible && item.opacity > 0.01 && item.width > 0.5 && item.height > 0.5
}

function name(item) {
    if (item.objectName && item.objectName.length > 0)
        return item.objectName
    const words = item.text !== undefined ? String(item.text) : ""
    const kind = String(item).split("(")[0].split("_QML")[0]
    return words.length > 0 ? kind + " \"" + words.slice(0, 48) + "\"" : kind
}

// Where the words themselves are, in the item's own frame.
function painted(item) {
    if (!isText(item))
        return { x: 0, y: 0, w: item.width, h: item.height }
    const cut = item.elide !== 0
    const w = cut ? Math.min(item.contentWidth, item.width) : item.contentWidth
    const h = item.contentHeight
    // Text.AlignRight is 2, AlignHCenter 4; AlignBottom 64, AlignVCenter 128.
    const x = item.horizontalAlignment === 2 ? item.width - w : item.horizontalAlignment === 4 ? (item.width - w) / 2 : 0
    const y = item.verticalAlignment === 64 ? item.height - h : item.verticalAlignment === 128 ? (item.height - h) / 2 : 0
    // A text that clips itself shows only what is inside it.
    if (item.clip)
        return intersect({ x: x, y: y, w: w, h: h }, { x: 0, y: 0, w: item.width, h: item.height }) || { x: 0, y: 0, w: 0, h: 0 }
    return { x: x, y: y, w: w, h: h }
}

function intersect(a, b) {
    const x = Math.max(a.x, b.x)
    const y = Math.max(a.y, b.y)
    const r = Math.min(a.x + a.w, b.x + b.w)
    const bottom = Math.min(a.y + a.h, b.y + b.h)
    return r > x && bottom > y ? { x: x, y: y, w: r - x, h: bottom - y } : null
}

// Both corners are mapped, so a turned item (a chevron flipped open) still lands where it is drawn.
function inRoot(item, root, rect) {
    const a = item.mapToItem(root, rect.x, rect.y)
    const b = item.mapToItem(root, rect.x + rect.w, rect.y + rect.h)
    return { x: Math.min(a.x, b.x), y: Math.min(a.y, b.y), w: Math.abs(b.x - a.x), h: Math.abs(b.y - a.y) }
}

// The part of an item left after every clipping box above it, in the root's frame; null when none is.
function seen(item, root, rect) {
    let out = inRoot(item, root, rect)
    for (let p = item.parent; p && p !== root; p = p.parent) {
        if (!p.clip)
            continue
        out = intersect(out, inRoot(p, root, { x: 0, y: 0, w: p.width, h: p.height }))
        if (!out)
            return null
    }
    return out
}

// A glyph from the icon font: it is centred on whatever holds it, however small that is.
function isIcon(item) {
    return item.name !== undefined && item.size !== undefined && isText(item)
}

// Inside something that scrolls or could: what its edge cuts comes into view by scrolling.
function inFlickable(item, root) {
    for (let p = item.parent; p && p !== root; p = p.parent) {
        if (p.contentY !== undefined && p.contentItem !== undefined && p.flickableDirection !== undefined)
            return true
    }
    return false
}

// The row of a list an item is in: the child of the list's content.
function rowOf(item) {
    for (let p = item; p && p.parent; p = p.parent) {
        const holder = p.parent.parent
        if (holder && holder.contentItem === p.parent && holder.contentY !== undefined)
            return p
    }
    return null
}

// A list that reuses its rows keeps spare ones where they last were, not drawn; two rows of one list
// lying almost wholly on each other are a live one and a spare, not a layout fault.
function pooledCopy(a, b, root) {
    const ra = rowOf(a)
    const rb = rowOf(b)
    if (!ra || !rb || ra === rb || ra.parent !== rb.parent)
        return false
    const both = intersect(inRoot(ra, root, { x: 0, y: 0, w: ra.width, h: ra.height }), inRoot(rb, root, { x: 0, y: 0, w: rb.width, h: rb.height }))
    return both !== null && both.h >= 0.9 * Math.min(ra.height, rb.height)
}

// The nearest box drawn around an item: a filled or outlined rectangle it sits in.
function cardOf(item, root) {
    for (let p = item.parent; p && p !== root; p = p.parent) {
        if (p.radius !== undefined && p.border !== undefined && p.color !== undefined && (p.color.a > 0.01 || p.border.width > 0) && p.width > 40 && p.height > 24)
            return p
    }
    return null
}

function inside(item, other) {
    for (let p = item.parent; p; p = p.parent) {
        if (p === other)
            return true
    }
    return false
}

// Content that really scrolls: rows there come and go past the edge by design.
function scrolled(item, root) {
    for (let p = item.parent; p && p !== root; p = p.parent) {
        if (p.contentY !== undefined && p.contentItem !== undefined && p.flickableDirection !== undefined && (p.contentHeight > p.height + 1 || p.contentWidth > p.width + 1))
            return p
    }
    return null
}

function probe(root, limit) {
    const problems = []
    const leaves = []
    const most = limit || 40
    function walk(item) {
        if (!item || !shown(item))
            return
        // Big numbers and words drawn as art behind the rest are meant to run under it and off the edge.
        if (isText(item) && item.font && item.font.pixelSize >= 48)
            return
        if (isText(item) || isPressable(item)) {
            const rect = seen(item, root, painted(item))
            if (rect)
                leaves.push({ item: item, rect: rect })
        }
        if (isText(item) && String(item.text).length > 0) {
            // Wider than its room and not cut: it runs over whatever is beside it.
            if (item.elide === 0 && item.contentWidth > item.width + 1)
                problems.push({ kind: "overflows", what: name(item), by: Math.round(item.contentWidth - item.width) })
            // Cut through the middle by a box that does not scroll.
            const whole = inRoot(item, root, painted(item))
            const left = seen(item, root, painted(item))
            if (left && (left.w + 1 < whole.w || left.h + 1 < whole.h) && !inFlickable(item, root))
                problems.push({ kind: "cut", what: name(item) })
            // Words of a button that run past the button itself.
            for (let b = item.parent; b && b !== root; b = b.parent) {
                if (!isPressable(b))
                    continue
                const mine = inRoot(item, root, painted(item))
                const edge = inRoot(b, root, { x: 0, y: 0, w: b.width, h: b.height })
                if (mine.x < edge.x - 1 || mine.x + mine.w > edge.x + edge.w + 1)
                    problems.push({ kind: "past its button", what: name(item), box: name(b) })
                break
            }
            // Over the edge of the box it sits in.
            const p = item.parent
            if (p && !p.clip && p.width > 0 && p.height > 0 && !scrolled(item, root) && !isIcon(item)) {
                const mine = inRoot(item, root, painted(item))
                const box = inRoot(p, root, { x: 0, y: 0, w: p.width, h: p.height })
                if (mine.x < box.x - 2 || mine.x + mine.w > box.x + box.w + 2)
                    problems.push({ kind: "past its box", what: name(item), box: name(p) })
            }
        }
        const kids = item.children
        for (let i = 0; i < kids.length; i++)
            walk(kids[i])
    }
    walk(root)
    // Words and buttons that run past the card they are drawn on.
    for (const leaf of leaves) {
        if (problems.length >= most)
            break
        if (isIcon(leaf.item) || scrolled(leaf.item, root))
            continue
        const card = cardOf(leaf.item, root)
        if (!card)
            continue
        const edge = inRoot(card, root, { x: 0, y: 0, w: card.width, h: card.height })
        if (leaf.rect.x < edge.x - 2 || leaf.rect.x + leaf.rect.w > edge.x + edge.w + 2)
            problems.push({ kind: "past its card", what: name(leaf.item), box: name(card) })
    }
    for (let i = 0; i < leaves.length && problems.length < most; i++) {
        for (let j = i + 1; j < leaves.length && problems.length < most; j++) {
            const a = leaves[i]
            const b = leaves[j]
            if (inside(a.item, b.item) || inside(b.item, a.item))
                continue
            // A list scrolling under a header that stays put is meant to; so is a copy fading over itself.
            if (scrolled(a.item, root) !== scrolled(b.item, root))
                continue
            if (a.item.text !== undefined && a.item.text === b.item.text)
                continue
            if (pooledCopy(a.item, b.item, root))
                continue
            const both = intersect(a.rect, b.rect)
            if (both && both.w > 2 && both.h > 2)
                problems.push({ kind: "on top of", what: name(a.item), other: name(b.item) })
        }
    }
    return problems.slice(0, most)
}

// The first item under root with this objectName, root itself included.
function find(root, objectName) {
    if (!root)
        return null
    if (root.objectName === objectName)
        return root
    const kids = root.children
    for (let i = 0; i < kids.length; i++) {
        const found = find(kids[i], objectName)
        if (found)
            return found
    }
    return null
}

// Every open popup (dialogs, popovers, menus) looked over on its own, each with its findings.
function popups(windowItem, limit) {
    const out = []
    const kids = windowItem.children
    for (let i = 0; i < kids.length; i++) {
        if (String(kids[i]).indexOf("Overlay") < 0)
            continue
        const open = kids[i].children
        for (let j = 0; j < open.length; j++) {
            if (!shown(open[j]))
                continue
            for (const problem of probe(open[j], limit))
                out.push(problem)
        }
    }
    return out.slice(0, limit || 40)
}
