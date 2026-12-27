.pragma library
.import "PeopleWords.js" as PeopleWords

// Two players' numbers, one against the other: every count either of them has, in full or for each hour played, the
// firsts by who was there first, and the hours year by year. What a side does not show is null, which is not nought.

// The counts by what they are about, those the two figures have something to do for first.
const groups = [
    { name: QT_TR_NOOP("Travel"), keys: ["flown", "walked", "sailed", "ridden", "swum", "jumped"] },
    { name: QT_TR_NOOP("Building"), keys: ["mined", "placed", "crafted", "enchanted"] },
    { name: QT_TR_NOOP("Adventure"), keys: ["killed", "raids", "fished", "bred", "traded", "slept", "advancements", "deaths"] }
]
// `rare`: too seldom to say by the hour, so by a hundred of them. `of`: what more of it is, more, farther, longer or more often. The two sentences end in that: "twice as far".
const counts = {
    flown: { name: QT_TR_NOOP("Flying with elytra"), of: "far", act: "wings", you: QT_TR_NOOP("You flew %1."), they: QT_TR_NOOP("%1 flew %2.") },
    walked: { name: QT_TR_NOOP("Walking"), of: "far", act: "walk", you: QT_TR_NOOP("You walked %1."), they: QT_TR_NOOP("%1 walked %2.") },
    sailed: { name: QT_TR_NOOP("By boat"), of: "far", act: "sit", you: QT_TR_NOOP("You sailed %1."), they: QT_TR_NOOP("%1 sailed %2.") },
    ridden: { name: QT_TR_NOOP("Riding"), of: "far", act: "sit", you: QT_TR_NOOP("You rode %1."), they: QT_TR_NOOP("%1 rode %2.") },
    swum: { name: QT_TR_NOOP("Swimming"), of: "far", you: QT_TR_NOOP("You swam %1."), they: QT_TR_NOOP("%1 swam %2.") },
    jumped: { name: QT_TR_NOOP("Jumps"), of: "often", act: "jump", you: QT_TR_NOOP("You jumped %1."), they: QT_TR_NOOP("%1 jumped %2.") },
    mined: { name: QT_TR_NOOP("Blocks mined"), you: QT_TR_NOOP("You mined %1."), they: QT_TR_NOOP("%1 mined %2.") },
    placed: { name: QT_TR_NOOP("Blocks placed"), you: QT_TR_NOOP("You placed %1."), they: QT_TR_NOOP("%1 placed %2.") },
    crafted: { name: QT_TR_NOOP("Items crafted"), you: QT_TR_NOOP("You made %1."), they: QT_TR_NOOP("%1 made %2.") },
    enchanted: { name: QT_TR_NOOP("Items enchanted"), you: QT_TR_NOOP("You enchanted %1."), they: QT_TR_NOOP("%1 enchanted %2.") },
    killed: { name: QT_TR_NOOP("Monsters killed"), you: QT_TR_NOOP("You killed %1."), they: QT_TR_NOOP("%1 killed %2.") },
    raids: { name: QT_TR_NOOP("Raids won"), rare: true, you: QT_TR_NOOP("You won %1."), they: QT_TR_NOOP("%1 won %2.") },
    fished: { name: QT_TR_NOOP("Fish caught"), you: QT_TR_NOOP("You caught %1."), they: QT_TR_NOOP("%1 caught %2.") },
    bred: { name: QT_TR_NOOP("Animals bred"), you: QT_TR_NOOP("You bred %1."), they: QT_TR_NOOP("%1 bred %2.") },
    traded: { name: QT_TR_NOOP("Villager trades"), you: QT_TR_NOOP("You made %1 trades."), they: QT_TR_NOOP("%1 made %2 trades.") },
    slept: { name: QT_TR_NOOP("Nights slept"), rare: true, you: QT_TR_NOOP("You slept through %1."), they: QT_TR_NOOP("%1 slept through %2.") },
    advancements: { name: QT_TR_NOOP("Advancements"), rare: true, you: QT_TR_NOOP("You earned %1."), they: QT_TR_NOOP("%1 earned %2.") },
    // Nobody is ahead in this one.
    deaths: { name: QT_TR_NOOP("Deaths"), of: "often", even: true, rare: true, you: QT_TR_NOOP("You died %1."), they: QT_TR_NOOP("%1 died %2.") },
    hours: { of: "long", you: QT_TR_NOOP("You have played %1."), they: QT_TR_NOOP("%1 has played %2.") }
}
// Closer than this is as good as the same: neither is ahead.
const kClose = 1.03
const firstKeys = ["world", "diamonds", "nether", "end", "dragon", "elytra", "wither", "beacon", "netherite"]

