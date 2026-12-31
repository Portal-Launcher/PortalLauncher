.pragma library
.import "../Dates.js" as Dates

// Task details may include a URL on the next line. Compact controls show the
// activity, with the percentage and progress bar kept in their own space.
function stageTitle(stage) {
    return String(stage || "").split(/[\r\n]/)[0].trim().replace(/:\s*$/, "")
}

// Number and list formatting used across the Discover parts.

// 847 -> "847", 1234 -> "1.2K", 98400000 -> "98.4M"
function shortCount(n) {
    n = Math.max(0, Number(n) || 0)
    if (n < 1000)
        return String(Math.round(n))
    const units = [[1e9, "B"], [1e6, "M"], [1e3, "K"]]
    for (const u of units) {
        if (n < u[0])
            continue
        const v = n / u[0]
        if (v >= 100)
            return Math.round(v) + u[1]
        const r = Math.round(v * 10) / 10
        return r.toLocaleString(Qt.locale(), "f", r % 1 === 0 ? 0 : 1) + u[1]
    }
    return String(n)
}

function fullCount(n) {
    return (Number(n) || 0).toLocaleString(Qt.locale(), "f", 0)
}

function fileSize(bytes) {
    const b = Number(bytes) || 0
    if (b >= 1073741824)
        return qsTr("%1 GB").arg((b / 1073741824).toLocaleString(Qt.locale(), "f", 1))
    if (b >= 1048576)
        return qsTr("%1 MB").arg((b / 1048576).toLocaleString(Qt.locale(), "f", b >= 104857600 ? 0 : 1))
    return qsTr("%1 KB").arg(Math.max(1, Math.round(b / 1024)).toLocaleString(Qt.locale(), "f", 0))
}

// A name somebody chose, inside styled text.
function plain(text) {
    return String(text).replace(/&/g, "&amp;").replace(/</g, "&lt;")
}

function day(ms) {
    return Dates.say(ms, "dayYear")
}

// "Fabric API", "Fabric API and Cloth Config", "Fabric API, Cloth Config and 2 more"
function names(list) {
    if (!list || list.length === 0)
        return ""
    if (list.length === 1)
        return list[0]
    if (list.length === 2)
        return qsTr("%1 and %2").arg(list[0]).arg(list[1])
    if (list.length === 3)
        return qsTr("%1, %2 and %3").arg(list[0]).arg(list[1]).arg(list[2])
    return qsTr("%1, %2 and %3 more").arg(list[0]).arg(list[1]).arg(list.length - 2)
}

// Newest-first list of game versions as a short range.
function versionRange(list) {
    if (!list || list.length === 0)
        return ""
    if (list.length === 1)
        return list[0]
    return qsTr("%1 to %2").arg(list[list.length - 1]).arg(list[0])
}

// A version number short enough for a button.
// CurseForge names a pack's files after the pack ("All the Mods 10-5.0"), so a long
// name gives way to the number at its end.
function versionLabel(v) {
    let s = String(v || "").trim()
    if (s.length > 10) {
        const tail = s.match(/(?:^|[\s_-])v?(\d+(?:\.\d+)+[\w.+-]*)$/)
        if (tail)
            s = tail[1]
    }
    return s.length > 14 ? s.slice(0, 13) + "…" : s
}

// Splits a project description into runs of text and standalone images, so the
// images can be sized to the column and opened in the lightbox.
//   [{ kind: "text", html }, { kind: "image", url }]
function blocks(html) {
    const out = []
    const pattern = /(?:<p>\s*)?<img[^>]*?src="([^"]+)"[^>]*?\/?>(?:\s*<\/p>)?/g
    let from = 0
    let m
    const src = String(html || "")
    while ((m = pattern.exec(src)) !== null) {
        const text = src.slice(from, m.index).trim()
        if (text.length > 0)
            out.push({ kind: "text", html: text })
        out.push({ kind: "image", url: m[1] })
        from = m.index + m[0].length
    }
    const rest = src.slice(from).trim()
    if (rest.length > 0)
        out.push({ kind: "text", html: rest })
    return out
}

// Whether a project is in some instance, or a modpack is one, by what Discover.status(id, "") says of it.
function isHere(status) {
    return status.count > 0 || status.state === "installed" || status.state === "update"
}
