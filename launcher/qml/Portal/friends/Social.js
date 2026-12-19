.pragma library

// Text helpers for the friends page and the share flow.

function number(n, decimals) {
    return Number(n).toLocaleString(Qt.locale(), "f", decimals)
}

// Minutes as "42 min" or "2 h 11 min".
function duration(minutes) {
    if (!minutes || minutes < 1)
        return qsTr("Just started")
    if (minutes < 60)
        return qsTr("%1 min").arg(Math.round(minutes))
    const h = Math.floor(minutes / 60)
    const m = Math.round(minutes - h * 60)
    return m === 0 ? qsTr("%1 h").arg(h) : qsTr("%1 h %2 min").arg(h).arg(m)
}

function bytes(n) {
    if (!n || n <= 0)
        return qsTr("0 KB")
    const kb = n / 1024
    if (kb < 1000)
        return qsTr("%1 KB").arg(number(Math.max(1, kb), 0))
    const mb = kb / 1024
    if (mb < 1000)
        return qsTr("%1 MB").arg(number(mb, mb < 100 && Math.round(mb * 10) % 10 !== 0 ? 1 : 0))
    return qsTr("%1 GB").arg(number(mb / 1024, 1))
}

function speed(bytesPerSecond) {
    return qsTr("%1 MB/s").arg(number(bytesPerSecond / 1024 / 1024, 1))
}

function timeLeft(seconds) {
    if (seconds <= 0)
        return qsTr("Almost done")
    if (seconds < 60)
        return qsTr("About %1 s left").arg(seconds)
    const m = Math.round(seconds / 60)
    return m === 1 ? qsTr("About 1 min left") : qsTr("About %1 min left").arg(m)
}

// How long ago something happened, in a short lower case form for sentences.
function ago(ms) {
    const s = Math.max(0, (Date.now() - ms) / 1000)
    if (s < 90)
        return qsTr("just now")
    const m = s / 60
    if (m < 60)
        return qsTr("%1 min ago").arg(Math.round(m))
    const h = m / 60
    if (h < 24)
        return Math.round(h) === 1 ? qsTr("1 hour ago") : qsTr("%1 hours ago").arg(Math.round(h))
    const d = h / 24
    if (d < 2)
        return qsTr("yesterday")
    if (d < 14)
        return qsTr("%1 days ago").arg(Math.round(d))
    if (d < 60)
        return qsTr("%1 weeks ago").arg(Math.round(d / 7))
    return qsTr("%1 months ago").arg(Math.round(d / 30))
}

// Time until a link runs out: "in 4 days", "in 6 hours".
function until(ms) {
    const s = (ms - Date.now()) / 1000
    if (s <= 0)
        return qsTr("expired")
    const h = s / 3600
    if (h < 1)
        return qsTr("in %1 min").arg(Math.max(1, Math.round(s / 60)))
    if (h < 36)
        return Math.round(h) === 1 ? qsTr("in 1 hour") : qsTr("in %1 hours").arg(Math.round(h))
    return qsTr("in %1 days").arg(Math.round(h / 24))
}

// A day as people write it: "3 Mar 2026".
function day(ms) {
    return Qt.formatDate(new Date(ms), "d MMM yyyy")
}

// When something was seen, from first to last: "3 Mar 2026", "3 Mar to 9 Apr 2026",
// "28 Dec 2025 to 2 Jan 2026". Empty when there is no date.
function stretch(first, last) {
    if (!last || last <= 0)
        return ""
    const a = new Date(first > 0 ? first : last)
    const b = new Date(last)
    if (a.toDateString() === b.toDateString())
        return day(last)
    if (a.getFullYear() === b.getFullYear())
        return qsTr("%1 to %2").arg(Qt.formatDate(a, "d MMM")).arg(day(last))
    return qsTr("%1 to %2").arg(day(first)).arg(day(last))
}

// A Minecraft UUID short enough for a line: "2b7e1a9c…0912".
function shortUuid(uuid) {
    const plain = String(uuid).replace(/-/g, "")
    return plain.length === 32 ? plain.substring(0, 8) + "…" + plain.substring(28) : plain
}

