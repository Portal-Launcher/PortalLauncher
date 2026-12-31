.pragma library

// Small text helpers shared by the pages.

// How long ago, as words that stand by themselves: "3 hours ago", and "Vor 3 Stunden" in German. Inside a sentence it is
// agoInside().
function ago(ms) {
    const text = said(ms)
    return text.charAt(0).toUpperCase() + text.slice(1)
}

function said(ms) {
    if (!ms || ms <= 0)
        return qsTr("Never played")
    const s = Math.max(0, (Date.now() - ms) / 1000)
    if (s < 90)
        return qsTr("Just now")
    const m = s / 60
    if (m < 60)
        return qsTr("%1 min ago").arg(Math.round(m))
    const h = m / 60
    if (h < 24)
        return qsTr("%Ln hours ago", "", Math.round(h))
    const d = h / 24
    if (d < 2)
        return qsTr("Yesterday")
    if (d < 14)
        return qsTr("%Ln days ago", "", Math.round(d))
    if (d < 60)
        return qsTr("%Ln weeks ago", "", Math.round(d / 7))
    if (d < 365)
        return qsTr("%Ln months ago", "", Math.round(d / 30))
    return qsTr("%Ln years ago", "", Math.round(d / 365))
}

// The same inside a sentence: "Played 3 hours ago". Only its first letter changes: other languages have capitals of
// their own further on ("vor 3 Stunden").
function agoInside(ms) {
    const text = ago(ms)
    return text.charAt(0).toLowerCase() + text.slice(1)
}

// A number the way the language writes it: 3.5 in English, 3,5 in German.
function number(value, decimals) {
    return Number(value).toLocaleString(Qt.locale(), "f", decimals || 0)
}

function playtime(seconds) {
    if (!seconds || seconds < 60)
        return qsTr("Not played")
    const m = Math.floor(seconds / 60)
    if (m < 60)
        return qsTr("%1 min").arg(m)
    const h = seconds / 3600
    if (h < 10)
        return qsTr("%1 h").arg((Math.round(h * 10) / 10).toLocaleString(Qt.locale(), "f", 1))
    return qsTr("%1 h").arg(Math.round(h).toLocaleString(Qt.locale(), "f", 0))
}

function hours(seconds) {
    return Math.round((seconds || 0) / 3600).toLocaleString(Qt.locale(), "f", 0)
}

function count(n, one, many) {
    return n === 1 ? one : many.arg(Number(n).toLocaleString(Qt.locale(), "f", 0))
}

// Puts values into a sentence all at once: fill(qsTr("%1 moved to %2"), a, b). With .arg() after .arg() a name that has
// "%1" in it would take the value that comes next.
function fill(text, ...values) {
    return text.replace(/%([1-9])/g, (mark, n) => n <= values.length ? String(values[n - 1]) : mark)
}
