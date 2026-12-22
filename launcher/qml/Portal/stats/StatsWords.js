.pragma library

// Words and units for the statistics views: times, distances and counts the way people say them,
// and readable names for what the game counts.

function locale() {
    return Qt.locale()
}

function whole(n) {
    return Math.round(n || 0).toLocaleString(Qt.locale(), "f", 0)
}

// 2 h 14 min, 45 min, 3 h. Under a minute is "Under a minute".
function span(seconds) {
    const minutes = Math.round((seconds || 0) / 60)
    if (minutes < 1)
        return qsTr("Under a minute")
    if (minutes < 60)
        return qsTr("%1 min").arg(minutes)
    const h = Math.floor(minutes / 60)
    const m = minutes % 60
    if (h >= 100)
        return qsTr("%1 h").arg(whole(h))
    return m === 0 ? qsTr("%1 h").arg(h) : qsTr("%1 h %2 min").arg(h).arg(m)
}

// A time as a lead figure shows it, the number and the rest set apart, said the same way as span():
// ["24", "h 40 min"], ["40", "min"], ["312", "h"].
function spanParts(seconds) {
    const minutes = Math.round((seconds || 0) / 60)
    if (minutes < 60)
        return [String(minutes), qsTr("min")]
    const h = Math.floor(minutes / 60)
    const m = minutes % 60
    if (h >= 100)
        return [whole(Math.round(minutes / 60)), qsTr("h")]
    if (m === 0)
        return [String(h), qsTr("h")]
    return [String(h), qsTr("h %1 min").arg(m)]
}

// Days on the calendar between then and now: 0 is today, 1 yesterday, however few hours ago that was.
function daysBack(ms) {
    const d = new Date(ms)
    const today = new Date()
    today.setHours(0, 0, 0, 0)
    return Math.round((today.getTime() - new Date(d.getFullYear(), d.getMonth(), d.getDate()).getTime()) / 86400000)
}

// How long ago, as a lead figure shows it, in the same steps as Format.ago(): ["Today", ""], ["5", "days ago"],
// ["3", "weeks ago"], ["6", "months ago"]. A game that ran for under a minute counts for no streak, so
// the last time played can be today.
function agoParts(ms) {
    const d = Math.max(0, daysBack(ms))
    if (d < 2)
        return [d === 0 ? qsTr("Today") : qsTr("Yesterday"), ""]
    if (d < 14)
        return [String(d), qsTr("days ago")]
    if (d < 60)
        return [String(Math.round(d / 7)), qsTr("weeks ago")]
    if (d < 365)
        return [String(Math.round(d / 30)), qsTr("months ago")]
    const y = Math.round(d / 365)
    return [String(y), y === 1 ? qsTr("year ago") : qsTr("years ago")]
}

// The short form for an axis or a tight cell: 2 h, 40 min.
function spanShort(seconds) {
    const minutes = Math.round((seconds || 0) / 60)
    if (minutes < 60)
        return qsTr("%1 min").arg(minutes)
    const h = seconds / 3600
    return qsTr("%1 h").arg(h < 10 && Math.round(h) !== h ? (Math.round(h * 10) / 10).toLocaleString(Qt.locale(), "f", 1) : whole(h))
}

// Hours alone, for a big figure: "312" with "hours" beside it.
function hoursOf(seconds) {
    const h = (seconds || 0) / 3600
    if (h < 10)
        return (Math.round(h * 10) / 10).toLocaleString(Qt.locale(), "f", h === Math.round(h) ? 0 : 1)
    return whole(h)
}

// A count as people read it: 9,412 or 1.2 million.
function count(n) {
    n = n || 0
    if (n >= 1e9)
        return qsTr("%1 billion").arg((Math.round(n / 1e8) / 10).toLocaleString(Qt.locale(), "f", 1))
    if (n >= 1e6)
        return qsTr("%1 million").arg((Math.round(n / 1e5) / 10).toLocaleString(Qt.locale(), "f", n >= 1e8 ? 0 : 1))
    return whole(n)
}

