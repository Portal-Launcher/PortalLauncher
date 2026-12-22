pragma Singleton

import QtQuick
import Portal
import Portal.Backend

// The pictures that stand in for a cover: twelve views of a block world, each the size of a
// screenshot. They are given out once for the whole library, so a pack has the same one on Home,
// in the library and on its own page, and none is given out a second time while another is still
// free. In the order the instances were made: a new one takes what is left and moves nobody.
QtObject {
    id: scenes

    readonly property var names: ["river-dusk", "meadow-noon", "amethyst-cave", "red-canyon", "snow-peaks", "autumn-morning",
        "glowing-reef", "village-evening", "ember-hall", "cherry-spring", "desert-night", "blue-fungus"]
    readonly property int count: names.length
    // instanceId: number of the scene.
    property var given: ({})
    property string known: ""

    function hashed(id) {
        return Math.abs(Theme.hash(id)) % count
    }

    // Something that is not in the library (a friend's pack) goes by its own name.
    function of(instance) {
        if (!instance)
            return -1
        const own = given[instance.instanceId]
        return own === undefined ? hashed(instance.instanceId) : own
    }

    function picture(number) {
        return number < 0 ? "" : Qt.resolvedUrl("scenes/" + names[number] + ".jpg")
    }

    function deal() {
        const all = Library.all
        const ids = []
        for (const inst of all) {
            if (inst)
                ids.push(inst.instanceId)
        }
        // The library says it changed for every minute played; only who is in it matters here.
        const now = ids.slice().sort().join("\n")
        if (now === known)
            return
        known = now
        const order = all.filter(inst => inst).map(inst => ({ id: inst.instanceId, made: inst.created }))
        order.sort((a, b) => a.made - b.made || (a.id < b.id ? -1 : 1))
        const used = new Array(count).fill(0)
        const out = {}
        for (let n = 0; n < order.length; n++) {
            const least = Math.min(...used)
            let scene = hashed(order[n].id)
            // Five is prime to twelve, so the steps reach every scene.
            while (used[scene] > least)
                scene = (scene + 5) % count
            used[scene]++
            out[order[n].id] = scene
        }
        given = out
    }

    readonly property Connections follow: Connections {
        target: Library
        function onChanged() {
            scenes.deal()
        }
    }
    Component.onCompleted: deal()
}
