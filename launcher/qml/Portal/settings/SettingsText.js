.pragma library
.import "../Dates.js" as Dates

// Text helpers for the settings page.

function number(value, decimals) {
    return Number(value).toLocaleString(Qt.locale(), "f", decimals)
}

// 86.4 GB, 310 MB. Decimal units, the way Windows Explorer rounds for people.
function bytes(n) {
    if (!n || n <= 0)
        return qsTr("Empty")
    if (n >= 1e12)
        return qsTr("%1 TB").arg(number(n / 1e12, 2))
    if (n >= 1e9)
        return qsTr("%1 GB").arg(number(n / 1e9, n >= 1e11 ? 0 : 1))
    if (n >= 1e6)
        return qsTr("%1 MB").arg(number(n / 1e6, 0))
    return qsTr("%1 KB").arg(number(Math.max(1, n / 1e3), 0))
}

// Memory given in megabytes: 6 GB, 6.5 GB.
function memory(mb) {
    const gb = mb / 1024
    return qsTr("%1 GB").arg(number(gb, Math.abs(gb - Math.round(gb)) < 0.01 ? 0 : 1))
}

function percent(part, whole) {
    if (!whole || whole <= 0)
        return 0
    return Math.round(part / whole * 100)
}

function matches(text, words) {
    const hay = String(text).toLowerCase()
    for (let i = 0; i < words.length; i++) {
        if (hay.indexOf(words[i]) < 0)
            return false
    }
    return true
}

function escape(text) {
    return String(text).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
}

// Rich text with every occurrence of the search words marked.
function mark(text, words, background, ink) {
    const source = String(text)
    const lower = source.toLowerCase()
    const ranges = []
    for (let w = 0; w < words.length; w++) {
        let from = 0
        while (words[w].length > 0) {
            const at = lower.indexOf(words[w], from)
            if (at < 0)
                break
            ranges.push([at, at + words[w].length])
            from = at + words[w].length
        }
    }
    if (ranges.length === 0)
        return escape(source)
    ranges.sort((a, b) => a[0] - b[0])
    const merged = [ranges[0]]
    for (let i = 1; i < ranges.length; i++) {
        const last = merged[merged.length - 1]
        if (ranges[i][0] <= last[1])
            last[1] = Math.max(last[1], ranges[i][1])
        else
            merged.push(ranges[i])
    }
    let out = ""
    let pos = 0
    for (let i = 0; i < merged.length; i++) {
        out += escape(source.substring(pos, merged[i][0]))
        out += "<span style=\"background-color:" + background + "; color:" + ink + ";\">" + escape(source.substring(merged[i][0], merged[i][1])) + "</span>"
        pos = merged[i][1]
    }
    return out + escape(source.substring(pos))
}

// Date for a history line: Today 14:02, Yesterday 09:15, 21 Sep.
function when(ms) {
    const then = new Date(ms)
    const now = new Date()
    const startOfToday = new Date(now.getFullYear(), now.getMonth(), now.getDate()).getTime()
    const time = then.toLocaleTimeString(Qt.locale(), "HH:mm")
    if (ms >= startOfToday)
        return qsTr("Today %1").arg(time)
    if (ms >= startOfToday - 24 * 3600 * 1000)
        return qsTr("Yesterday %1").arg(time)
    return Dates.say(then, then.getFullYear() === now.getFullYear() ? "day" : "dayYear")
}

function validHex(text) {
    return /^#?[0-9a-fA-F]{6}$/.test(String(text).trim())
}

// Perceived lightness 0..1, enough to tell whether dark text stays readable on a color.
function luminance(r, g, b) {
    const lin = c => c <= 0.03928 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4)
    return 0.2126 * lin(r) + 0.7152 * lin(g) + 0.0722 * lin(b)
}

// A Java the way people tell them apart: its folder, not javaw.exe. A path to
// ...\java-runtime-delta\bin\javaw.exe reads as java-runtime-delta.
function javaName(path) {
    const parts = String(path || "").split(/[\\/]+/).filter(p => p.length > 0)
    if (parts.length === 0)
        return ""
    let i = parts.length - 1
    if (/^javaw?(\.exe)?$/i.test(parts[i]))
        i--
    if (i >= 0 && parts[i].toLowerCase() === "bin")
        i--
    return i >= 0 ? parts[i] : parts[parts.length - 1]
}