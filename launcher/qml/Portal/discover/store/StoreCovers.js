.pragma library

// What stands for a collection, as something StoreArt can draw: the cover somebody chose, else the first picture of
// something in it. `lost` when the cover could not be had.
function pictureOf(one, lost) {
    if (!one)
        return null
    const inside = one.items.find(i => i.hit.cover) || one.items[0]
    if (!one.cover || lost)
        return inside ? inside.hit : null
    // The site keeps a small copy of most of them, which is there long before the full one.
    return { id: "collection:" + one.id, title: one.title, icon: "", cover: one.coverSmall || one.cover, picture: one.cover, ink: inside && inside.hit.ink ? inside.hit.ink : "", focus: one.focus || 0 }
}

function amountOf(kind, n) {
    return kind === "modpack" ? qsTr("%Ln modpacks", "", n) : kind === "mod" ? qsTr("%Ln mods", "", n) : kind === "shader" ? qsTr("%Ln shaders", "", n)
        : kind === "resourcepack" ? qsTr("%Ln resource packs", "", n) : kind === "datapack" ? qsTr("%Ln data packs", "", n) : qsTr("%Ln projects", "", n)
}

// "4 mods, 1 shader": two kinds are said, more are only counted.
function countOf(one) {
    if (!one)
        return ""
    const of = ({})
    for (const item of one.items)
        of[item.hit.type] = (of[item.hit.type] || 0) + 1
    const kinds = Object.keys(of).sort((a, b) => of[b] - of[a])
    // Of one in a list only the first are here, and the rest may be something else.
    if (kinds.length === 1 && one.mixed !== true)
        return amountOf(kinds[0], one.count)
    return kinds.length === 2 && one.count === one.items.length ? kinds.map(k => amountOf(k, of[k])).join(", ") : amountOf("", one.count)
}

// Which of what could be added is ticked at first. Where the first `oneOf` do the same thing in different ways, such as
// shaders, one of them is: the first that fits. Mods beside it are there to go with it.
function wanted(rows, hits, oneOf) {
    if (!(oneOf > 0))
        return rows.map(r => r.key)
    let had = false
    return rows.filter(r => {
        const at = hits.findIndex(h => h.id === r.key), hit = hits[at]
        if (at >= oneOf)
            return true
        if (hit && hit.type === "mod" && hits.some(h => h.type !== "mod"))
            return true
        const first = !had
        had = true
        return first
    }).map(r => r.key)
}

// The Minecraft version and loader that most of these run on, for an instance made for them. The newest of those that
// as many have; a loader only counts for mods.
function groundOf(hits, game, loader) {
    if (game)
        return { minecraft: game, loader: loader || "" }
    const most = (list, of) => {
        const counts = new Map()
        for (const hit of list) {
            for (const one of of(hit) || [])
                counts.set(one, (counts.get(one) || 0) + 1)
        }
        let best = "", n = 0
        // Each project's own list starts with its newest.
        for (const [one, count] of counts) {
            if (count > n) {
                best = one
                n = count
            }
        }
        return best
    }
    const mods = hits.filter(h => h.type === "mod")
    // Shaders need a mod to load them, and that one runs on Fabric.
    const runs = most(mods, h => h.loaders) || (hits.some(h => h.type === "shader") ? "fabric" : "")
    const fits = runs === "" ? mods : mods.filter(h => (h.loaders || []).indexOf(runs) >= 0)
    // Not a snapshot: "1.21.1", not "25w14a".
    return { minecraft: most(fits.length > 0 ? fits : hits, h => (h.gameVersions || []).filter(v => /^\d+(\.\d+)+$/.test(v))), loader: runs }
}