// One player's counts as a profile writes them: [{ name, counts: [{ key, icon, number, label, like }] }].
function countsOf(stats) {
    const used = {}
    return groups.map(group => ({ name: qsTr(group.name), counts: group.keys.map(key => {
        const one = PeopleWords.trait(key, stats[key] || 0, used)
        return one ? { key: key, icon: one.icon, number: one.number, label: one.label, like: one.like } : null
    }).filter(one => one !== null) })).filter(group => group.counts.length > 0)
}

function packsOfBoth(a, b) {
    const theirs = {}
    for (const pack of b.packs || [])
        theirs[pack.key] = true
    return (a.packs || []).filter(pack => theirs[pack.key]).map(pack => pack.key)
}

// One side as far as it is shown: { seconds, stats }, each null when it is not, and how long the counts took.
function part(side, pack) {
    const from = pack ? (side.packs || []).find(p => p.key === pack) || {} : side
    const seconds = pack ? from.seconds : from.hours && from.hours.total
    const time = (pack ? from : from.hours) || {}
    return { seconds: seconds > 0 ? seconds : null, counted: time.counted || 0, built: time.built || 0, stats: from.stats && Object.keys(from.stats).length > 0 ? from.stats : null }
}

// Both as they are written, with as many decimals as the smaller one needs: whole in the headline, short in a row.
function pair(a, b, way, each, full) {
    const about = [a, b].filter(n => n > 0).map(n => way ? n / 100000 : n)
    const least = Math.min(...about.filter(n => !way || n >= 1))
    const digits = !isFinite(least) || least >= (each ? 100 : 10) ? 0 : each ? (least < 1 ? 2 : 1) : way ? 1 : 0
    return [a, b].map(n => {
        if (n === null)
            return ""
        // By the hour a way can be shorter than a kilometre.
        if (way && each && n > 0 && n < 100000)
            return qsTr("%1 m").arg(PeopleWords.whole(n / 100))
        const km = way ? n / 100000 : n
        const number = !full && km >= 1e6 ? PeopleWords.short(km) : km.toLocaleString(Qt.locale(), "f", km > 0 ? digits : 0)
        return way ? qsTr("%1 km").arg(number) : number
    })
}

// Who has more: "me", "them", or "" when it is as good as even or only one of the two is shown.
function ahead(a, b) {
    return a === null || b === null || Math.max(a, b) <= Math.min(a, b) * kClose ? "" : a > b ? "me" : "them"
}

// How far ahead, from -1 (you, by four times or more) over 0 (even) to 1 (them): doubling counts the same everywhere.
function lean(r) {
    if (!r || !r.lead)
        return 0
    const by = r.kind === "first" ? 1 : Math.min(1, Math.log((Math.max(r.me, r.them)) / Math.max(Math.min(r.me, r.them), 1e-9)) / Math.log(4))
    return r.lead === "me" ? -by : by
}

function row(key, name, a, b, more) {
    const out = Object.assign({ key: key, name: name, me: a, them: b, way: false, each: false, even: false, act: "", kind: "count" }, more)
    const hours = n => n === null ? "" : n < 360 ? "0" : PeopleWords.hours(n)
    const write = full => out.kind === "hours" ? [hours(a), hours(b)] : pair(a, b, out.way, out.each, full);
    [out.mine, out.theirs] = write(false);
    [out.mineFull, out.theirsFull] = write(true)
    // What reads the same is the same.
    out.lead = out.even || out.mineFull === out.theirsFull ? "" : ahead(a, b)
    out.most = Math.max(a || 0, b || 0)
    return out
}

// Whether what one hour brings can be said for both.
function perHour(me, them, pack) {
    const [a, b] = [part(me, pack), part(them, pack)]
    return a.stats !== null && b.stats !== null && a.built >= 3600 && b.built >= 3600
}