function clip(text, max) {
    return text.length > max ? text.substring(0, max - 1).trim() + "…" : text
}

// A short stretch of time in words: "40 seconds", "3 minutes".
function span(seconds) {
    if (seconds < 90)
        return qsTr("%1 seconds").arg(Math.max(1, Math.round(seconds)))
    return qsTr("%1 minutes").arg(Math.round(seconds / 60))
}

// The owner's one-line read on a pack, from SharedPack.health:
// "2 of 6 are behind, 1 crashed on version 9". Empty when nobody else is in it.
function healthLine(h) {
    if (!h || h.total === 0)
        return ""
    const parts = []
    if (h.behind > 0)
        parts.push(h.behind === 1 ? qsTr("1 of %1 is behind").arg(h.total) : qsTr("%1 of %2 are behind").arg(h.behind).arg(h.total))
    if (h.crashed > 0) {
        if (h.behind > 0)
            parts.push(qsTr("%1 crashed on version %2").arg(h.crashed).arg(h.latest))
        else
            parts.push(qsTr("%1 of %2 crashed on version %3").arg(h.crashed).arg(h.total).arg(h.latest))
    }
    if (parts.length === 0)
        return h.total === 1 ? qsTr("Your member is on version %1").arg(h.latest) : qsTr("Everyone is on version %1").arg(h.latest)
    return parts.join(", ")
}

// "crashed", "behind" or "good": which colour the line above should take.
function healthTone(h) {
    return !h ? "good" : h.crashed > 0 ? "crashed" : h.behind > 0 ? "behind" : "good"
}

// Who is in a session, short: "Juniper", "Juniper and Novaa", "Juniper, Novaa and 2 others".
function peopleLine(names) {
    if (names.length === 0)
        return ""
    if (names.length === 1)
        return names[0]
    if (names.length === 2)
        return qsTr("%1 and %2").arg(names[0]).arg(names[1])
    const rest = names.length - 2
    return rest === 1 ? qsTr("%1, %2 and 1 other").arg(names[0]).arg(names[1])
                      : qsTr("%1, %2 and %3 others").arg(names[0]).arg(names[1]).arg(rest)
}

// Why a Join is there, and for the violet one why it is that one: the pack you
// played last wins (see bestJoin). Says only what the library knows.
//   instance  your copy of the pack, or null
//   invite    your invite to it, or null
//   primary   whether this is the violet Join
//   joinable  how many Joins the page has
function joinReason(instance, invite, primary, joinable) {
    if (instance) {
        const played = instance.lastPlayed || 0
        if (primary && joinable > 1)
            return played > 0 ? qsTr("You played it last, %1").arg(ago(played)) : qsTr("In your library, ready to start")
        return played > 0 ? qsTr("In your library, played %1").arg(ago(played)) : qsTr("In your library, not played yet")
    }
    if (invite)
        return qsTr("You were invited. Join installs it first.")
    return qsTr("Not in your library")
}

// Which friend is the best one to join, so only that Join button is violet.
// Friends you can start right away come before the ones that need an install;
// among those, the pack you played most recently wins. Returns a userId or "".
//   instanceOf(friend) gives your copy of the pack they are in, or null
function bestJoin(friends, instanceOf) {
    let best = null
    let bestScore = -1
    for (const f of friends) {
        if (f.presence !== "playing")
            continue
        const inst = f.instanceId.length > 0 ? instanceOf(f) : null
        const world = (f.world || "").length > 0
        if (inst === null && f.inviteId.length === 0 && !world)
            continue
        // A world that is open comes first, then one to ask at, then packs you have.
        const score = world ? (f.world === "open" ? 3e15 : 2e15) : inst !== null ? 1e15 + (inst.lastPlayed || 0) : 0
        if (score > bestScore || (score === bestScore && best !== null && f.name.localeCompare(best.name) < 0)) {
            best = f
            bestScore = score
        }
    }
    return best ? best.userId : ""
}