// The figure and its unit apart, for a tile that sets the unit smaller: ["1.2", "million"].
function countParts(n) {
    n = n || 0
    if (n >= 1e9)
        return [(Math.round(n / 1e8) / 10).toLocaleString(Qt.locale(), "f", 1), qsTr("billion")]
    if (n >= 1e6)
        return [(Math.round(n / 1e5) / 10).toLocaleString(Qt.locale(), "f", n >= 1e8 ? 0 : 1), qsTr("million")]
    return [whole(n), ""]
}

// Centimetres, the game's unit, as a distance: 420 m, 38.2 km, 1,204 km.
function distance(cm) {
    const parts = distanceParts(cm)
    return qsTr("%1 %2").arg(parts[0]).arg(parts[1])
}

function distanceParts(cm) {
    const m = (cm || 0) / 100
    if (m < 1000)
        return [whole(m), qsTr("m")]
    const km = m / 1000
    if (km < 100) {
        const r = Math.round(km * 10) / 10
        return [r.toLocaleString(Qt.locale(), "f", r === Math.round(r) ? 0 : 1), qsTr("km")]
    }
    return [whole(km), qsTr("km")]
}

// What a distance is like, for the line under it.
function distanceLike(cm) {
    const km = (cm || 0) / 100000
    // How many times, to one place below ten: "1.4 times", "12 times".
    const times = n => {
        const r = n < 10 ? Math.round(n * 10) / 10 : Math.round(n)
        return r < 10 ? r.toLocaleString(Qt.locale(), "f", r === Math.round(r) ? 0 : 1) : whole(r)
    }
    if (km >= 40075 * 0.95)
        return km < 40075 * 1.05 ? qsTr("About once around the Earth") : qsTr("About %1 times around the Earth").arg(times(km / 40075))
    if (km >= 3940 * 0.95)
        return km < 3940 * 1.05 ? qsTr("About once across the United States") : qsTr("About %1 times across the United States").arg(times(km / 3940))
    if (km >= 42.195 * 1.5)
        return qsTr("About %1 marathons").arg(whole(km / 42.195))
    if (km >= 42.195 * 0.95)
        return qsTr("About a marathon")
    if (km >= 7.5)
        return qsTr("About %1 hours on foot").arg(whole(km / 5))
    if (km >= 4)
        return qsTr("About an hour on foot")
    return ""
}

// Seconds of play as Minecraft days: one day and night is 20 minutes.
function minecraftDays(seconds) {
    const days = (seconds || 0) / 1200
    if (days < 1)
        return qsTr("Less than a Minecraft day")
    const n = Math.round(days)
    return n === 1 ? qsTr("About 1 Minecraft day") : qsTr("About %1 Minecraft days").arg(whole(n))
}

// A number of days or of something else, with the right word.
function days(n) {
    return n === 1 ? qsTr("1 day") : qsTr("%1 days").arg(whole(n))
}

function sessions(n) {
    return n === 1 ? qsTr("1 session") : qsTr("%1 sessions").arg(whole(n))
}

function times(n) {
    return n === 1 ? qsTr("once") : n === 2 ? qsTr("twice") : qsTr("%1 times").arg(whole(n))
}

// A date the short way, this year without the year: Mar 14, or Mar 14, 2025.
function date(ms) {
    if (!ms || ms <= 0)
        return ""
    const d = new Date(ms)
    const thisYear = d.getFullYear() === new Date().getFullYear()
    return d.toLocaleDateString(Qt.locale(), thisYear ? "MMM d" : "MMM d, yyyy")
}

function longDate(ms) {
    if (!ms || ms <= 0)
        return ""
    const d = new Date(ms)
    const thisYear = d.getFullYear() === new Date().getFullYear()
    return d.toLocaleDateString(Qt.locale(), thisYear ? "dddd, MMMM d" : "dddd, MMMM d, yyyy")
}

