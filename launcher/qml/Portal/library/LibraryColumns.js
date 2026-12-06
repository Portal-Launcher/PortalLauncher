.pragma library

// Where the columns of the library's list view go for a row of width `w`, worked
// out from the right edge so they line up down the list. A column that does not
// fit is 0; the narrow ones go first, the name keeps what is left.
function at(w) {
    const c = { versionWidth: 74, loaderWidth: 84, numberWidth: 60, playedWidth: 104 }
    // Play has the last stretch to itself.
    let edge = w - 56
    c.time = edge - c.numberWidth
    edge = c.time - 16
    c.played = w > 600 ? edge - c.playedWidth : 0
    if (c.played > 0)
        edge = c.played - 16
    c.size = w > 980 ? edge - c.numberWidth : 0
    if (c.size > 0)
        edge = c.size - 16
    c.mods = w > 860 ? edge - c.numberWidth : 0
    if (c.mods > 0)
        edge = c.mods - 24
    c.loader = w > 680 ? edge - c.loaderWidth : 0
    if (c.loader > 0)
        edge = c.loader - 12
    c.version = w > 760 ? edge - c.versionWidth : 0
    return c
}
