.pragma library

// Words and number formats the instance page uses in more than one tab.

function mode(gameMode) {
    switch (gameMode) {
    case "creative": return qsTr("Creative")
    case "adventure": return qsTr("Adventure")
    case "hardcore": return qsTr("Hardcore")
    case "spectator": return qsTr("Spectator")
    default: return qsTr("Survival")
    }
}

function difficulty(level) {
    switch (level) {
    case "peaceful": return qsTr("Peaceful")
    case "easy": return qsTr("Easy")
    case "hard": return qsTr("Hard")
    default: return qsTr("Normal")
    }
}

function bytes(n) {
    if (n >= 1e9)
        return qsTr("%1 GB").arg((n / 1e9).toFixed(n >= 1e10 ? 0 : 1))
    if (n >= 1e6)
        return qsTr("%1 MB").arg((n / 1e6).toFixed(n >= 1e7 ? 0 : 1))
    return qsTr("%1 KB").arg(Math.max(1, Math.round(n / 1e3)))
}

function day(ms) {
    return Qt.locale().toString(new Date(ms), "ddd d MMM yyyy, HH:mm")
}

function backupReason(reason) {
    switch (reason) {
    case "manual": return qsTr("You made this one")
    case "update": return qsTr("Before a mod update")
    case "deleted": return qsTr("You deleted this world")
    default: return qsTr("Before launch")
    }
}

function count(n) {
    return Number(n).toLocaleString(Qt.locale(), "f", 0)
}

// "today's working set", "Thursday's working set", or a date once it is old.
function workingSetName(when) {
    const start = new Date()
    start.setHours(0, 0, 0, 0)
    const days = Math.round((start.getTime() - new Date(when).setHours(0, 0, 0, 0)) / 86400000)
    if (days <= 0)
        return qsTr("today's working set")
    if (days === 1)
        return qsTr("yesterday's working set")
    if (days < 7)
        return qsTr("%1's working set").arg(Qt.locale().dayName(new Date(when).getDay(), 0))
    return qsTr("the working set from %1").arg(Qt.locale().toString(new Date(when), "d MMM"))
}

function channel(name) {
    switch (name) {
    case "beta": return qsTr("Beta")
    case "alpha": return qsTr("Alpha")
    default: return qsTr("Release")
    }
}

// "Iris Shaders to 1.8.6, Jade to 15.8.2 and 4 more", for one line of a banner.
function diffSummary(diff, max) {
    const parts = diff.slice(0, max).map(d => d.kind === "version" ? qsTr("%1 to %2").arg(d.name).arg(d.to) : d.kind === "on" ? qsTr("%1 on").arg(d.name) : qsTr("%1 off").arg(d.name))
    const rest = diff.length - parts.length
    return parts.join(", ") + (rest > 0 ? qsTr(" and %1 more").arg(rest) : "")
}
