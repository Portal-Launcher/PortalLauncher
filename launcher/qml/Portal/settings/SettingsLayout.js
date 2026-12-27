.pragma library

// Where things sit on the settings page, from the width of the page. The page
// and the body it loads both need these, and a skeleton has to match the real
// thing closely enough that nothing moves when it arrives.

var gutter = 28

function narrow(width) {
    return width < 940
}

// `wanted` is what the longest section name needs: some languages say in thirty letters what English says in
// twenty. The list gives way that far and no further, so the settings themselves keep their room.
function railWidth(width, wanted) {
    var least = narrow(width) ? 184 : 212
    return Math.max(least, Math.min(least + 56, wanted || 0))
}

function railGap(width) {
    return narrow(width) ? 28 : 44
}

// Room is kept under the list for the Changed chip and the Advanced settings switch.
function railRoom(height) {
    return height - 136 - (height >= 640 ? 150 : 112)
}

// The section list: how high its lines are and how far apart its groups, so that every section fits in `room`.
function railRows(room, count, groups) {
    var lines = Math.max(1, count)
    var row = 0
    if (Math.floor((room - groups * 14) / lines) >= 34)
        return { height: 34, gap: 14 }
    row = Math.min(33, Math.floor((room - groups * 8) / lines))
    if (row >= 28)
        return { height: row, gap: 8 }
    row = Math.min(27, Math.floor((room - groups * 4) / lines))
    if (row >= 24)
        return { height: row, gap: 4 }
    // Every point counts: the switch under the list has to stay on the page.
    return { height: 24, gap: 0 }
}

function columnX(width, wanted) {
    return gutter + railWidth(width, wanted) + railGap(width)
}

function columnWidth(width, wanted) {
    // The column takes the room there is, but never so much that a row's name and its control drift apart.
    return Math.max(300, Math.min(1040, width - columnX(width, wanted) - gutter))
}
