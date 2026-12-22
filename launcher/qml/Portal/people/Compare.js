.pragma library
.import "PeopleWords.js" as PeopleWords

// What two players are beside each other. Each gets the things they do more of in an hour of play than the other does,
// strongest first, and never more than three; nobody gets a list of what they do less of. Without hours and counts on
// both sides there is nothing to measure against, so what they did stands by itself.

// For each count: how somebody who does much of it is called, its icon, and the unit a rate is said in.
const roles = {
    mined: { icon: "pickaxe", title: QT_TR_NOOP("The miner"), each: QT_TR_NOOP("%1 blocks mined in an hour"), unit: 1 },
    placed: { icon: "blocks", title: QT_TR_NOOP("The builder"), each: QT_TR_NOOP("%1 blocks placed in an hour"), unit: 1 },
    crafted: { icon: "hammer", title: QT_TR_NOOP("The maker"), each: QT_TR_NOOP("%1 things crafted in an hour"), unit: 1 },
    walked: { icon: "footprints", title: QT_TR_NOOP("The walker"), each: QT_TR_NOOP("%1 km on foot in an hour"), unit: 100000 },
    flown: { icon: "feather", title: QT_TR_NOOP("The flyer"), each: QT_TR_NOOP("%1 km on wings in an hour"), unit: 100000 },
    sailed: { icon: "sailboat", title: QT_TR_NOOP("The sailor"), each: QT_TR_NOOP("%1 km by boat in an hour"), unit: 100000 },
    ridden: { icon: "train-track", title: QT_TR_NOOP("The rider"), each: QT_TR_NOOP("%1 km on rails and hooves in an hour"), unit: 100000 },
    swum: { icon: "waves", title: QT_TR_NOOP("The diver"), each: QT_TR_NOOP("%1 km under water in an hour"), unit: 100000 },
    killed: { icon: "swords", title: QT_TR_NOOP("The fighter"), each: QT_TR_NOOP("%1 monsters beaten in an hour"), unit: 1 },
    fished: { icon: "fish", title: QT_TR_NOOP("The angler"), each: QT_TR_NOOP("%1 fish landed in an hour"), unit: 1 },
    bred: { icon: "heart", title: QT_TR_NOOP("The farmer"), each: QT_TR_NOOP("%1 animals raised in an hour"), unit: 1 },
    traded: { icon: "gem", title: QT_TR_NOOP("The trader"), each: QT_TR_NOOP("%1 deals with villagers in an hour"), unit: 1 },
    enchanted: { icon: "sparkles", title: QT_TR_NOOP("The enchanter"), each: QT_TR_NOOP("%1 things enchanted in an hour"), unit: 1 },
    slept: { icon: "bed", title: QT_TR_NOOP("The good sleeper"), each: QT_TR_NOOP("%1 nights slept in an hour"), unit: 1 },
    jumped: { icon: "chevrons-up", title: QT_TR_NOOP("The jumper"), each: QT_TR_NOOP("%1 jumps in an hour"), unit: 1 }
}
// The sums worth saying about two people together, the first two that are there.
const sums = ["flown", "walked", "mined", "placed", "killed", "fished"]

function rate(n) {
    return n >= 100 ? PeopleWords.whole(n) : n >= 10 ? PeopleWords.whole(n) : (Math.round(n * 10) / 10).toLocaleString(Qt.locale(), "f", n >= 9.95 ? 0 : 1)
}

function packsOfBoth(a, b) {
    const theirs = {}
    for (const pack of b.packs || [])
        theirs[pack.key] = true
    return (a.packs || []).filter(pack => theirs[pack.key]).map(pack => pack.key)
}

function part(side, pack) {
    if (!pack)
        return { stats: side.stats || {}, seconds: side.hours ? side.hours.total : 0 }
    const one = (side.packs || []).find(p => p.key === pack) || {}
    return { stats: one.stats || {}, seconds: one.seconds || 0 }
}

function strengths(own, other) {
    const mine = own.seconds / 3600
    const theirs = other.seconds / 3600
    const measured = mine >= 1 && theirs >= 1 && Object.keys(other.stats).length > 0
    const out = []
    for (const key in roles) {
        const n = own.stats[key] || 0
        if (n <= 0)
            continue
        const role = roles[key]
        if (measured) {
            const here = n / role.unit / mine
            const there = (other.stats[key] || 0) / role.unit / theirs
            // A little more is not who somebody is, and next to nothing is not either.
            if (here < 0.05 || here < there * 1.12)
                continue
            out.push({ icon: role.icon, title: qsTr(role.title), detail: qsTr(role.each).arg(rate(here)), much: there > 0 ? here / there : 50 })
        } else {
            const said = PeopleWords.trait(key, n)
            if (said)
                out.push({ icon: said.icon, title: said.number + " " + said.label, detail: said.like, much: n / role.unit })
        }
    }
    return out.sort((x, y) => y.much - x.much).slice(0, 3)
}

function story(me, them, pack) {
    const a = part(me, pack)
    const b = part(them, pack)
    const together = []
    if (a.seconds > 0 && b.seconds > 0)
        together.push({ number: PeopleWords.hours(a.seconds + b.seconds), label: pack ? qsTr("hours between you in this pack") : qsTr("hours of Minecraft between you") })
    for (const key of sums) {
        if (together.length >= 3 || !a.stats[key] || !b.stats[key])
            continue
        const said = PeopleWords.trait(key, a.stats[key] + b.stats[key])
        if (said)
            together.push({ key: key, number: said.number, label: said.like ? said.label + ". " + said.like : said.label })
    }
    // Whether a side sent what strengths are made of: one that did and has none is not hiding anything.
    const sent = side => (pack ? (side.packs || []).find(p => p.key === pack) || {} : side).stats !== undefined
    return { together: together, me: strengths(a, b), them: strengths(b, a), meSent: sent(me), themSent: sent(them) }
}
