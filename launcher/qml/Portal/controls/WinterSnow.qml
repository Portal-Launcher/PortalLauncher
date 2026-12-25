import QtQuick
import Portal
import Portal.Backend

// Snow on a page in winter. It stands before the page's content in the file: what falls is behind everything there, so
// it is never in the way of the words. What lies along the bottom is before it, and the pointer clears it.
Item {
    id: snow

    // Off where somebody types or picks things at the bottom of the page: there it only falls.
    property bool lies: true
    // What the page scrolls further, so that its last row can be brought up over the snow.
    readonly property real room: lies && Winter.snowing ? 36 : 0

    // It goes softly when it is turned off.
    property real there: Winter.snowing ? 1 : 0
    Behavior on there {
        NumberAnimation { duration: 450; easing.type: Easing.OutCubic }
    }
    readonly property bool looked: Window.active || Winter.watched
    onLookedChanged: Winter.look()

    anchors.fill: parent

    // For scripted runs.
    function probe() {
        return front.item ? front.item.probe() : null
    }

    Loader {
        anchors.fill: parent
        opacity: snow.there
        active: front.item !== null
        sourceComponent: SnowField {
            of: front.item
        }
    }
    Loader {
        id: front
        parent: snow.parent
        anchors.fill: parent
        z: 5
        visible: snow.visible
        opacity: snow.there
        active: snow.there > 0
        sourceComponent: SnowField {
            objectName: "winterSnow"
            enabled: false
            dark: Theme.dark
            lies: snow.lies
            // It rests while nobody looks: under another page, with a game or another window in front, and when the
            // pointer has been still for a while.
            running: snow.visible && snow.enabled && snow.looked && Winter.snowing && !Pace.asleep && !rest.quiet
        }
    }
    Timer {
        id: rest
        property bool quiet: false
        property double from: 0
        interval: 5000
        repeat: true
        running: front.active && snow.visible && !quiet
        onRunningChanged: from = Date.now()
        onTriggered: quiet = Pace.quiet(120000) && Date.now() - from > 120000
    }
    Connections {
        target: Pace
        enabled: rest.quiet
        function onLastInputChanged() {
            rest.quiet = false
            Winter.look()
        }
    }
    Connections {
        target: Winter
        enabled: Winter.watched && snow.visible && front.item !== null
        function onPassed(seconds) {
            front.item.pass(seconds)
        }
    }
}
