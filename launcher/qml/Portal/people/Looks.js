.pragma library
.import "PeopleWords.js" as PeopleWords
.import "../Dates.js" as Dates

// The skins of somebody, newest first, out of what the service noted and what this PC has seen. A skin has no name;
// its date is its title. One of theirs both know is listed once, by the service's date.

// `worn`: what they wear now, already known by its picture. `fileOf(hash)`: where that picture lies, or "".
function list(said, seen, fileOf) {
    const out = []
    const have = {}
    for (const one of said || []) {
        const file = String(fileOf(one.hash) || "")
        if (file.length > 0)
            have[file] = true
        out.push({ key: "p:" + one.hash, hash: one.hash, file: file, slim: one.slim === true, title: when(one), now: !one.own && !one.until && one.from > 0, own: one.own === true,
                   hidden: one.hidden === true, off: one.off === true, seen: false })
    }
    for (const one of seen || []) {
        if (have[String(one.file)] || one.fallback)
            continue
        out.push({ key: "s:" + one.key, hash: "", file: String(one.file), slim: one.slim === true, title: one.current ? qsTr("Now") : one.last > 0 ? qsTr("Until %1").arg(PeopleWords.day(one.last)) : qsTr("Earlier"),
                   now: one.current === true, own: false, hidden: false, off: false, seen: true, cape: one.capeFile || "" })
    }
    // Two that are worn now are one: what the service noted may be a day behind.
    let worn = false
    for (const one of out.slice().sort((a, b) => (b.seen ? 1 : 0) - (a.seen ? 1 : 0))) {
        if (one.now && worn) {
            one.now = false
            one.title = qsTr("Recently")
        }
        worn = worn || one.now
    }
    return out.filter(o => o.now).concat(out.filter(o => !o.now))
}

function when(one) {
    if (one.own || !one.until && !(one.from > 0))
        return qsTr("Older skin")
    if (!one.until)
        return qsTr("Now")
    const from = PeopleWords.dated(one.from)
    const until = PeopleWords.dated(one.until)
    const same = from.getFullYear() === until.getFullYear()
    if (same && from.getMonth() === until.getMonth())
        return PeopleWords.month(one.until)
    // The year once, and not at all while it is this one: a row of skins is read at a glance.
    const short_ = (d, year) => Dates.say(d, year ? "shortMonthYear" : "shortMonth")
    const said = until.getFullYear() !== new Date().getFullYear()
    return qsTr("%1 to %2").arg(short_(from, !same)).arg(short_(until, said || !same))
}
