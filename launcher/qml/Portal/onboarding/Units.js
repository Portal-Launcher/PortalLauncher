.pragma library

// Sizes and times the way setup shows them.

function bytes(n) {
    const gb = n / 1073741824
    if (gb >= 10)
        return qsTr("%1 GB").arg(Math.round(gb).toLocaleString(Qt.locale(), "f", 0))
    if (gb >= 1)
        return qsTr("%1 GB").arg((Math.round(gb * 10) / 10).toLocaleString(Qt.locale(), "f", 1))
    return qsTr("%1 MB").arg(Math.max(1, Math.round(n / 1048576)).toLocaleString(Qt.locale(), "f", 0))
}

function memory(mb) {
    const gb = mb / 1024
    return qsTr("%1 GB").arg(gb === Math.round(gb) ? gb.toLocaleString(Qt.locale(), "f", 0) : gb.toLocaleString(Qt.locale(), "f", 1))
}

function clock(seconds) {
    const m = Math.floor(seconds / 60)
    const s = seconds % 60
    return m + ":" + (s < 10 ? "0" : "") + s
}

// "1.2M", "340K": how the pack sites themselves show download counts.
function downloads(n) {
    if (n >= 1000000)
        return qsTr("%1M").arg((Math.round(n / 100000) / 10).toLocaleString(Qt.locale(), "f", n >= 10000000 ? 0 : 1))
    if (n >= 1000)
        return qsTr("%1K").arg(Math.round(n / 1000).toLocaleString(Qt.locale(), "f", 0))
    return String(n)
}
