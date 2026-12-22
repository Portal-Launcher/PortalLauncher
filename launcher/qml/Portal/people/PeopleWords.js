.pragma library

// How a life in Minecraft is said: what a player is good at in sizes a person can picture, the firsts, the badges.

function whole(n) {
    return Math.round(n || 0).toLocaleString(Qt.locale(), "f", 0)
}

function short(n) {
    if (n >= 1e9)
        return qsTr("%1 billion").arg((Math.round(n / 1e8) / 10).toLocaleString(Qt.locale(), "f", 1))
    if (n >= 1e6)
        return qsTr("%1 million").arg((Math.round(n / 1e5) / 10).toLocaleString(Qt.locale(), "f", 1))
    return whole(n)
}

function hours(seconds) {
    const h = (seconds || 0) / 3600
    return h >= 10 ? whole(Math.floor(h)) : (Math.floor(h * 10) / 10).toLocaleString(Qt.locale(), "f", h >= 1 && h % 1 < 0.1 ? 0 : 1)
}

function hoursLong(seconds) {
    const h = Math.floor((seconds || 0) / 3600)
    return h < 1 ? qsTr("Under an hour") : h === 1 ? qsTr("1 hour") : qsTr("%1 hours").arg(whole(h))
}

function month(ms) {
    return new Date(ms).toLocaleDateString(Qt.locale(), "MMMM yyyy")
}

function day(ms) {
    return new Date(ms).toLocaleDateString(Qt.locale(), "MMM d, yyyy")
}

// Roads people know, in kilometres. A distance is said with the longest one it covers.
const roads = [
    { km: 42.195, one: QT_TR_NOOP("A marathon"), many: QT_TR_NOOP("%1 marathons") },
    { km: 344, one: QT_TR_NOOP("From London to Paris"), back: QT_TR_NOOP("From London to Paris and back"), many: "" },
    { km: 878, one: QT_TR_NOOP("From Paris to Berlin"), many: "" },
    { km: 1184, one: QT_TR_NOOP("From Berlin to Rome"), many: "" },
    { km: 3940, one: QT_TR_NOOP("From New York to Los Angeles"), many: QT_TR_NOOP("%1 times from New York to Los Angeles") },
    { km: 9560, one: QT_TR_NOOP("From London to Tokyo"), back: QT_TR_NOOP("From London to Tokyo and back"), many: "" },
    { km: 40075, one: QT_TR_NOOP("Once around the Earth"), many: QT_TR_NOOP("%1 times around the Earth") },
    { km: 384400, one: QT_TR_NOOP("From here to the Moon"), many: QT_TR_NOOP("%1 times to the Moon") }
]

function road(km) {
    let best = null
    for (const r of roads) {
        if (km >= r.km * 0.97)
            best = r
    }
    if (!best)
        return km >= 1 ? qsTr("%1 km").arg(whole(km)) : ""
    const n = km / best.km
    if (n >= 1.9 && best.back)
        return qsTr(best.back)
    if (n >= 1.9 && best.many)
        return qsTr(best.many).arg(n < 10 ? (Math.round(n * 10) / 10).toLocaleString(Qt.locale(), "f", Math.round(n * 10) % 10 === 0 ? 0 : 1) : whole(n))
    return qsTr(best.one)
}

