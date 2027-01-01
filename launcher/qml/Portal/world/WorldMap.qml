import QtQuick
import Portal
import Portal.Backend

// A world from above, at any distance. It is drawn from square pictures of the part that shows, so
// a world of any size costs the same. Drag it, throw it, turn the wheel, pinch, or use the arrows
// and + and -; it moves with some weight and stops by itself.
Item {
    id: map

    property var view: null
    property int dimension: 0
    property string shows: "land"
    // The dimension's entry in view.dimensions.
    readonly property var place: view && dimension < view.dimensions.length ? view.dimensions[dimension] : null
    // What the house stands for here. Only the Overworld is where somebody came in.
    readonly property string homeName: {
        switch (place ? place.id : "") {
        case "minecraft:the_nether": return qsTr("World spawn, as a position in the Nether")
        case "minecraft:the_end": return qsTr("The middle of the End")
        case "minecraft:overworld":
        case "": return qsTr("World spawn")
        }
        return qsTr("The same position as the world spawn")
    }
    // Room at the right that something else covers: what is "the middle" leaves it out.
    property real covered: 0
    // Places to mark: [{ x, z, wide, deep }] in blocks, and the one that is lit.
    property var marks: []
    property int lit: -1
    // A SeedView: what its seed gives is drawn under the land that is there and around it, without an end.
    property var seed: null
    readonly property int ground: seed && seed.state === "ready" && place ? seed.ground(place.id) : -1
    // Places with a picture: [{ x, z, icon, seen }], and the one somebody picked.
    property var spots: []
    property var lastSpot: null
    signal spotPicked(var spot)

    // The block in the middle and how many dots a block gets.
    property real centreX: 0
    property real centreZ: 0
    property real zoom: 1
    // What is under the pointer: { x, z, bytes, lived, damaged } or null.
    property var under: null
    // And where nobody has been: { x, z, biome } or null.
    property var pointed: null

    readonly property real dots: Screen.devicePixelRatio
    readonly property real midX: (width - covered) / 2
    readonly property real midY: height / 2
    readonly property int level: Math.max(0, Math.min(12, Math.floor(Math.log2(1 / (zoom * dots)) + 0.5)))
    readonly property real nearest: 8
    readonly property real farthest: place ? Math.min(ground >= 0 ? 0.014 : 1, fitting() * 0.6) : 0.01

    // Where it is going. The map follows; without motion it is there at once.
    property real toX: 0
    property real toZ: 0
    property real toZoom: 1
    // While the wheel turns, this point of the world stays under the pointer.
    property var anchor: null
    property real speedX: 0
    property real speedZ: 0

    function screenX(x) { return (x - centreX) * zoom + midX }
    function screenY(z) { return (z - centreZ) * zoom + midY }
    function blockX(x) { return (x - midX) / zoom + centreX }
    function blockZ(y) { return (y - midY) / zoom + centreZ }

    // The zoom at which all of the land is on the screen.
    function fitting() {
        if (!place)
            return 1
        const w = Math.max(1, place.maxX - place.minX) * 512
        const h = Math.max(1, place.maxZ - place.minZ) * 512
        return Math.min((width - covered - 80) / w, (height - 80) / h)
    }
    function rest() {
        anchor = null
        speedX = speedZ = 0
    }
    function goTo(x, z, scale) {
        rest()
        toX = x
        toZ = z
        toZoom = Math.max(farthest, Math.min(nearest, scale))
        if (Theme.reduceMotion)
            arrive()
        else
            mover.running = true
    }
    function arrive() {
        centreX = toX
        centreZ = toZ
        zoom = toZoom
        rest()
        mover.running = false
    }
    function whole(atOnce) {
        if (!place || width <= 0)
            return
        // It opens on all of it, unless somebody went so far that home would be a dot: then on home and around it.
        if (atOnce && fitting() < 0.012) {
            goTo(place.spawnX, place.spawnZ, 0.1)
            arrive()
            return
        }
        const fit = Math.min(fitting(), 2)
        goTo((place.minX + place.maxX) * 256, (place.minZ + place.maxZ) * 256, fit)
        if (atOnce) {
            arrive()
            if (!Theme.reduceMotion) {
                // It settles into place from a little nearer.
                zoom = toZoom * 1.12
                mover.running = true
            }
        }
    }
    // Where the player stood when the world was saved.
    readonly property bool stoodHere: place !== null && place.player === true
    function goToPlayer() {
        if (stoodHere)
            goTo(place.playerX, place.playerZ, Math.max(1, toZoom))
    }
    function home() {
        if (place)
            goTo(place.spawnX, place.spawnZ, Math.max(1, toZoom))
    }
    function zoomBy(factor, x, y) {
        const next = Math.max(farthest, Math.min(nearest, toZoom * factor))
        speedX = speedZ = 0
        anchor = { x: x, y: y, worldX: blockX(x), worldZ: blockZ(y) }
        toZoom = next
        if (Theme.reduceMotion) {
            zoom = next
            hold()
            rest()
        } else {
            mover.running = true
        }
    }
    // Puts the anchored point back under the pointer.
    function hold() {
        centreX = anchor.worldX - (anchor.x - midX) / zoom
        centreZ = anchor.worldZ - (anchor.y - midY) / zoom
        toX = centreX
        toZ = centreZ
    }
    function push(dx, dz) {
        anchor = null
        toX += dx / zoom
        toZ += dz / zoom
        if (Theme.reduceMotion)
            arrive()
        else
            mover.running = true
    }
    // Not further than the land goes.
    function within() {
        if (!place)
            return
        if (ground >= 0) {
            // As far as Minecraft goes.
            toX = Math.max(-29999984, Math.min(29999984, toX))
            toZ = Math.max(-29999984, Math.min(29999984, toZ))
            return
        }
        toX = Math.max(place.minX * 512, Math.min(place.maxX * 512, toX))
        toZ = Math.max(place.minZ * 512, Math.min(place.maxZ * 512, toZ))
    }

    FrameAnimation {
        id: mover
        running: false
        onTriggered: {
            const dt = Math.min(0.05, frameTime)
            const near = 1 - Math.exp(-dt * 13)
            if (map.speedX !== 0 || map.speedZ !== 0) {
                map.toX += map.speedX * dt
                map.toZ += map.speedZ * dt
                const slow = Math.exp(-dt * 4.2)
                map.speedX *= slow
                map.speedZ *= slow
                map.within()
                map.centreX = map.toX
                map.centreZ = map.toZ
                if (Math.hypot(map.speedX, map.speedZ) * map.zoom < 12)
                    map.speedX = map.speedZ = 0
            }
            map.zoom *= Math.pow(map.toZoom / map.zoom, near)
            if (map.anchor) {
                map.hold()
            } else {
                map.within()
                map.centreX += (map.toX - map.centreX) * near
                map.centreZ += (map.toZ - map.centreZ) * near
            }
            const still = Math.abs(map.toZoom / map.zoom - 1) < 0.0008
                          && Math.hypot(map.toX - map.centreX, map.toZ - map.centreZ) * map.zoom < 0.3
            if (still && map.speedX === 0 && map.speedZ === 0)
                map.arrive()
        }
    }

    // The keyboard came here with a click, so no ring is drawn for it.
    property bool pressed: false
    onActiveFocusChanged: if (!activeFocus) pressed = false

    clip: true
    activeFocusOnTab: true
    Accessible.role: Accessible.Graphic
    Accessible.name: place ? qsTr("Map of %1").arg(place.name) : qsTr("Map")
    Accessible.description: under ? "" : qsTr("The largest areas are in the list beside it")

    Keys.onPressed: event => {
        pressed = false
        const step = 90
        let taken = true
        switch (event.key) {
        case Qt.Key_Left: push(-step, 0); break
        case Qt.Key_Right: push(step, 0); break
        case Qt.Key_Up: push(0, -step); break
        case Qt.Key_Down: push(0, step); break
        case Qt.Key_Plus: case Qt.Key_Equal: zoomBy(1.5, midX, midY); break
        case Qt.Key_Minus: zoomBy(1 / 1.5, midX, midY); break
        case Qt.Key_Home: home(); break
        default: taken = false
        }
        event.accepted = taken
    }

    // The same land looked at anew, after packing or a game, stays where it is.
    property string shownPlace: ""
    onPlaceChanged: {
        if (!place) {
            if (!view || view.folder.length === 0)
                shownPlace = ""
            return
        }
        const now = [view.folder, place.id, place.minX, place.minZ, place.maxX, place.maxZ].join("/")
        if (now === shownPlace)
            return
        shownPlace = now
        whole(true)
    }
    onWidthChanged: if (!placed) Qt.callLater(() => map.whole(true))
    readonly property bool placed: place !== null && width > 0 && zoomed
    property bool zoomed: false
    onZoomChanged: zoomed = true

    Rectangle {
        anchors.fill: parent
        color: Theme.sunken
    }

    Tiles {
        seeded: true
        host: map
        level: Math.min(7, map.level + 2)
    }
    Tiles {
        seeded: true
        host: map
        level: Math.min(7, map.level)
    }

    // The whole land from far away lies under everything, so what is not drawn yet is never a hole.
    Tiles {
        id: far
        host: map
        level: {
            if (!map.place)
                return 0
            const across = Math.max(map.place.maxX - map.place.minX, map.place.maxZ - map.place.minZ, 1)
            return Math.max(map.level, Math.ceil(Math.log2(across / 3)))
        }
        // With a seed the gaps are filled with what belongs there.
        visible: level !== map.level && map.ground < 0
    }
    Tiles {
        id: near
        host: map
        level: map.level
    }

    component Tiles: Item {
        id: layerItem
        property var host: null
        property int level: 0
        // What the seed gives, not what is there.
        property bool seeded: false
        readonly property real span: 512 * Math.pow(2, level)
        // A changed region gives its picture a new name, a few at a time.
        property var turned: ({})
        // Which squares show.
        readonly property string range: {
            if (!host.place || !host.view || host.width <= 0)
                return ""
            if (seeded) {
                if (host.ground < 0 || host.shows !== "land")
                    return ""
                return [host.seed.pictures, host.ground, level, Math.floor(host.blockX(0) / span), Math.floor(host.blockZ(0) / span),
                        Math.floor(host.blockX(host.width) / span), Math.floor(host.blockZ(host.height) / span)].join("/")
            }
            if (host.view.map.length === 0)
                return ""
            const p = host.place
            const x0 = Math.max(Math.floor(p.minX * 512 / span), Math.floor(host.blockX(0) / span))
            const z0 = Math.max(Math.floor(p.minZ * 512 / span), Math.floor(host.blockZ(0) / span))
            const x1 = Math.min(Math.ceil(p.maxX * 512 / span) - 1, Math.floor(host.blockX(host.width) / span))
            const z1 = Math.min(Math.ceil(p.maxZ * 512 / span) - 1, Math.floor(host.blockZ(host.height) / span))
            return [host.view.map, host.dimension, level, x0, z0, x1, z1].join("/")
        }
        anchors.fill: parent

        function sync() {
            const next = {}
            if (range.length > 0) {
                const [name, dimension, lv, x0, z0, x1, z1] = range.split("/").map(Number)
                for (let z = z0; z <= z1; z++)
                    for (let x = x0; x <= x1; x++)
                        next[[name, dimension, lv, x, z].join("/")] = { x: x, z: z }
            }
            for (let i = squares.count - 1; i >= 0; i--) {
                const id = squares.get(i).id
                if (next[id] === undefined)
                    squares.remove(i)
                else
                    delete next[id]
            }
            for (const id in next)
                squares.append({ id: id, tileX: next[id].x, tileZ: next[id].z })
        }
        onRangeChanged: sync()
        Component.onCompleted: sync()

        ListModel {
            id: squares
        }
        Connections {
            target: layerItem.host.view
            function onRegionReady(dimension, x, z) {
                if (layerItem.seeded || dimension !== layerItem.host.dimension)
                    return
                const side = Math.pow(2, layerItem.level)
                layerItem.waiting[Math.floor(x / side) + "/" + Math.floor(z / side)] = true
                if (!gather.running)
                    gather.start()
            }
        }
        property var waiting: ({})
        Timer {
            id: gather
            interval: 200
            onTriggered: {
                const now = Object.assign({}, layerItem.turned)
                for (const key in layerItem.waiting)
                    now[key] = (now[key] || 0) + 1
                layerItem.waiting = ({})
                layerItem.turned = now
            }
        }

        Repeater {
            model: squares

            Image {
                required property string id
                required property int tileX
                required property int tileZ
                readonly property int turn: layerItem.turned[tileX + "/" + tileZ] || 0

                // Edges on whole dots, so no line shows between two squares.
                x: Math.round(layerItem.host.screenX(tileX * layerItem.span))
                y: Math.round(layerItem.host.screenY(tileZ * layerItem.span))
                width: Math.round(layerItem.host.screenX((tileX + 1) * layerItem.span)) - x
                height: Math.round(layerItem.host.screenY((tileZ + 1) * layerItem.span)) - y
                asynchronous: true
                cache: false
                retainWhileLoading: true
                // Blocks are square up close, as they are in the game.
                smooth: layerItem.host.zoom * layerItem.host.dots < 2
                source: {
                    const p = id.split("/")
                    return "image://worldmap/%1/%2/%3/%4/%5/%6/%7".arg(p[0]).arg(p[1]).arg(layerItem.seeded ? "seed" : layerItem.host.shows).arg(p[2]).arg(p[3]).arg(p[4]).arg(turn)
                }
                opacity: status === Image.Ready || shown ? 1 : 0
                property bool shown: false
                onStatusChanged: if (status === Image.Ready) shown = true

                Behavior on opacity {
                    NumberAnimation { duration: Theme.normal }
                }
            }
        }
    }

    // Where the player came into the world, or what homeName says.
    Item {
        visible: map.place !== null && !map.place.left
        x: map.place ? Math.round(map.screenX(map.place.spawnX)) : 0
        y: map.place ? Math.round(map.screenY(map.place.spawnZ)) : 0

        Rectangle {
            anchors.centerIn: parent
            width: 22
            height: 22
            radius: 11
            color: Theme.artTag
            border.width: 1
            border.color: Theme.onArtLineStrong

            Icon {
                anchors.centerIn: parent
                name: "house"
                size: 12
                color: Theme.onArt
            }
        }
    }

    Item {
        objectName: "worldMapPlayer"
        visible: map.stoodHere
        x: visible ? Math.round(map.screenX(map.place.playerX)) : 0
        y: visible ? Math.round(map.screenY(map.place.playerZ)) : 0
        z: 2

        Rectangle {
            anchors.centerIn: parent
            width: 26
            height: 26
            radius: 13
            color: Theme.artTag
            border.width: 2
            border.color: Theme.onArt

            Icon {
                anchors.centerIn: parent
                name: "user"
                size: 14
                color: Theme.onArt
            }
        }
    }

    Repeater {
        model: map.marks

        Item {
            id: mark
            required property var modelData
            required property int index
            readonly property bool on: map.lit === index
            x: Math.round(map.screenX(modelData.x))
            y: Math.round(map.screenY(modelData.z))
            z: on ? 1 : 0

            Rectangle {
                anchors.centerIn: parent
                // As big as the chunks it stands for once one can see them.
                readonly property real least: mark.on ? 16 : 10
                width: Math.max(least, mark.modelData.wide * map.zoom + 4)
                height: Math.max(least, mark.modelData.deep * map.zoom + 4)
                radius: Math.max(width, height) <= 16 ? 8 : 3
                color: mark.on ? Theme.alpha(Theme.magenta, 0.25) : "transparent"
                border.width: 2
                border.color: mark.on ? Theme.magenta : Theme.onArt
                opacity: mark.on ? 1 : 0.75

            }
        }
    }

    Repeater {
        model: map.spots

        Item {
            id: spot
            required property var modelData
            readonly property bool on: map.lastSpot !== null && map.lastSpot.x === modelData.x && map.lastSpot.z === modelData.z
            objectName: "mapSpot"
            x: Math.round(map.screenX(modelData.x))
            y: Math.round(map.screenY(modelData.z))
            z: on ? 2 : 1
            visible: x > -20 && y > -20 && x < map.width + 20 && y < map.height + 20

            Rectangle {
                anchors.centerIn: parent
                width: spot.on ? 30 : 24
                height: width
                radius: width / 2
                color: Theme.artTag
                border.width: spot.on ? 2 : 1
                border.color: spot.on ? Theme.accent : Theme.onArtLineStrong
                // Somebody has been there.
                opacity: spot.modelData.seen && !spot.on ? 0.55 : 1

                Icon {
                    anchors.centerIn: parent
                    name: spot.modelData.icon
                    size: spot.on ? 16 : 13
                    color: Theme.onArt
                }
                HoverHandler {
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    gesturePolicy: TapHandler.ReleaseWithinBounds
                    onTapped: map.spotPicked(spot.modelData)
                }
            }
        }
    }

    // The chunk under the pointer.
    Rectangle {
        visible: map.under !== null && map.zoom >= 0.75 && !drag.active
        x: map.under ? Math.round(map.screenX(map.under.x)) : 0
        y: map.under ? Math.round(map.screenY(map.under.z)) : 0
        width: Math.round(16 * map.zoom)
        height: width
        color: "transparent"
        border.width: 1
        border.color: Theme.onArtLineStrong
    }

    HoverHandler {
        id: hover
        cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        onPointChanged: look.restart()
        onHoveredChanged: if (!hovered) map.under = map.pointed = null
    }
    // Asked for when the pointer rests, not for each step of it.
    Timer {
        id: look
        interval: 40
        onTriggered: {
            if (!hover.hovered || !map.view)
                return
            const p = hover.point.position
            const found = map.view.at(map.dimension, map.blockX(p.x), map.blockZ(p.y))
            map.under = found.x === undefined ? null : found
            const x = Math.floor(map.blockX(p.x))
            const z = Math.floor(map.blockZ(p.y))
            map.pointed = map.under === null && map.ground >= 0 ? { x: x, z: z, biome: map.seed.biome(map.place.id, x, z) } : null
        }
    }
    DragHandler {
        id: drag
        target: null
        property real fromX: 0
        property real fromZ: 0
        onActiveChanged: {
            if (active) {
                map.rest()
                mover.running = false
                map.toZoom = map.zoom
                fromX = map.centreX
                fromZ = map.centreZ
                return
            }
            const v = centroid.velocity
            // Thrown: it goes on and slows down. Let go of: it stays.
            if (!Theme.reduceMotion && Math.hypot(v.x, v.y) > 120) {
                map.speedX = -v.x / map.zoom
                map.speedZ = -v.y / map.zoom
                mover.running = true
            }
        }
        onActiveTranslationChanged: {
            if (!active)
                return
            map.toX = fromX - activeTranslation.x / map.zoom
            map.toZ = fromZ - activeTranslation.y / map.zoom
            map.within()
            map.centreX = map.toX
            map.centreZ = map.toZ
        }
    }
    WheelHandler {
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: event => {
            const turn = event.angleDelta.y !== 0 ? event.angleDelta.y / 120 : event.pixelDelta.y / 60
            map.zoomBy(Math.pow(1.35, turn), event.x, event.y)
        }
    }
    PinchHandler {
        target: null
        property real last: 1
        onActiveChanged: last = 1
        onActiveScaleChanged: {
            if (!active)
                return
            map.zoomBy(activeScale / last, centroid.position.x, centroid.position.y)
            last = activeScale
        }
    }
    TapHandler {
        onTapped: {
            map.pressed = true
            map.forceActiveFocus(Qt.MouseFocusReason)
        }
        onDoubleTapped: (point) => map.zoomBy(2, point.position.x, point.position.y)
    }

    Rectangle {
        anchors.fill: parent
        color: "transparent"
        border.width: 2
        border.color: Theme.accent
        radius: Theme.radiusXl
        visible: map.activeFocus && !map.pressed
    }
}