// [{ name, rows }], first the hours by themselves.
function chapters(me, them, pack, each) {
    const a = part(me, pack)
    const b = part(them, pack)
    const out = []
    if (a.seconds !== null || b.seconds !== null)
        out.push({ name: "", rows: [row("hours", pack ? qsTr("Hours in this pack") : qsTr("Hours of Minecraft"), a.seconds, b.seconds, { kind: "hours" })] })
    // Building is counted in creative as well, and by that time.
    const took = (side, key) => key === "placed" ? side.built : side.counted
    const of = (side, key) => side.stats === null ? null : each ? (side.stats[key] || 0) / (took(side, key) / 3600) * (counts[key].rare ? 100 : 1) : side.stats[key] || 0
    for (const group of groups) {
        const rows = group.keys.filter(key => (a.stats && a.stats[key] > 0) || (b.stats && b.stats[key] > 0))
            .filter(key => !each || (took(a, key) >= 3600 && took(b, key) >= 3600))
            .map(key => row(key, each && counts[key].rare ? qsTr("%1 in 100 hours").arg(qsTr(counts[key].name)) : qsTr(counts[key].name), of(a, key), of(b, key), {
                rare: counts[key].rare === true, way: counts[key].of === "far", act: counts[key].act || "", even: counts[key].even === true, each: each }))
            // Next to nothing for both is not worth a row.
            .filter(r => !each || r.most >= (r.way ? 1000 : r.rare ? 1 : 0.05))
        if (rows.length > 0)
            out.push({ name: qsTr(group.name), rows: rows })
    }
    if (pack)
        return out

    const when = side => {
        const known = {}
        for (const one of side.firsts || [])
            known[one.key] = one.at
        return known
    }
    const mine = when(me)
    const theirs = when(them)
    const firsts = firstKeys.filter(key => mine[key] && theirs[key]).map(key => {
        const m = mine[key]
        const t = theirs[key]
        const same = PeopleWords.day(m) === PeopleWords.day(t)
        return { key: "first-" + key, first: key, kind: "first", name: PeopleWords.first(key).label, me: m, them: t, act: key === "elytra" ? "wings" : "", most: 0,
                 mine: PeopleWords.day(m), theirs: PeopleWords.day(t), mineFull: PeopleWords.day(m), theirsFull: PeopleWords.day(t), lead: same ? "" : m < t ? "me" : "them" }
    }).sort((x, y) => Math.min(x.me, x.them) - Math.min(y.me, y.them))
    if (firsts.length > 0)
        out.push({ name: qsTr("Who did it first"), rows: firsts })

    const years = side => (side.hours && side.hours.years) || null
    const my = years(me)
    const their = years(them)
    if (my && their) {
        // From the first year both have hours of. What somebody played before is in their total, without a year, and a
        // nought there would be wrong.
        const from = Math.max(...[my, their].map(one => Math.min(...Object.keys(one).map(Number))))
        const all = Object.keys(Object.assign({}, my, their)).filter(y => y >= from && (my[y] >= 3600 || their[y] >= 3600)).sort().reverse()
        // What is left of each total, or the years would look like all there is.
        const rest = (side, one) => Math.max(0, side.hours.total - all.reduce((sum, y) => sum + (one[y] || 0), 0))
        const [before, theirsBefore] = [rest(me, my), rest(them, their)]
        const most = all.reduce((m, y) => Math.max(m, my[y] || 0, their[y] || 0), 1)
        // The years share one measure, so the fullest of them all is the longest bar.
        if (all.length > 1)
            out.push({ name: qsTr("Hours, year by year"), rows: all.map(y => Object.assign(row("year-" + y, y, my[y] || 0, their[y] || 0, { kind: "hours", year: true }), { most: most }))
                .concat(before >= 3600 || theirsBefore >= 3600 ? [Object.assign(row("year-before", qsTr("Earlier or undated"), before, theirsBefore, { kind: "hours", year: true, even: true, loose: true }), { most: 0 })] : []) })
    }
    return out
}

// In how many counts each of the two has more.
function score(all) {
    const out = { me: 0, them: 0 }
    for (const chapter of all)
        for (const r of chapter.rows)
            if (r.kind === "count" && r.lead)
                out[r.lead]++
    return out
}

// "twice as far", "3.2 times as many", "36% longer".
function degree(ratio, of) {
    if (ratio < 1.95) {
        const more = PeopleWords.whole((ratio - 1) * 100)
        return (of === "far" ? qsTr("%1% farther") : of === "long" ? qsTr("%1% longer") : of === "often" ? qsTr("%1% more often") : qsTr("%1% more")).arg(more)
    }
    if (ratio < 2.05)
        return of === "far" ? qsTr("twice as far") : of === "long" ? qsTr("twice as long") : of === "often" ? qsTr("twice as often") : qsTr("twice as many")
    return (of === "far" ? qsTr("%1 times as far") : of === "long" ? qsTr("%1 times as long") : of === "often" ? qsTr("%1 times as often") : qsTr("%1 times as many")).arg(times(ratio))
}

