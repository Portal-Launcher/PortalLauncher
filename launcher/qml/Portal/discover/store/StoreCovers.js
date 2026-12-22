.pragma library

// What stands for a collection, as something StoreArt can draw: the cover somebody chose, else the first picture of
// something in it. `lost` when the cover could not be had.
function pictureOf(one, lost) {
    if (!one)
        return null
    const inside = one.items.find(i => i.hit.cover) || one.items[0]
    if (!one.cover || lost)
        return inside ? inside.hit : null
    return { id: "collection:" + one.id, title: one.title, icon: "", cover: one.cover, picture: one.cover, ink: inside && inside.hit.ink ? inside.hit.ink : "" }
}
