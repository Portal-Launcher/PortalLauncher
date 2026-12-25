.pragma library
.import "../BigNumbers.js" as BigNumbers
.import "../Dates.js" as Dates

// How a life in Minecraft is said: what a player is good at in sizes a person can picture, the firsts, the badges.

function whole(n) {
    return Math.round(n || 0).toLocaleString(Qt.locale(), "f", 0)
}

function short(n) {
    return n >= 1e6 ? BigNumbers.whole(n) : whole(n)
}

function hours(seconds) {
    const h = (seconds || 0) / 3600
    return h >= 10 ? whole(Math.floor(h)) : (Math.floor(h * 10) / 10).toLocaleString(Qt.locale(), "f", h >= 1 && h % 1 < 0.1 ? 0 : 1)
}

function hoursLong(seconds) {
    const h = Math.floor((seconds || 0) / 3600)
    return h < 1 ? qsTr("Under an hour") : h === 1 ? qsTr("1 hour") : qsTr("%1 hours").arg(whole(h))
}

// What is only known by the day or the month comes as midnight in UTC, and is that day everywhere: west of it, the
// first of December would be November.
function dated(ms) {
    const at = new Date(ms)
    return ms % 86400000 === 0 ? new Date(at.getUTCFullYear(), at.getUTCMonth(), at.getUTCDate(), 12) : at
}

function month(ms) {
    return Dates.say(dated(ms), "monthYear")
}

function day(ms) {
    return Dates.say(dated(ms), "dayYear")
}

// Roads people know, in kilometres. A distance is said with the longest one it covers that is not on the page yet.
const roads = [
    { km: 42.195, one: QT_TR_NOOP("A marathon"), many: QT_TR_NOOP("%1 marathons") },
    { km: 344, one: QT_TR_NOOP("From London to Paris"), back: QT_TR_NOOP("From London to Paris and back"), past: QT_TR_NOOP("Farther than from London to Paris"), many: QT_TR_NOOP("%1 times from London to Paris") },
    { km: 878, one: QT_TR_NOOP("From Paris to Berlin"), back: QT_TR_NOOP("From Paris to Berlin and back"), past: QT_TR_NOOP("Farther than from Paris to Berlin"), many: QT_TR_NOOP("%1 times from Paris to Berlin") },
    { km: 1184, one: QT_TR_NOOP("From Berlin to Rome"), back: QT_TR_NOOP("From Berlin to Rome and back"), past: QT_TR_NOOP("Farther than from Berlin to Rome"), many: QT_TR_NOOP("%1 times from Berlin to Rome") },
    { km: 3940, one: QT_TR_NOOP("From New York to Los Angeles"), back: QT_TR_NOOP("From New York to Los Angeles and back"), past: QT_TR_NOOP("Farther than from New York to Los Angeles"), many: QT_TR_NOOP("%1 times from New York to Los Angeles") },
    { km: 9560, one: QT_TR_NOOP("From London to Tokyo"), back: QT_TR_NOOP("From London to Tokyo and back"), past: QT_TR_NOOP("Farther than from London to Tokyo"), many: QT_TR_NOOP("%1 times from London to Tokyo") },
    { km: 40075, one: QT_TR_NOOP("Once around the Earth"), many: QT_TR_NOOP("%1 times around the Earth") },
    { km: 384400, one: QT_TR_NOOP("From here to the Moon"), back: QT_TR_NOOP("To the Moon and back"), past: QT_TR_NOOP("Farther than from here to the Moon"), many: QT_TR_NOOP("%1 times to the Moon") }
]

// `used`: the roads the page has already named, so two distances never say the same one.
function road(km, used) {
    for (let i = roads.length - 1; i >= 0; i--) {
        const r = roads[i]
        const n = km / r.km
        if (n < 0.97 || used && used[i])
            continue
        const times = () => n < 10 ? (Math.round(n * 10) / 10).toLocaleString(Qt.locale(), "f", Math.round(n * 10) % 10 === 0 ? 0 : 1) : whole(n)
        // About that far is that far, and so is there and back. Anything else says that it is more, or how many times.
        const said = n < 1.15 ? qsTr(r.one) : n < 1.9 && r.past ? qsTr(r.past) : r.back && n >= 1.9 && n < 2.2 ? qsTr(r.back) : qsTr(r.many).arg(times())
        if (used)
            used[i] = true
        return said
    }
    return ""
}

// Hours said so that they add up: how many Portal timed, and how many are from counters and worlds that were there
// before it or came from somewhere else. Null when there is no such split worth saying; rounded hours never add up
// exactly.
function split(life, rough) {
    const years = Object.values(life.years || {})
    if (years.length === 0)
        return null
    const dated = Math.floor(years.reduce((sum, s) => sum + s, 0) / 3600)
    const before = Math.floor(life.total / 3600) - dated
    return dated >= 1 && before >= Math.max(1, life.total / 3600 * (rough ? 0.1 : 0.01)) ? { dated: dated * 3600, before: before * 3600 } : null
}

