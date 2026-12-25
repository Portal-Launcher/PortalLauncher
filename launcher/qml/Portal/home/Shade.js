.pragma library

// The dark behind words on a picture, in the picture's own colour (Feed.colorOf); `dark` while that is not known.
function of(from, dark) {
    if (from.a === 0 || from.hsvHue < 0)
        return dark
    // A picture that is nearly grey stays nearly grey.
    return Qt.hsva(from.hsvHue, Math.min(0.8, from.hsvSaturation + 0.25 * Math.min(1, from.hsvSaturation / 0.15)), 0.165, 1)
}
