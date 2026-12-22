import QtQuick
import Portal.Backend

// Loads a page, and does not take the first no for an answer: a page that cannot be loaded is asked for once
// more, unseen. Only when that fails too is it `broken`, and the window says so (PageTrouble).
Loader {
    id: loader

    // The file to load, or nothing.
    property string page: ""

    // How often it was asked for in a row without coming.
    property int misses: 0
    readonly property bool broken: status === Loader.Error && misses > 1

    property bool dropped: false
    source: dropped ? "" : page

    onStatusChanged: {
        if (status !== Loader.Error)
            return
        misses++
        console.warn("The page", page, misses > 1 ? "could not be loaded again" : "could not be loaded")
        if (misses === 1)
            Qt.callLater(again)
    }
    onLoaded: misses = 0

    // Qt remembers a page that failed and answers the next request for it with the same failure, without
    // looking at the file. So it is let go of first, and what is remembered about it is thrown away.
    function again() {
        dropped = true
        anew.restart()
    }

    Timer {
        id: anew
        interval: 250
        onTriggered: {
            App.forgetFailedPages()
            loader.dropped = false
        }
    }
}
