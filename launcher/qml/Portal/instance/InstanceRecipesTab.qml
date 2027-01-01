import QtQuick
import Portal
import Portal.Backend

// How things are made in this instance, read from the game, its mods and its data packs while the game is closed.
FocusScope {
    id: tab

    property var host: null
    property bool built: false
    // Two lists side by side need the room, so the banner is always the small one here.
    readonly property real scrollY: host.heroFull - host.heroCompact

    RecipeLookup {
        id: reader
        instance: tab.host.instance
        active: tab.built && tab.host.active && tab.host.tab === "recipes"
    }

    function focusSearch() {
        browser.focusSearch()
    }
    function probe() {
        return browser.probe()
    }
    function lab(c) {
        browser.lab(c)
    }

    RecipeBrowser {
        id: browser
        anchors.fill: parent
        focus: true
        lookup: reader
        gutter: tab.host.gutter
        usable: tab.host.usable
        begin: tab.host.inset + 16
    }
}