function month(ms) {
    return new Date(ms).toLocaleDateString(Qt.locale(), "MMMM")
}

function shortMonth(ms) {
    return new Date(ms).toLocaleDateString(Qt.locale(), "MMM")
}

// Today, Yesterday, or the date.
function dayName(ms) {
    const back = daysBack(ms)
    if (back === 0)
        return qsTr("Today")
    if (back === 1)
        return qsTr("Yesterday")
    if (back < 7 && back > 0)
        return Qt.locale().dayName(new Date(ms).getDay())
    return longDate(ms)
}

// A bucket of the charts, by its kind: a day, a week from its first day, or a month.
function bucketTitle(kind, start, isLast) {
    if (kind === "days")
        return dayName(start)
    if (kind === "weeks") {
        if (isLast)
            return qsTr("This week")
        const end = new Date(start)
        end.setDate(end.getDate() + 6)
        return qsTr("%1 to %2").arg(date(start)).arg(date(end.getTime()))
    }
    if (isLast)
        return qsTr("This month")
    const d = new Date(start)
    return d.toLocaleDateString(Qt.locale(), d.getFullYear() === new Date().getFullYear() ? "MMMM" : "MMMM yyyy")
}

// ---- what the game counts

function kindLabel(kind) {
    switch (kind) {
    case "mined": return qsTr("Mined")
    case "placed": return qsTr("Placed")
    case "crafted": return qsTr("Crafted")
    case "used": return qsTr("Used")
    case "broken": return qsTr("Worn out")
    case "picked_up": return qsTr("Picked up")
    case "dropped": return qsTr("Dropped")
    case "killed": return qsTr("Mobs killed")
    case "killed_by": return qsTr("Killed by")
    }
    return kind
}

function kindIcon(kind) {
    switch (kind) {
    case "mined": return "pickaxe"
    case "placed": return "boxes"
    case "crafted": return "hammer"
    case "used": return "hand"
    case "broken": return "heart-crack"
    case "picked_up": return "package"
    case "dropped": return "package-open"
    case "killed": return "sword"
    case "killed_by": return "skull"
    }
    return "circle"
}

// The ways of moving the game counts, the order they are listed in when they tie.
const ways = {
    "walk": { label: QT_TR_NOOP("Walking"), icon: "footprints" },
    "sprint": { label: QT_TR_NOOP("Sprinting"), icon: "wind" },
    "crouch": { label: QT_TR_NOOP("Sneaking"), icon: "person-standing" },
    "swim": { label: QT_TR_NOOP("Swimming"), icon: "waves" },
    "walk_on_water": { label: QT_TR_NOOP("On water"), icon: "waves" },
    "walk_under_water": { label: QT_TR_NOOP("Under water"), icon: "waves" },
    "fly": { label: QT_TR_NOOP("Flying"), icon: "plane" },
    "aviate": { label: QT_TR_NOOP("Gliding"), icon: "feather" },
    "boat": { label: QT_TR_NOOP("By boat"), icon: "sailboat" },
    "horse": { label: QT_TR_NOOP("On horseback"), icon: "route" },
    "pig": { label: QT_TR_NOOP("On a pig"), icon: "route" },
    "strider": { label: QT_TR_NOOP("On a strider"), icon: "flame" },
    "minecart": { label: QT_TR_NOOP("By minecart"), icon: "train-track" },
    "climb": { label: QT_TR_NOOP("Climbing"), icon: "mountain" },
    "happy_ghast": { label: QT_TR_NOOP("On a ghast"), icon: "cloud" },
    "nautilus": { label: QT_TR_NOOP("On a nautilus"), icon: "waves" }
}

function wayLabel(way, modNames) {
    const colon = way.indexOf(":")
    if (colon > 0) {
        const name = readable(way.substring(colon + 1))
        return qsTr("%1 (%2)").arg(name).arg(modName(way.substring(0, colon), modNames))
    }
    const known = ways[way]
    return known ? qsTr(known.label) : readable(way)
}

