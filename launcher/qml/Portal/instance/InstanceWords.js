.pragma library
.import "../Dates.js" as Dates

function packProjectKey(pack) {
    if (!pack || !pack.project)
        return ""
    return (pack.type === "flame" ? "cf:" : pack.type === "github" ? "gh:" : "") + String(pack.project)
}

// Words and number formats the instance page uses in more than one tab.

// What a crash row says while it fetches the Java the crash asked for (InstanceHealth.javaFetch):
// "Downloading Java 21, 45%", the same for two instances when another waits on it too, or why it stopped.
function javaFetchLine(f) {
    if (!f || !f.state)
        return ""
    if (f.state === "failed")
        return f.error
    const java = f.waiting > 1 ? qsTr("Java %1 for %2 instances").arg(f.major).arg(f.waiting) : qsTr("Java %1").arg(f.major)
    if (f.state === "listing")
        return qsTr("Finding %1").arg(java)
    if (f.state !== "downloading")
        return ""
    const line = f.unpacking ?qsTr("Unpacking %1").arg(java) : qsTr("Downloading %1").arg(java)
    return f.progress >= 0 ? qsTr("%1, %2%").arg(line).arg(Math.round(f.progress * 100)) : line
}

function javaFetching(f) {
    return f !== undefined && f !== null && (f.state === "listing" || f.state === "downloading")
}

function mode(gameMode) {
    switch (gameMode) {
    case "creative": return qsTr("Creative")
    case "adventure": return qsTr("Adventure")
    case "hardcore": return qsTr("Hardcore")
    case "spectator": return qsTr("Spectator")
    default: return qsTr("Survival")
    }
}

function difficulty(level) {
    switch (level) {
    case "peaceful": return qsTr("Peaceful")
    case "easy": return qsTr("Easy")
    case "hard": return qsTr("Hard")
    default: return qsTr("Normal")
    }
}

function bytes(n) {
    if (n >= 1e9)
        return qsTr("%1 GB").arg((n / 1e9).toLocaleString(Qt.locale(), "f", n >= 1e10 ? 0 : 1))
    if (n >= 1e6)
        return qsTr("%1 MB").arg((n / 1e6).toLocaleString(Qt.locale(), "f", n >= 1e7 ? 0 : 1))
    return qsTr("%1 KB").arg(Math.max(1, Math.round(n / 1e3)))
}

function day(ms) {
    return Dates.say(ms, "timeYear")
}

function backupReason(reason) {
    switch (reason) {
    case "manual": return qsTr("Made by you")
    case "update": return qsTr("Before an update")
    case "datapack": return qsTr("Before adding data packs")
    case "deleted": return qsTr("You deleted this world")
    case "restore": return qsTr("Before restoring a backup")
    case "hunt": return qsTr("Before the search for a broken mod")
    default: return qsTr("Before launch")
    }
}

// How long something took: "40 seconds", "12 min", "1 h 40 min".
function span(seconds) {
    if (seconds < 90)
        return qsTr("%Ln seconds", "", Math.max(1, Math.round(seconds)))
    const minutes = Math.round(seconds / 60)
    if (minutes < 60)
        return qsTr("%1 min").arg(minutes)
    return minutes % 60 === 0 ? qsTr("%1 h").arg(Math.floor(minutes / 60)) : qsTr("%1 h %2 min").arg(Math.floor(minutes / 60)).arg(minutes % 60)
}

function count(n) {
    return Number(n).toLocaleString(Qt.locale(), "f", 0)
}

// "today's working set", "Thursday's working set", or a date once it is old.
function workingSetName(when) {
    const start = new Date()
    start.setHours(0, 0, 0, 0)
    const days = Math.round((start.getTime() - new Date(when).setHours(0, 0, 0, 0)) / 86400000)
    if (days <= 0)
        return qsTr("today's working mods")
    if (days === 1)
        return qsTr("yesterday's working mods")
    if (days < 7)
        return qsTr("%1's working mods").arg(Qt.locale().dayName(new Date(when).getDay(), 0))
    return qsTr("the working mods from %1").arg(Dates.say(when, "day"))
}

function channel(name) {
    switch (name) {
    case "beta": return qsTr("Beta")
    case "alpha": return qsTr("Alpha")
    default: return qsTr("Release")
    }
}

// "Iris Shaders to 1.8.6, Jade to 15.8.2 and 4 more", for one line of a banner.
function diffSummary(diff, max) {
    const parts = diff.slice(0, max).map(d => d.kind === "setting" ? d.name : d.kind === "version" ? qsTr("%1 to %2").arg(d.name).arg(d.to) : d.kind === "on" ? qsTr("%1 on").arg(d.name) : qsTr("%1 off").arg(d.name))
    const rest = diff.length - parts.length
    return parts.join(", ") + (rest > 0 ? qsTr(" and %1 more").arg(rest) : "")
}

// "Sodium 0.6.1 to 0.6.2, Memory 6 GB to 8 GB and 2 more", for what happened since a set.
function sinceSummary(diff, max) {
    const parts = diff.slice(0, max).map(d => d.said)
    const rest = diff.length - parts.length
    return parts.join(", ") + (rest > 0 ? qsTr(" and %1 more").arg(rest) : "")
}

