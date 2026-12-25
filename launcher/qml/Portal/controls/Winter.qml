pragma Singleton

import QtQuick
import Portal
import Portal.Backend

// Whether it is the time of the year for snow, and whether it snows: every winter, from December 1 to January 15.
QtObject {
    id: winter

    property bool season: inSeason()
    readonly property bool possible: season && !Theme.reduceMotion
    readonly property bool snowing: possible && Settings.snow

    // Scripted runs set `watched`, as their window is never the active one, and let it snow for a while (`passed`).
    property bool watched: false
    signal passed(real seconds)

    function inSeason() {
        const today = new Date()
        return today.getMonth() === 11 || today.getMonth() === 0 && today.getDate() <= 15
    }
    // Asked again whenever somebody comes back to Portal, so one left open does not snow on after January 15.
    function look() {
        season = inSeason()
    }
}
