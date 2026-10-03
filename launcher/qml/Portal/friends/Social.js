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

function clip(text, max) {
    return text.length > max ? text.substring(0, max - 1).trim() + "…" : text
}