function wayIcon(way) {
    const colon = way.indexOf(":")
    const rest = colon > 0 ? way.substring(colon + 1) : way
    if (ways[rest])
        return ways[rest].icon
    if (/train|cart|rail/.test(rest))
        return "train-track"
    if (/boat|ship|sub/.test(rest))
        return "sailboat"
    if (/fly|plane|jet|wing/.test(rest))
        return "plane"
    return "route"
}

// "deepslate_diamond_ore" is "Deepslate diamond ore".
function readable(path) {
    let s = String(path || "")
    s = s.substring(s.lastIndexOf("/") + 1).replace(/[_.]/g, " ").replace(/\s+/g, " ").trim()
    if (s.length === 0)
        return String(path || "")
    s = s.split(" ").map(w => ["tnt", "xp", "ae2", "me", "rf", "fe"].indexOf(w.toLowerCase()) >= 0 ? w.toUpperCase() : w).join(" ")
    return s.charAt(0).toUpperCase() + s.substring(1)
}

// The name of a mod from its namespace: the name the mod gives itself when the instance has it, else the
// namespace made readable.
function modName(space, modNames) {
    if (!space || space === "minecraft")
        return "Minecraft"
    const known = modNames ? modNames[String(space).toLowerCase()] : undefined
    return known && known.length > 0 ? known : readable(space)
}

// The general counts worth a line of their own, in the order they are shown, with how to say them.
// unit: count, cm, ticks or damage (tenths of a heart).
const customs = [
    { id: "minecraft:jump", label: QT_TR_NOOP("Jumps"), icon: "arrow-up", unit: "count" },
    { id: "minecraft:damage_dealt", label: QT_TR_NOOP("Damage dealt"), icon: "swords", unit: "damage" },
    { id: "minecraft:damage_taken", label: QT_TR_NOOP("Damage taken"), icon: "shield", unit: "damage" },
    { id: "minecraft:sleep_in_bed", label: QT_TR_NOOP("Nights slept"), icon: "bed", unit: "count" },
    { id: "minecraft:fish_caught", label: QT_TR_NOOP("Fish caught"), icon: "fish", unit: "count" },
    { id: "minecraft:animals_bred", label: QT_TR_NOOP("Animals bred"), icon: "heart", unit: "count" },
    { id: "minecraft:traded_with_villager", label: QT_TR_NOOP("Trades"), icon: "gem", unit: "count" },
    { id: "minecraft:enchant_item", label: QT_TR_NOOP("Items enchanted"), icon: "sparkles", unit: "count" },
    { id: "minecraft:open_chest", label: QT_TR_NOOP("Chests opened"), icon: "package-open", unit: "count" },
    { id: "minecraft:eat_cake_slice", label: QT_TR_NOOP("Cake slices"), icon: "cookie", unit: "count" },
    { id: "minecraft:raid_win", label: QT_TR_NOOP("Raids won"), icon: "flag", unit: "count" },
    { id: "minecraft:bell_ring", label: QT_TR_NOOP("Bells rung"), icon: "bell", unit: "count" },
    { id: "minecraft:player_kills", label: QT_TR_NOOP("Players defeated"), icon: "crosshair", unit: "count" }
]

function customValue(entry, n) {
    switch (entry.unit) {
    case "cm": return distance(n)
    case "ticks": return span(n / 20)
    case "damage": return qsTr("%1 hearts").arg(count(Math.round(n / 20)))
    }
    return count(n)
}

function customLabel(entry) {
    return qsTr(entry.label)
}

function modeLabel(mode, hardcore) {
    if (hardcore)
        return qsTr("Hardcore")
    switch (mode) {
    case "survival": return qsTr("Survival")
    case "creative": return qsTr("Creative")
    case "adventure": return qsTr("Adventure")
    case "spectator": return qsTr("Spectator")
    }
    return ""
}

