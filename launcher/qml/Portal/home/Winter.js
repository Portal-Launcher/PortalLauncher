.pragma library

// Whether it is the time of the year for snow: from December 1 to January 15.
function now() {
    const today = new Date()
    return today.getMonth() === 11 || today.getMonth() === 0 && today.getDate() <= 15
}
