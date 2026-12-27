import QtQuick
import Portal
import Portal.Backend
import ".."

// What Discover shows before anything is searched: a page put together from what is rising,
// what goes with what you play, what the people you follow made, and what somebody picked by
// hand. Storefront decides what is on it; each section here only knows how to look.
//
// Every section knows its height from the page's width alone, before anything in it exists,
// so the page fills in without moving.
ListView {
    id: front
    objectName: "discoverFront"

    required property Item host

    readonly property string type: host.type
    readonly property real rightGutter: host.gutter
    readonly property real usable: Math.max(240, width - rightGutter)
    // Taken again only when it is another page, not each time something about it is said.
    readonly property int stamp: Storefront.revision >= 0 ? Storefront.stampOf(type) : 0
    readonly property var page: stamp >= 0 ? Storefront.page(type) : null
    readonly property var sections: page ? page.sections : []
    readonly property bool loading: sections.length === 0 && Storefront.state === "loading"

    // Another page is put up from the top down, a section a frame: the first is there at once and
    // the window never stops for the ones below it.
    property var waiting: []

    // `origin` is what it was opened from, when that has an icon and a name to hand on.
    signal opened(var hit, var origin)
    signal installRequested(var hit, Item anchor)
    signal instanceRequested(string instanceId)
    signal seeAll(var section)
    signal kindOpened(string key)
    signal collectionOpened(var collection)
    signal creatorOpened(var creator)
    signal creatorsOpened()

    readonly property var forms: ({ lead: "StoreLead.qml", tiles: "StoreTiles.qml", row: "StoreRow.qml", because: "StoreBecause.qml",
                                    collections: "StoreCollections.qml", creator: "StoreCreator.qml", releases: "StoreReleases.qml", kinds: "StoreKinds.qml",
                                    list: "StoreList.qml", everyKind: "StoreEveryKind.qml" })

    function focusFirst() {
        positionViewAtBeginning()
        const stops = reachable()
        if (stops.length === 0)
            return false
        stops[0].item.forceActiveFocus(Qt.TabFocusReason)
        return true
    }

    // Everything on the page the arrows can stand on, with where it is.
    function reachable() {
        const found = []
        const walk = item => {
            if (!item.visible)
                return
            if (item.storeStop === true && item.enabled) {
                const at = item.mapToItem(contentItem, 0, 0)
                found.push({ item: item, x: at.x, y: at.y, w: item.width, h: item.height })
                return
            }
            for (const child of item.children)
                walk(child)
        }
        walk(contentItem)
        return found.sort((a, b) => a.y - b.y || a.x - b.x)
    }

    // To the nearest thing that way: what is straight ahead first, then what is closest to it.
    function step(dx, dy) {
        const from = Window.window ? Window.window.activeFocusItem : null
        const stops = reachable()
        const here = stops.find(s => s.item === from)
        if (!here)
            return false
        const cx = here.x + here.w / 2, cy = here.y + here.h / 2
        let best = null, least = Infinity
        for (const s of stops) {
            if (s === here)
                continue
            const ahead = dx > 0 ? s.x - (here.x + here.w) : dx < 0 ? here.x - (s.x + s.w) : dy > 0 ? s.y - (here.y + here.h) : here.y - (s.y + s.h)
            if (ahead < -2)
                continue
            const aside = dx !== 0 ? Math.max(0, s.y - cy, cy - (s.y + s.h)) : Math.max(0, s.x - cx, cx - (s.x + s.w))
            // Sideways never leaves the row it is in.
            if (dx !== 0 && aside > 0)
                continue
            const far = ahead + aside * 0.4
            if (far < least) {
                least = far
                best = s
            }
        }
        if (!best)
            return false
        best.item.forceActiveFocus(Qt.TabFocusReason)
        return true
    }

    Keys.onPressed: event => {
        if (event.modifiers !== Qt.NoModifier && event.modifiers !== Qt.KeypadModifier)
            return
        const way = { [Qt.Key_Right]: [1, 0], [Qt.Key_Left]: [-1, 0], [Qt.Key_Down]: [0, 1], [Qt.Key_Up]: [0, -1] }[event.key]
        if (way && step(way[0], way[1]))
            event.accepted = true
        else if (!way)
            scroller.key(event)
    }

    onTypeChanged: Qt.callLater(positionViewAtBeginning)

    // Room above the first section that scrolls away with it, so nothing is cut off short of the line above.
    header: Item { width: 1; height: 24 }
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    spacing: 44
    // The section after the one in view is built before it is reached.
    cacheBuffer: 500
    bottomMargin: 48
    reuseItems: false
    model: loading ? 3 : sections.length

    SmoothWheel {
        flickable: front
    }
    FrameAnimation {
        running: front.waiting.length > 0
        onTriggered: {
            const next = front.waiting.reduce((a, b) => b.index < a.index ? b : a)
            front.waiting = front.waiting.filter(p => p !== next)
            next.put()
        }
    }
    DiscoverFocusScroll {
        id: scroller
        view: front
        margin: 24
    }
    ScrollBar.vertical: ScrollBar {}

    delegate: Item {
        id: place

        required property int index
        readonly property var section: front.loading ? null : front.sections[index]
        readonly property bool waits: front.waiting.indexOf(place) >= 0
        property string form: ""
        property string type: ""

        // The same place can be given another section when the page changes under it.
        function put() {
            const next = section ? front.forms[section.form] || "" : ""
            type = front.type
            if (next !== "" && next === form && built.item) {
                built.item.section = section
                return
            }
            form = next
            if (next === "")
                built.source = ""
            else
                built.setSource(next, { section: section, front: front })
        }
        // What only changed on the page being read changes where it stands.
        function take() {
            if (index === 0 || !section || (type === front.type && form === front.forms[section.form]))
                put()
            else if (!waits)
                front.waiting = front.waiting.concat([place])
        }

        width: front.usable
        height: section === null ? (index === 0 ? Math.round(Math.max(300, Math.min(520, width * 0.35))) : 340)
            : built.item ? built.item.heightFor(width) : 340

        // One scrolled to is built as it comes: its height has to be right from the start.
        Component.onCompleted: front.waiting.length > 0 ? take() : put()
        Component.onDestruction: if (front && waits) front.waiting = front.waiting.filter(p => p !== place)
        onSectionChanged: take()

        Skeleton {
            visible: place.section === null
            anchors.fill: parent
            radius: Theme.radiusLg
        }
        Loader {
            id: built
            anchors.fill: parent
            visible: !place.waits
        }
    }
}