function groupLabel(group, modNames) {
    switch (group) {
    case "story": return qsTr("Minecraft")
    case "nether": return qsTr("Nether")
    case "end": return qsTr("The End")
    case "adventure": return qsTr("Adventure")
    case "husbandry": return qsTr("Husbandry")
    }
    return modName(group, modNames)
}

function groupIcon(group) {
    switch (group) {
    case "story": return "pickaxe"
    case "nether": return "flame"
    case "end": return "sparkles"
    case "adventure": return "map"
    case "husbandry": return "wheat"
    }
    return "award"
}

function loaderLabel(key) {
    switch (key) {
    case "vanilla": return qsTr("Vanilla")
    case "fabric": return "Fabric"
    case "forge": return "Forge"
    case "neoforge": return "NeoForge"
    case "quilt": return "Quilt"
    }
    return readable(key)
}

// The place a stat came from, for a row: its name, or what it is when it has none.
function placeName(place) {
    if (!place)
        return ""
    if (place.name && place.name.length > 0)
        return place.name
    if (place.kind === "realms")
        return qsTr("Realm")
    if (place.kind === "server")
        return qsTr("A server")
    return place.folder
}

function placeIcon(place) {
    return place.kind === "realms" ? "castle" : place.kind === "server" ? "server" : "globe"
}

// The part of the day and week played most, in a few words: "Mostly weekend afternoons". It only says
// what is true of most of the play: a part of the day only when it holds half the time of the days
// named, and weekends or weekdays only when they hold most of it.
function rhythm(hours, firstDay) {
    let total = 0
    let weekend = 0
    for (let d = 0; d < 7; d++) {
        for (let h = 0; h < 24; h++) {
            const s = hours[d * 24 + h] || 0
            total += s
            if (d >= 5)
                weekend += s
        }
    }
    if (total < 3600)
        return ""
    // Weekends are two days of seven: more than half the play on them is a lot.
    const days = weekend / total > 0.5 ? "weekend" : weekend / total < 0.15 ? "weekday" : ""
    const parts = [
        { from: 5, to: 12, name: "mornings" },
        { from: 12, to: 17, name: "afternoons" },
        { from: 17, to: 22, name: "evenings" },
        { from: 22, to: 29, name: "nights" }
    ]
    const byPart = [0, 0, 0, 0]
    let inDays = 0
    for (let d = 0; d < 7; d++) {
        if ((days === "weekend" && d < 5) || (days === "weekday" && d >= 5))
            continue
        for (let h = 0; h < 24; h++) {
            const s = hours[d * 24 + h] || 0
            inDays += s
            const hour = h < 5 ? h + 24 : h
            for (let p = 0; p < 4; p++) {
                if (hour >= parts[p].from && hour < parts[p].to)
                    byPart[p] += s
            }
        }
    }
    let best = 0
    for (let p = 1; p < 4; p++) {
        if (byPart[p] > byPart[best])
            best = p
    }
    const name = byPart[best] / Math.max(1, inDays) >= 0.5 ? parts[best].name : ""
    const key = (days.length > 0 ? days + " " : "") + name
    switch (key) {
    case "weekend mornings": return qsTr("Mostly weekend mornings")
    case "weekend afternoons": return qsTr("Mostly weekend afternoons")
    case "weekend evenings": return qsTr("Mostly weekend evenings")
    case "weekend nights": return qsTr("Mostly weekend nights")
    case "weekday mornings": return qsTr("Mostly weekday mornings")
    case "weekday afternoons": return qsTr("Mostly weekday afternoons")
    case "weekday evenings": return qsTr("Mostly weekday evenings")
    case "weekday nights": return qsTr("Mostly weekday nights")
    case "weekend ": return qsTr("Mostly on weekends")
    case "weekday ": return qsTr("Mostly on weekdays")
    case "mornings": return qsTr("Mostly in the morning")
    case "afternoons": return qsTr("Mostly in the afternoon")
    case "evenings": return qsTr("Mostly in the evening")
    case "nights": return qsTr("Mostly at night")
    // No part of the week holds most of it: nothing to say that would be true.
    default: return ""
    }
}