// The things a profile can show, in the order they win a tie. `number` is the count as it is written, `like` what
// that much is like. n comes in the game's own unit.
const traits = {
    mined: { icon: "pickaxe", label: QT_TR_NOOP("blocks mined"), like: n => n >= 100000 ? qsTr("A tunnel %1 km long").arg(whole(n / 2000)) : n >= 3456 ? qsTr("%1 full double chests").arg(whole(n / 3456)) : "" },
    placed: { icon: "blocks", label: QT_TR_NOOP("blocks placed"), like: n => n >= 2600000 ? qsTr("More than the Great Pyramid") : n >= 30000 ? qsTr("A wall three high, %1 km long").arg(whole(n / 3000)) : n >= 3456 ? qsTr("%1 double chests of blocks").arg(whole(n / 3456)) : "" },
    crafted: { icon: "hammer", label: QT_TR_NOOP("items crafted"), like: () => "" },
    walked: { icon: "footprints", unit: "cm", label: QT_TR_NOOP("on foot") },
    flown: { icon: "feather", unit: "cm", label: QT_TR_NOOP("with elytra") },
    sailed: { icon: "sailboat", unit: "cm", label: QT_TR_NOOP("by boat") },
    ridden: { icon: "train-track", unit: "cm", label: QT_TR_NOOP("riding") },
    swum: { icon: "waves", unit: "cm", label: QT_TR_NOOP("swimming") },
    killed: { icon: "swords", label: QT_TR_NOOP("monsters killed"), like: () => "" },
    fished: { icon: "fish", label: QT_TR_NOOP("fish caught"), like: n => n >= 3456 ? qsTr("%1 double chests of fish").arg((Math.round(n / 345.6) / 10).toLocaleString(Qt.locale(), "f", 1)) : "" },
    bred: { icon: "heart", label: QT_TR_NOOP("animals bred"), like: () => "" },
    traded: { icon: "gem", label: QT_TR_NOOP("villager trades"), like: () => "" },
    enchanted: { icon: "sparkles", label: QT_TR_NOOP("items enchanted"), like: () => "" },
    slept: { icon: "bed", label: QT_TR_NOOP("nights slept through"), like: () => "" },
    jumped: { icon: "chevrons-up", label: QT_TR_NOOP("jumps"), like: n => n * 1.25 >= 8849 ? qsTr("Everest, climbed %1 times").arg(whole(n * 1.25 / 8849)) : "" },
    raids: { icon: "flag", label: QT_TR_NOOP("raids won"), like: () => "" },
    advancements: { icon: "trophy", label: QT_TR_NOOP("advancements"), like: () => "" },
    deaths: { icon: "skull", label: QT_TR_NOOP("deaths"), like: () => "" }
}

// { icon, number, label, like } of one thing, or null when this Portal does not know it.
function trait(key, n, used) {
    const known = traits[key]
    if (!known || !(n > 0))
        return null
    if (known.unit === "cm") {
        const km = n / 100000
        return { icon: known.icon, number: km >= 10 ? qsTr("%1 km").arg(whole(km)) : qsTr("%1 km").arg((Math.round(km * 10) / 10).toLocaleString(Qt.locale(), "f", 1)), label: qsTr(known.label), like: km >= 42 ? road(km, used) : "" }
    }
    return { icon: known.icon, number: short(n), label: qsTr(known.label), like: known.like(n) }
}

const firsts = {
    world: { label: QT_TR_NOOP("First world") },
    diamonds: { label: QT_TR_NOOP("First diamonds") },
    nether: { label: QT_TR_NOOP("First Nether trip") },
    end: { label: QT_TR_NOOP("First End trip") },
    dragon: { label: QT_TR_NOOP("First dragon") },
    elytra: { label: QT_TR_NOOP("First flight") },
    wither: { label: QT_TR_NOOP("First Wither") },
    beacon: { label: QT_TR_NOOP("First beacon") },
    netherite: { label: QT_TR_NOOP("First netherite") }
}

function first(key) {
    const known = firsts[key]
    return known ? { label: qsTr(known.label) } : null
}

