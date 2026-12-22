.pragma library

// Small text helpers shared by the pages.

function ago(ms) {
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
        return Math.round(h) === 1 ? qsTr("1 hour ago") : qsTr("%1 hours ago").arg(Math.round(h))
    const d = h / 24
    if (d < 2)
        return qsTr("Yesterday")
    if (d < 14)
        return qsTr("%1 days ago").arg(Math.round(d))
    if (d < 60)
        return qsTr("%1 weeks ago").arg(Math.round(d / 7))
    if (d < 365)
        return qsTr("%1 months ago").arg(Math.round(d / 30))
    return Math.round(d / 365) === 1 ? qsTr("1 year ago") : qsTr("%1 years ago").arg(Math.round(d / 365))
}

// The same inside a sentence: "Played 3 hours ago". Only its first letter changes: other languages have capitals of
// their own further on ("vor 3 Stunden").
function agoInside(ms) {
    const text = ago(ms)
    return text.charAt(0).toLowerCase() + text.slice(1)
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
