.pragma library

// The type scale Label reads, one object per role shared by every label in the
// window. Built here once instead of a new one in each label each time it is made.
// face: 0 the interface face, 1 the display face, 2 the mono face.
var roles = {
    "hero": { face: 1, size: 56, weight: 400, caps: true, spacing: 0.4 },
    "display": { face: 1, size: 32, weight: 400, caps: true, spacing: 0.3 },
    "heading": { face: 0, size: 20, weight: 600, caps: false, spacing: -0.2 },
    "title": { face: 0, size: 15, weight: 600, caps: false, spacing: -0.1 },
    "strong": { face: 0, size: 13, weight: 500, caps: false, spacing: 0 },
    "small": { face: 0, size: 12, weight: 400, caps: false, spacing: 0 },
    "caption": { face: 0, size: 11, weight: 500, caps: false, spacing: 0.1 },
    // The name over a group of rows or choices ("Pinned", "Loader"). Sentence case on
    // purpose: a small capitalised line over things reads as decoration, not a name.
    "group": { face: 0, size: 12, weight: 500, caps: false, spacing: 0 },
    // A fact about something: its version, its loader, a day of the week. Plain type, like every other word.
    "meta": { face: 0, size: 12, weight: 500, caps: false, spacing: 0 },
    "body": { face: 0, size: 13, weight: 400, caps: false, spacing: 0 }
}

var tabular = { "tnum": 1 }
var plain = {}

function of(role) {
    return roles[role] || roles.body
}