// Every badge there is, in the order they are shown, by the name the service gives it. `by` is who gives it: "team" the
// Portal team, "date" a day in the calendar, "self" the player, by asking for it; `off` ones are not given at the moment:
// nobody has one, the list leaves them out, and their words and models wait here.
const badges = {
    staff: { by: "staff", name: QT_TR_NOOP("Portal staff"), says: QT_TR_NOOP("Works on Portal."), since: QT_TR_NOOP("On the team since %1"),
             how: QT_TR_NOOP("Only for the people who make Portal. It always shows, so nobody can pretend to be one.") },
    early: { by: "date", name: QT_TR_NOOP("Early supporter"), says: QT_TR_NOOP("One of the first players on Portal."), since: QT_TR_NOOP("Here since %1"),
             how: QT_TR_NOOP("For the first players to join Portal. Only available for a limited time.") },
    years: { by: "date", off: true, name: QT_TR_NOOP("Years on Portal"), says: QT_TR_NOOP("For every year on Portal."), since: QT_TR_NOOP("Reached in %1"),
             how: QT_TR_NOOP("Given automatically after a year on Portal, and updated every year.") },
    creator: { by: "self", name: QT_TR_NOOP("Creator"), says: QT_TR_NOOP("Makes mods or packs that other people play."), since: QT_TR_NOOP("Creator since %1"),
               how: QT_TR_NOOP("Have a mod or a pack on Modrinth with more than 10,000 downloads, connect that account, and press Check.") },
    christmas: { by: "date", name: QT_TR_NOOP("Christmas 2026"), says: QT_TR_NOOP("Opened Portal on Christmas Day 2026."), since: QT_TR_NOOP("Since %1"),
                 how: QT_TR_NOOP("For everyone who opened Portal on December 25, 2026.") },
    maker: { by: "team", name: QT_TR_NOOP("Contributor"), says: QT_TR_NOOP("Made a part of Portal: code, art or words."), since: QT_TR_NOOP("Since %1"),
             how: QT_TR_NOOP("Make something that becomes a part of Portal.") },
    guide: { by: "team", name: QT_TR_NOOP("Curator"), says: QT_TR_NOOP("Makes collections for Discover."), since: QT_TR_NOOP("Since %1"),
             how: QT_TR_NOOP("Given by the Portal team. Curators can make collections on Portal's website.") },
    bugs: { by: "team", name: QT_TR_NOOP("Bug hunter"), says: QT_TR_NOOP("Found a bug and helped get it fixed."), since: QT_TR_NOOP("Since %1"),
            how: QT_TR_NOOP("Report a bug and help get it fixed.") },
    words: { by: "team", name: QT_TR_NOOP("Translator"), says: QT_TR_NOOP("Helped translate Portal."), since: QT_TR_NOOP("Since %1"),
             how: QT_TR_NOOP("Translate Portal, or make a translation better.") },
    tester: { by: "team", name: QT_TR_NOOP("Tester"), says: QT_TR_NOOP("Tries new versions of Portal before everybody else."), since: QT_TR_NOOP("Since %1"),
              how: QT_TR_NOOP("Help test Portal. With this badge you can choose early versions in Settings.") },
    lock: { by: "team", name: QT_TR_NOOP("Locksmith"), says: QT_TR_NOOP("Found a security problem and reported it privately."), since: QT_TR_NOOP("Since %1"),
            how: QT_TR_NOOP("Find a security problem in Portal and report it only to the Portal team.") }
}
const badgeIds = Object.keys(badges).filter(id => !badges[id].off)
const badgesShown = 5

// { name, says, how, since, by, known }. One this Portal does not know yet still shows, by a plain mark. `n`: of
// the years, how many.
function badge(id, n) {
    const known = badges[id]
    if (!known)
        return { name: qsTr("A badge"), says: qsTr("Update Portal to see what this one is."), how: "", since: qsTr("Since %1"), by: "", known: false }
    const years = id === "years" && n > 0
    return { name: years ? (n === 1 ? qsTr("1 year on Portal") : qsTr("%Ln years on Portal", "", n)) : qsTr(known.name),
             says: years ? qsTr("One candle for every year.") : qsTr(known.says),
             how: qsTr(known.how), since: qsTr(known.since), by: known.by, known: true }
}

// Whether a badge can be had, in two or three words. `until`: accounts made before then have the one for being early.
function badgeGiven(id, until) {
    const known = badges[id]
    if (!known)
        return ""
    if (id === "staff")
        return qsTr("Portal team only")
    if (id === "early")
        return until > 0 && until <= Date.now() ? qsTr("No longer given") : qsTr("For now")
    // Midnight in New York after that day, by which the service gave it.
    if (id === "christmas" && Date.now() >= Date.UTC(2026, 11, 26, 5))
        return qsTr("No longer given")
    return known.by === "team" ? qsTr("Given by the Portal team") : known.by === "self" ? qsTr("Ask for it here") : qsTr("Given automatically")
}

// When somebody joined Minecraft and Portal: { minecraft, portal }, each a sentence or "".
function joined(minecraft, portal) {
    return { minecraft: minecraft > 0 ? qsTr("Playing since %1").arg(month(minecraft)) : "",
             portal: portal > 0 ? qsTr("On Portal since %1").arg(month(portal)) : "" }
}

// A day, for what is only known by the day: "today", "yesterday", "3 days ago", then the date.
function dayAgo(at) {
    const day = d => new Date(d.getFullYear(), d.getMonth(), d.getDate()).getTime()
    const days = Math.round((day(new Date()) - day(dated(at))) / 86400000)
    if (days <= 0)
        return qsTr("today")
    if (days === 1)
        return qsTr("yesterday")
    return days < 14 ? qsTr("%1 days ago").arg(days) : qsTr("on %1").arg(dated(at).toLocaleDateString(Qt.locale(), Qt.locale().dateFormat(1)))
}

// The same at the start of a line.
function lately(at) {
    const said = dayAgo(at)
    return said.charAt(0).toUpperCase() + said.slice(1)
}