function hourLabel(h) {
    const d = new Date(2026, 0, 1, h, 0, 0)
    return d.toLocaleTimeString(Qt.locale(), "h AP").replace(":00", "")
}

// Whether Portal's helper can count servers in a version of Minecraft: from 1.19 on, so also the
// snapshots from 2022 and the year-numbered versions (26.1). Null when the version says nothing.
function helperVersion(version) {
    const v = String(version || "")
    const release = /^(\d+)\.(\d+)/.exec(v)
    if (release) {
        const major = Number(release[1])
        return major === 1 ? Number(release[2]) >= 19 : major >= 22
    }
    const snapshot = /^(\d\d)w\d\d/.exec(v)
    if (snapshot)
        return Number(snapshot[1]) >= 22
    return null
}

// What counts the servers, said once, for the worlds and servers panel. The worlds are the game's
// own files on this PC; a server keeps its numbers to itself, so Portal's helper (the stats agent)
// writes them down, and only where it goes in: the player's statistics on ("Keep my play statistics"),
// the instance not set to start without it, Minecraft 1.19 or newer on vanilla, Fabric, Forge or
// NeoForge (Quilt is not proven). Realms are never counted yet (the agent leaves them out).
// `inst` is null for every instance together. Gives { text, action }: action is "" or what fixes it,
// "agent" (the instance's setting) or "account" (Settings, Portal account).
function serverReach(inst, agentOff, account) {
    if (!account.available)
        return { text: qsTr("Servers are not counted in this version of Portal."), action: "" }
    if (inst) {
        const loader = String(inst.loader || "").toLowerCase()
        const version = helperVersion(inst.mcVersion)
        if (version === false)
            return { text: qsTr("Servers are counted from Minecraft 1.19, so not in this instance."), action: "" }
        if (loader === "quilt")
            return { text: qsTr("Servers may not be counted with Quilt yet."), action: "" }
        if (loader.length > 0 && ["vanilla", "fabric", "forge", "neoforge"].indexOf(loader) < 0)
            return { text: qsTr("Servers may not be counted with %1.").arg(inst.loader), action: "" }
        if (agentOff)
            return { text: qsTr("Servers are not counted: this instance starts without the Portal agent."), action: "agent" }
    }
    if (!account.signedIn)
        return { text: qsTr("Servers are counted with a Portal account that keeps your play statistics."), action: "account" }
    if (!account.keeps)
        return { text: qsTr("Servers are counted while Keep my play statistics is on."), action: "account" }
    // Only for the account's own player: a game started with another Minecraft account is not counted.
    const who = account.player && account.player.length > 0 ? account.player : ""
    if (inst)
        return { text: who.length > 0 ? qsTr("Servers are counted by Portal's helper while you play as %1. Realms are not counted yet.").arg(who)
                                      : qsTr("Servers are counted by Portal's helper. Realms are not counted yet."), action: "" }
    return { text: who.length > 0 ? qsTr("Servers are counted by Portal's helper while you play as %1, in Minecraft 1.19 and newer on vanilla, Fabric, Forge and NeoForge. Realms are not counted yet.").arg(who)
                                  : qsTr("Servers are counted by Portal's helper in Minecraft 1.19 and newer, on vanilla, Fabric, Forge and NeoForge. Realms are not counted yet."), action: "" }
}

// What a row of figures says to a screen reader from its one focus stop: each figure's own words, from the
// `spoken` each one keeps (an attached Accessible name cannot be read from here).
function figuresSaid(items) {
    const out = []
    for (const item of items || []) {
        if (item && item.visible !== false && typeof item.spoken === "string" && item.spoken.trim().length > 0)
            out.push(item.spoken)
    }
    return out.join(". ")
}