// The things a profile can show, in the order they win a tie. `number` is the count as it is written, `like` what
// that much is like. n comes in the game's own unit.
const traits = {
    mined: { icon: "pickaxe", label: QT_TR_NOOP("blocks mined"), like: n => n >= 100000 ? qsTr("A tunnel you could walk %1 km through").arg(whole(n / 2000)) : n >= 3456 ? qsTr("%1 double chests, full to the lid").arg(whole(n / 3456)) : "" },
    placed: { icon: "blocks", label: QT_TR_NOOP("blocks placed"), like: n => n >= 2600000 ? qsTr("More than the Great Pyramid") : n >= 30000 ? qsTr("A wall three high, %1 km long").arg(whole(n / 3000)) : n >= 3456 ? qsTr("%1 double chests, emptied").arg(whole(n / 3456)) : "" },
    crafted: { icon: "hammer", label: QT_TR_NOOP("things made by hand"), like: () => "" },
    walked: { icon: "footprints", unit: "cm", label: QT_TR_NOOP("on foot") },
    flown: { icon: "feather", unit: "cm", label: QT_TR_NOOP("on wings") },
    sailed: { icon: "sailboat", unit: "cm", label: QT_TR_NOOP("by boat") },
    ridden: { icon: "train-track", unit: "cm", label: QT_TR_NOOP("on rails and hooves") },
    swum: { icon: "waves", unit: "cm", label: QT_TR_NOOP("under water") },
    killed: { icon: "swords", label: QT_TR_NOOP("monsters beaten"), like: () => "" },
    fished: { icon: "fish", label: QT_TR_NOOP("fish landed"), like: n => n >= 3456 ? qsTr("%1 double chests of them").arg((Math.round(n / 345.6) / 10).toLocaleString(Qt.locale(), "f", 1)) : "" },
    bred: { icon: "heart", label: QT_TR_NOOP("animals raised"), like: () => "" },
    traded: { icon: "gem", label: QT_TR_NOOP("deals with villagers"), like: () => "" },
    enchanted: { icon: "sparkles", label: QT_TR_NOOP("things enchanted"), like: () => "" },
    slept: { icon: "bed", label: QT_TR_NOOP("nights slept through"), like: () => "" },
    jumped: { icon: "chevrons-up", label: QT_TR_NOOP("jumps"), like: n => n * 1.25 >= 8849 ? qsTr("Everest, climbed %1 times").arg(whole(n * 1.25 / 8849)) : "" },
    raids: { icon: "flag", label: QT_TR_NOOP("villages defended"), like: () => "" },
    advancements: { icon: "trophy", label: QT_TR_NOOP("advancements"), like: () => "" },
    deaths: { icon: "skull", label: QT_TR_NOOP("times back on their feet"), like: () => "" }
}

// { icon, number, label, like } of one thing, or null when this Portal does not know it.
function trait(key, n) {
    const known = traits[key]
    if (!known || !(n > 0))
        return null
    if (known.unit === "cm") {
        const km = n / 100000
        return { icon: known.icon, number: km >= 10 ? qsTr("%1 km").arg(whole(km)) : qsTr("%1 km").arg((Math.round(km * 10) / 10).toLocaleString(Qt.locale(), "f", 1)), label: qsTr(known.label), like: km >= 42 ? road(km) : "" }
    }
    return { icon: known.icon, number: short(n), label: qsTr(known.label), like: known.like(n) }
}

const firsts = {
    world: { icon: "sprout", label: QT_TR_NOOP("First world") },
    diamonds: { icon: "gem", label: QT_TR_NOOP("First diamonds") },
    nether: { icon: "flame", label: QT_TR_NOOP("First steps in the Nether") },
    end: { icon: "eye", label: QT_TR_NOOP("First look at the End") },
    dragon: { icon: "swords", label: QT_TR_NOOP("First dragon beaten") },
    elytra: { icon: "feather", label: QT_TR_NOOP("First flight") },
    wither: { icon: "skull", label: QT_TR_NOOP("First Wither beaten") },
    beacon: { icon: "lightbulb", label: QT_TR_NOOP("First beacon lit") },
    netherite: { icon: "shield", label: QT_TR_NOOP("First netherite") }
}

function first(key) {
    const known = firsts[key]
    return known ? { icon: known.icon, label: qsTr(known.label) } : null
}

// Badges by the name the service gives them. One this Portal does not know yet still shows, by a plain mark.
const badges = {
    staff: { name: QT_TR_NOOP("Portal staff"), says: QT_TR_NOOP("Works on Portal. Only Portal itself can give this, and it can't be hidden."), since: QT_TR_NOOP("On the team since %1") },
    early: { name: QT_TR_NOOP("Early supporter"), says: QT_TR_NOOP("Was here before almost anybody else. No longer given out once that time is over."), since: QT_TR_NOOP("Here since %1") }
}

function badge(id) {
    const known = badges[id]
    return known ? { name: qsTr(known.name), says: qsTr(known.says), since: qsTr(known.since), known: true }
                 : { name: qsTr("A badge"), says: qsTr("Update Portal to see what this one is."), since: qsTr("Since %1"), known: false }
}

// A day, for what is only known by the day: "today", "yesterday", "3 days ago", then the date.
function dayAgo(at) {
    const day = d => new Date(d.getFullYear(), d.getMonth(), d.getDate()).getTime()
    const days = Math.round((day(new Date()) - day(new Date(at))) / 86400000)
    if (days <= 0)
        return qsTr("today")
    if (days === 1)
        return qsTr("yesterday")
    return days < 14 ? qsTr("%1 days ago").arg(days) : qsTr("on %1").arg(new Date(at).toLocaleDateString(Qt.locale(), Locale.ShortFormat))
}
