import QtQuick
import Portal.Backend

// Starts loading a result's page before it is clicked: when the pointer has
// rested on it for a moment, and when it is pressed. A result the pointer left
// again is called off. The backend holds this to a few projects a minute.
Item {
    id: ahead

    property var hit: null
    property string contextId: ""
    property bool hovered: false
    property bool asked: false

    function press() {
        rest.stop()
        if (hit)
            Discover.prefetch(hit.id, hit.type === "modpack" ? "" : contextId)
    }

    onHoveredChanged: {
        if (hovered) {
            rest.restart()
            return
        }
        rest.stop()
        if (asked && hit)
            Discover.cancelPrefetch(hit.id)
        asked = false
    }
    // A delegate that is handed another result starts over.
    onHitChanged: {
        rest.stop()
        asked = false
        if (hovered)
            rest.restart()
    }

    Timer {
        id: rest
        interval: 150
        onTriggered: {
            if (!ahead.hit || !ahead.hovered)
                return
            ahead.asked = true
            Discover.prefetch(ahead.hit.id, ahead.hit.type === "modpack" ? "" : ahead.contextId)
        }
    }
}
