pragma Singleton

import QtQuick
import Portal.Backend

// The second press of a double click on an instance. The first one opens the instance's page at
// once, so by the time the second comes the card is no longer under the pointer and would never
// hear of it. The card says here what was pressed and where; the window (Main) hands over whatever
// is pressed next, and what is close enough and soon enough by the system's own measure starts the game.
QtObject {
    id: host

    property var instance: null
    property point at: Qt.point(0, 0)

    function expect(instance, scenePoint) {
        if (Settings.doubleClickAction !== "play" || !instance || !instance.instanceId)
            return
        host.at = scenePoint
        host.instance = instance
        until.restart()
    }

    // True when this press was the second one: the game starts, and nothing else should come of it.
    function take(x, y) {
        const pressed = instance
        instance = null
        const reach = Application.styleHints.mouseDoubleClickDistance
        if (!pressed || Math.abs(x - at.x) > reach || Math.abs(y - at.y) > reach)
            return false
        Library.launch(pressed)
        return true
    }

    readonly property Timer until: Timer {
        interval: Application.styleHints.mouseDoubleClickInterval
        onTriggered: host.instance = null
    }
}
