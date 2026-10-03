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
    return Math.max(300, Math.min(760, width - columnX(width) - gutter))
}