function times(n) {
    return n >= 10 ? PeopleWords.whole(n) : (Math.round(n * 10) / 10).toLocaleString(Qt.locale(), "f", Math.round(n * 10) % 10 === 0 ? 0 : 1)
}

function apart(ms) {
    const days = Math.round(ms / 86400000)
    if (days < 60)
        return days === 1 ? qsTr("a day") : qsTr("%Ln days", "", days)
    if (days < 730)
        return qsTr("%Ln months", "", Math.round(days / 30.4))
    return qsTr("%1 years").arg(times(Math.floor(days / 365.25 * 2) / 2))
}

// What the two numbers are to each other, in a sentence.
function sentence(r, name) {
    if (!r || r.me === null || r.them === null || r.loose)
        return ""
    const mine = r.lead === "me"
    if (r.kind === "first")
        return !r.lead ? qsTr("On the very same day.") : mine ? qsTr("You did this %1 before %2.").arg(apart(r.them - r.me)).arg(name) : qsTr("%1 did this %2 before you.").arg(name).arg(apart(r.me - r.them))
    if (r.mineFull === r.theirsFull)
        return qsTr("Exactly the same.")
    const high = Math.max(r.me, r.them)
    const low = Math.min(r.me, r.them)
    const my = r.me > r.them
    if (low <= 0 && r.year)
        return my ? qsTr("Only you that year.") : qsTr("Only %1 that year.").arg(name)
    if (low <= 0)
        return my ? qsTr("Only you so far.") : qsTr("Only %1 so far.").arg(name)
    const ratio = high / low
    if (ratio <= kClose)
        return qsTr("Almost the same.")
    if (r.year)
        return my ? qsTr("You played %1 that year.").arg(degree(ratio, "long")) : qsTr("%1 played %2 that year.").arg(name).arg(degree(ratio, "long"))
    const about = counts[r.key]
    const by = degree(ratio, about.of)
    const all = my ? qsTr(about.you).arg(by) : qsTr(about.they).arg(name).arg(by)
    if (!r.each)
        return all
    //: %1 is a whole sentence such as "You walked twice as far." and stays one: "Per hour: You walked twice as far."
    return r.rare ? qsTr("Per 100 hours: %1").arg(all) : qsTr("Per hour: %1").arg(all)
}

// The same in a few words, for a tile that has both numbers on it: "You, twice as far".
function edge(r, name) {
    if (!r || r.me === null || r.them === null || r.loose)
        return ""
    if (r.kind === "first")
        return !r.lead ? qsTr("On the very same day") : r.lead === "me" ? qsTr("You, %1 earlier").arg(apart(r.them - r.me)) : qsTr("%1, %2 earlier").arg(name).arg(apart(r.me - r.them))
    if (r.mineFull === r.theirsFull)
        return qsTr("Exactly the same")
    const high = Math.max(r.me, r.them)
    const low = Math.min(r.me, r.them)
    const who = r.me > r.them ? qsTr("You") : name
    if (low <= 0)
        return qsTr("Only %1").arg(r.me > r.them ? qsTr("you") : name)
    if (high / low <= kClose)
        return qsTr("Almost the same")
    return qsTr("%1, %2").arg(who).arg(degree(high / low, r.year ? "long" : counts[r.key].of))
}

// What the difference is like, where there is something it is like.
function gap(r) {
    if (r && r.kind === "count" && r.each)
        return qsTr("Based on time in your own worlds, not on servers.")
    if (!r || r.kind !== "count" || r.me === null || r.them === null || !counts[r.key])
        return ""
    if (!r.lead)
        return ""
    const about = PeopleWords.trait(r.key, Math.abs(r.me - r.them))
    return about && about.like ? qsTr("Difference: %1").arg(about.like.replace(/^(A|From|More|Farther|To) /, first => first.toLowerCase())) : ""
}

// What the page opens on: something the two can act out, and of those the one an hour of theirs differs in most.
function opening(all) {
    let best = null
    let most = 0
    for (const chapter of all) {
        for (const r of chapter.rows) {
            const by = r.kind === "count" && r.act && r.act !== "jump" && r.lead && Math.min(r.me, r.them) > 0 ? Math.abs(lean(r)) + (r.act === "wings" ? 0.2 : 0) : 0
            if (by > most) {
                most = by
                best = r
            }
        }
    }
    return best ? best.key : ""
}
