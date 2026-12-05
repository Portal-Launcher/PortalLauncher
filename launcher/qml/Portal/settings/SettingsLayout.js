.pragma library

// Where things sit on the settings page, from the width of the page. The page
// and the body it loads both need these, and a skeleton has to match the real
// thing closely enough that nothing moves when it arrives.

var gutter = 28

function narrow(width) {
    return width < 940
}

function railWidth(width) {
    return narrow(width) ? 184 : 212
}

function railGap(width) {
    return narrow(width) ? 28 : 44
}

function columnX(width) {
    return gutter + railWidth(width) + railGap(width)
}

function columnWidth(width) {
    // The column grows with a wide window, but never so far that a row's name and its control drift apart.
    var cap = Math.max(760, Math.min(980, Math.round(width * 0.6)))
    return Math.max(300, Math.min(cap, width - columnX(width) - gutter))
}
