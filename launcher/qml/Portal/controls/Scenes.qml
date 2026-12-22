pragma Singleton

import QtQuick
import Portal
import Portal.Backend

// The pictures that stand in for a cover: twelve views of a block world, each the size of a
// screenshot. Only an instance without a picture of its own is given one, once, and keeps it: adding
// or deleting others never changes it. A pack whose name says where it goes gets a view of that
// place; the rest get whichever is least used.
QtObject {
    id: scenes

    readonly property var names: ["river-dusk", "meadow-noon", "amethyst-cave", "red-canyon", "snow-peaks", "autumn-morning",
        "glowing-reef", "village-evening", "ember-hall", "cherry-spring", "desert-night", "blue-fungus"]
    readonly property int count: names.length
    // Words in a pack's name, and the place they speak of.
    // Whole words where a short one hides in others: "raft" is in Minecraft, and Forge is a loader.
    readonly property var places: [
        [/nether|\bhell\b|inferno|infernal|dungeon/i, "ember-hall"],
        [/\bsnow|\bice\b|frost|winter|frozen|arctic/i, "snow-peaks"],
        [/ocean|\bseas?\b|pirate|\bislands?\b|\brafts?\b|aquatic/i, "glowing-reef"],
        [/\bmagic|arcane|mystic|wizard|crystal|\bcaves?\b/i, "amethyst-cave"],
        [/\bfarm|cottage|\bcozy|village|medieval/i, "village-evening"],
        [/\bdeserts?\b|\bsands?\b|egypt|\bwestern/i, "desert-night"],
        [/\bfung|mushroom|\baliens?\b/i, "blue-fungus"],
        [/\bcherry|sakura|blossom/i, "cherry-spring"],
        [/\bautumn|\bforest|\bwoods?\b/i, "autumn-morning"]
    ]
    // instanceId: name of the scene. Kept between starts by name, so a change of the list moves nobody.
    property var given: ({})
    property string known: ""
    // name of the scene: how many instances without a picture have it.
    property var used: ({})

    // The scene an instance of this name would be given now: the place its name speaks of, else the
    // least used one. Told by the name alone, so the preview of a new one keeps its word.
    function pick(name, counts) {
        const tally = names.map(scene => counts[scene] || 0)
        const least = Math.min(...tally)
        const place = places.find(p => p[0].test(name))
        if (place && tally[names.indexOf(place[1])] <= least + 1)
            return place[1]
        let at = hashed(name)
        // Five is prime to twelve, so the steps reach every scene.
        while (tally[at] > least)
            at = (at + 5) % count
        return names[at]
    }

    function hashed(id) {
        return Math.abs(Theme.hash(id)) % count
    }

    // A new instance that is still being put together ("preview") gets the scene it will have.
    // Something that is not in the library (a friend's pack) goes by its own id.
    function of(instance) {
        if (!instance)
            return -1
        if (instance.instanceId === "preview")
            return names.indexOf(pick(instance.name, used))
        const own = names.indexOf(given[instance.instanceId])
        return own < 0 ? hashed(instance.instanceId) : own
    }

    function picture(number) {
        return number < 0 ? "" : Qt.resolvedUrl("scenes/" + names[number] + ".jpg")
    }

    // Whether it is shown with a scene: no picture of its own, and no small one the person chose.
    function bare(inst) {
        return String(inst.cover).length === 0 && !String(inst.posterMark ?? "").startsWith("file:")
    }

    function deal() {
        const all = []
        for (const inst of Library.all) {
            if (inst)
                all.push(inst)
        }
        // The library says it changed for every minute played; only who is in it, and who still has no
        // picture, matters here.
        const now = all.map(inst => inst.instanceId + (bare(inst) ? "-" : "+")).sort().join("\n")
        if (now === known)
            return
        known = now
        const counts = {}
        for (const name of names)
            counts[name] = 0
        // What was given stays written down for one that is gone: undoing a deletion, or going back to
        // another folder of instances, brings it back with its own picture.
        const out = Object.assign({}, given)
        const waiting = []
        for (const inst of all) {
            const own = given[inst.instanceId]
            if (counts[own] !== undefined) {
                if (bare(inst))
                    counts[own]++
            } else if (bare(inst)) {
                waiting.push(inst)
            }
        }
        waiting.sort((a, b) => a.created - b.created || (a.instanceId < b.instanceId ? -1 : 1))
        for (const inst of waiting) {
            const scene = pick(inst.name, counts)
            counts[scene]++
            out[inst.instanceId] = scene
        }
        used = counts
        const kept = JSON.stringify(out)
        if (kept !== JSON.stringify(given)) {
            given = out
            Library.setPref("scenes", kept)
        }
    }

    function recall() {
        try {
            const kept = JSON.parse(String(Library.pref("scenes", "{}")))
            return kept !== null && typeof kept === "object" ? kept : {}
        } catch (e) {
            return {}
        }
    }

    readonly property Connections follow: Connections {
        target: Library
        function onChanged() {
            scenes.deal()
        }
    }
    Component.onCompleted: {
        given = recall()
        deal()
    }
}
