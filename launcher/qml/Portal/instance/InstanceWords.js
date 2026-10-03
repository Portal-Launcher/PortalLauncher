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
    default: return qsTr("Before launch")
    }
}

function count(n) {
    return Number(n).toLocaleString(Qt.locale(), "f", 0)
}