// "today", "yesterday", "on Thursday", to follow a verb.
function dayAfterVerb(when) {
    const start = new Date()
    start.setHours(0, 0, 0, 0)
    const days = Math.round((start.getTime() - new Date(when).setHours(0, 0, 0, 0)) / 86400000)
    if (days <= 0)
        return qsTr("today")
    if (days === 1)
        return qsTr("yesterday")
    if (days < 7)
        return qsTr("on %1").arg(Qt.locale().dayName(new Date(when).getDay(), 0))
    return qsTr("on %1").arg(Qt.locale().toString(new Date(when), "d MMM"))
}

// "Worked yesterday for 1 h 12 min."
function worked(snapshot) {
    return snapshot.seconds > 0 ? qsTr("Worked %1 for %2").arg(dayAfterVerb(snapshot.when)).arg(span(snapshot.seconds)) : qsTr("Closed cleanly %1").arg(dayAfterVerb(snapshot.when))
}

// How bright a colour reads, as WCAG defines it.
function luminance(c) {
    const part = v => v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4)
    return 0.2126 * part(c.r) + 0.7152 * part(c.g) + 0.0722 * part(c.b)
}

function contrast(a, b) {
    const x = luminance(a)
    const y = luminance(b)
    return (Math.max(x, y) + 0.05) / (Math.min(x, y) + 0.05)
}

// The colour a page takes from its instance's cover: the cover's hue, made
// bright enough to read on `window` (or dark enough, in the light look). A
// cover with no colour of its own (grey, black, nothing yet) or one that no
// lift makes readable gives the launcher's `fallback` accent.
function tint(cover, dark, window, fallback) {
    if (!cover || cover.a === 0 || cover.hslSaturation < 0.16)
        return fallback
    const saturation = Math.max(0.5, Math.min(0.85, cover.hslSaturation + 0.2))
    const lightness = dark ? 0.66 : 0.4
    const lifted = Qt.hsla(cover.hslHue, saturation, lightness, 1)
    return contrast(lifted, window) >= 3 ? lifted : fallback
}

// An instance as a screen reader says it after its name, the same in every view of the Library and on Home.
function spoken(inst) {
    if (!inst)
        return ""
    const said = [inst.versionKnown ? qsTr("Minecraft %1, %2").arg(inst.mcVersion).arg(inst.loader) : qsTr("Version unknown")]
    if (inst.running)
        said.push(inst.asideState === "aside" ? qsTr("Set aside") : qsTr("Playing now"))
    if (inst.needsAttention)
        said.push(qsTr("Needs attention"))
    if (inst.updateCount > 0)
        said.push(qsTr("%Ln updates", "", inst.updateCount))
    if (inst.pinned)
        said.push(qsTr("Pinned"))
    if (inst.shareRole === "owner")
        said.push(qsTr("Shared by you"))
    else if (inst.shareRole !== "")
        said.push(qsTr("Shared with you"))
    return said.join(". ")
}

// Which scene each place gets ({ id: number }), all different while there are enough of them. In the order of the ids
// and not of the list, and also for those with a picture of their own: sorting a list or taking a screenshot changes
// nobody else's.
function scenesFor(places, scenes) {
    const used = {}
    const out = {}
    for (const place of places.slice().sort((a, b) => a.id < b.id ? -1 : a.id > b.id ? 1 : 0)) {
        const name = scenes.pick(place.name, used)
        used[name] = (used[name] || 0) + 1
        out[place.id] = scenes.names.indexOf(name)
    }
    return out
}

// Short facts one after the other: "4 worlds, 42 KB on disk". Empty ones are left out.
function listed(facts) {
    //: Joins two short facts, or a list and its next one. Use the comma of your language.
    const both = qsTr("%1, %2")
    return facts.filter(fact => fact.length > 0).reduce((all, fact) => all.length > 0 ? both.replace(/%[12]/g, mark => mark === "%1" ? all : fact) : fact, "")
}

function dimension(id) {
    switch (id) {
    case "minecraft:overworld": return qsTr("Overworld")
    case "minecraft:the_nether": return qsTr("Nether")
    case "minecraft:the_end": return qsTr("The End")
    }
    // One of a mod: "twilightforest:twilight_forest" is "Twilight forest".
    const name = String(id).split(":").pop().split("/").pop().replace(/_/g, " ").trim()
    return name.length > 0 ? name.charAt(0).toUpperCase() + name.slice(1) : String(id)
}

// "120, 64, -300 in the Nether", the numbers as the game writes them.
function spot(at) {
    //: A place in a world: its three coordinates, then the dimension
    return qsTr("%1, %2, %3 (%4)").arg(at.x).arg(at.y).arg(at.z).arg(dimension(at.dimension))
}

// From where somebody stands to another place: "240 blocks northeast". In another dimension, or right here, the place alone.
function way(from, to) {
    if (!to || to.dimension === undefined)
        return ""
    const east = to.x - from.x
    const south = to.z - from.z
    const far = Math.round(Math.sqrt(east * east + south * south))
    if (from.dimension !== to.dimension)
        return spot(to)
    if (far < 8)
        return qsTr("Right beside you")
    const at = Math.round(Math.atan2(east, -south) / (Math.PI / 4))
    switch ((at + 8) % 8) {
    case 0: return qsTr("%Ln blocks north", "", far)
    case 1: return qsTr("%Ln blocks northeast", "", far)
    case 2: return qsTr("%Ln blocks east", "", far)
    case 3: return qsTr("%Ln blocks southeast", "", far)
    case 4: return qsTr("%Ln blocks south", "", far)
    case 5: return qsTr("%Ln blocks southwest", "", far)
    case 6: return qsTr("%Ln blocks west", "", far)
    default: return qsTr("%Ln blocks northwest", "", far)
    }
}
