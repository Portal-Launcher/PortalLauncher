import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../instance/InstanceWords.js" as InstanceWords
import "../Format.js" as Format

// What takes up the space in a world: its map, and beside it where the size is, what makes it big
// and what can be done about it.
T.Popup {
    id: sheet

    property var instance: null
    property string folder: ""
    property string worldName: ""

    readonly property bool narrow: width < 820
    readonly property real sideWidth: narrow ? width : Math.min(348, width * 0.36)
    property int dimension: 0
    property string layer: "land"
    readonly property var place: space.dimensions.length > dimension ? space.dimensions[dimension] : null
    // Asked again as the reading goes on.
    property var heavy: []
    property var longest: ({})
    readonly property bool reading: space.progress < 1
    // Why nothing goes on being read, when something holds it up.
    readonly property string heldUp: space.busy === "tighten" ? qsTr("Portal is packing this world. The map continues when that's done.")
                                     : space.open ? qsTr("Minecraft has this world open. This is the map from last time.")
                                     : space.waiting ? qsTr("The rest of the map is drawn when the game is closed.") : ""
    readonly property string notAll: heldUp.length > 0 ? heldUp : qsTr("Not all of this world could be read.")

    // It opens as the map, on where the player stood, or as what takes up the space.
    property bool asMap: false
    property bool finding: false
    // What the seed gives beyond the land that is there. Asked for each time: it gives things away.
    property bool seedOn: false
    function show(inst, world, forSize) {
        instance = inst
        asMap = forSize !== true
        finding = asMap
        folder = world.folder
        worldName = world.name
        dimension = 0
        seedOn = false
        layer = asMap ? "land" : "size"
        // A place that was picked in the world before is none of this one.
        map.lit = -1
        open()
        findPlayer()
    }
    function findPlayer() {
        if (!finding || space.state !== "ready")
            return
        finding = false
        const there = space.dimensions.findIndex(d => d.player === true)
        if (there < 0)
            return
        dimension = there
        // After the map has put itself on the land it was given.
        Qt.callLater(() => map.goToPlayer())
    }
    function lab(c) {
        if (c.layer !== undefined) layer = c.layer
        if (c.dimension !== undefined) dimension = c.dimension
        if (c.zoom !== undefined) map.goTo(c.x || 0, c.z || 0, c.zoom)
        if (c.lit !== undefined) go(c.lit)
        if (c.seed !== undefined) seedOn = c.seed
        if (c.fresh !== undefined) places.fresh = c.fresh
        if (c.kind !== undefined) places.choose(seed.places.find(p => p.kind === c.kind))
        if (c.tighten === true) space.tighten()
        return JSON.stringify({ state: space.state, mapping: space.mapping, progress: space.progress, open: space.open, kinds: space.kinds,
                                dimensions: space.dimensions, findings: space.findings, heavy: heavy, longest: longest, level: map.level, zoom: map.zoom,
                                seed: { state: seed.state, agreement: places.agreement, places: seed.places, marks: seed.marks.length } })
    }
    function look() {
        heavy = space.heavy(dimension).slice(0, 8)
        // Said once all of it has been read, or it would wander about.
        longest = reading ? ({}) : space.longest(dimension)
    }
    function goToLongest() {
        layer = "lived"
        map.lit = -1
        map.goTo(longest.x, longest.z, 1)
    }
    function go(index) {
        const at = heavy[index]
        if (!at)
            return
        map.lit = index
        map.goTo(at.x, at.z, Math.min(2.5, Math.min(map.width / at.wide, map.height / at.deep) / 3))
    }
    // Grey is only what has no name of its own. With more kinds than colours the small ones get them again, paler.
    function toneOf(kind, index) {
        if (kind === "rest")
            return Theme.textDim
        const tone = Theme.series[index % Theme.series.length]
        return index < Theme.series.length ? tone : Qt.alpha(tone, 0.5)
    }
    // Hours are what people know; under one, minutes.
    function span(seconds) {
        if (seconds < 0)
            return ""
        if (seconds < 60)
            return qsTr("less than a minute here")
        if (seconds < 3600)
            return qsTr("%1 min here").arg(Math.round(seconds / 60))
        return qsTr("%1 h here").arg(Format.number(seconds / 3600, seconds < 36000 ? 1 : 0))
    }

    parent: T.Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: Math.round((parent.height - height) / 2)
    width: Math.min(1500, parent.width - 48)
    height: Math.min(980, parent.height - 48)
    modal: true
    focus: true
    padding: 0
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    enter: PopupEnter {}
    exit: DialogExit {}

    readonly property FocusReturn keeper: FocusReturn { popup: sheet }
    onAboutToShow: keeper.take()
    onOpened: {
        // The keys work at once; the ring comes with the first of them.
        map.pressed = true
        map.forceActiveFocus(Qt.OtherFocusReason)
    }
    onClosed: {
        keeper.give()
        // The reading stops and the pictures are let go of.
        folder = ""
    }

    T.Overlay.modal: Rectangle {
        color: Theme.scrim
        Behavior on opacity {
            NumberAnimation { duration: Theme.normal }
        }
    }
    background: Item {
        SoftShadow {
            anchors.fill: panel
            offset.y: 24
            radius: panel.radius
            blur: 60
            color: Theme.shadowHigh
        }
        Rectangle {
            id: panel
            anchors.fill: parent
            radius: Theme.radiusXl
            color: Theme.surface
        }
    }

    WorldSpaceView {
        id: space
        instance: sheet.instance
        folder: sheet.folder
        worldName: sheet.worldName
        onProgressed: sheet.look()
        onChanged: {
            if (space.state === "ready" && sheet.dimension >= space.dimensions.length)
                sheet.dimension = 0
            sheet.findPlayer()
        }
    }
    SeedView {
        id: seed
        instance: sheet.instance
        folder: sheet.folder
        on: sheet.seedOn && sheet.folder.length > 0
    }
    onDimensionChanged: {
        map.lit = -1
        look()
    }

    contentItem: Item {
        objectName: "worldSpace"
        Accessible.role: Accessible.Dialog
        Accessible.name: sheet.asMap ? qsTr("Map of %1").arg(sheet.worldName) : qsTr("What takes up space in %1").arg(sheet.worldName)

        Item {
            id: stage
            width: sheet.narrow ? parent.width : parent.width - sheet.sideWidth
            height: sheet.narrow ? Math.round(parent.height * 0.5) : parent.height

            WorldMap {
                id: map
                objectName: "worldMap"
                anchors.fill: parent
                visible: sheet.place !== null && sheet.place.regions > 0
                view: space
                dimension: sheet.dimension
                shows: sheet.layer
                seed: places.usable ? seed : null
                spots: sheet.layer === "land" ? places.spots : []
                lastSpot: places.picked
                onSpotPicked: spot => places.pick(spot)
                marks: sheet.layer === "size" || lit >= 0 ? sheet.heavy : []

                // The sheet's own corners. Drawn again only when the map moves.
                layer.enabled: true
                layer.effect: ShaderEffect {
                    property real zoom: 1
                    property real scrim: 0
                    property real scrimFrom: 0
                    property real scrimTo: 1
                    property color scrimTone: "black"
                    property real dim: 0
                    property vector2d size: Qt.vector2d(width, height)
                    property vector2d crop: Qt.vector2d(1, 1)
                    property vector4d radii: Qt.vector4d(Theme.radiusXl, sheet.narrow ? Theme.radiusXl : 0, 0, sheet.narrow ? 0 : Theme.radiusXl)
                    fragmentShader: "../shaders/cover.frag.qsb"
                }
            }

            // Listing: a moment, also for a big world.
            Column {
                visible: space.state === "listing"
                anchors.centerIn: parent
                spacing: 12
                Spinner {
                    anchors.horizontalCenter: parent.horizontalCenter
                }
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("Looking at the world")
                    color: Theme.textMuted
                }
            }
            EmptyState {
                visible: space.state === "missing" || (space.state === "ready" && !map.visible)
                anchors.centerIn: parent
                width: Math.min(360, parent.width - 48)
                iconName: "map"
                title: space.state === "missing" ? qsTr("World not found") : qsTr("Nothing generated here yet")
                detail: space.state === "missing" ? qsTr("Its folder was moved or deleted.") : qsTr("Minecraft generates the land when a player goes there.")
            }

            // Layers
            Item {
                x: 16
                y: 16
                width: parent.width - 32
                height: 40

                Segmented {
                    id: layers
                    objectName: "worldLayers"
                    visible: map.visible
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    value: sheet.layer
                    options: [
                        { value: "land", icon: "map", label: sheet.narrow ? "" : qsTr("Land"), tip: qsTr("The world from above") },
                        { value: "size", icon: "hard-drive", label: sheet.narrow ? "" : qsTr("Size"), tip: qsTr("How much space each area takes up") },
                        { value: "lived", icon: "footprints", label: sheet.narrow ? "" : qsTr("Time"), tip: qsTr("How long players have spent in each area") }
                    ]
                    onPicked: value => sheet.layer = value
                }
            }

            // What the colours mean and what is under the pointer
            Row {
                x: 16
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 16
                spacing: 8
                visible: map.visible

                Rectangle {
                    visible: sheet.layer !== "land"
                    height: 32
                    width: legend.width + 24
                    radius: Theme.radius
                    color: Theme.artTag

                    Row {
                        id: legend
                        x: 12
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8

                        Label {
                            text: sheet.layer === "size" ? qsTr("small") : qsTr("a minute")
                            role: "small"
                            color: Theme.onArtMuted
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Rectangle {
                            id: ramp
                            width: 96
                            height: 8
                            radius: 4
                            anchors.verticalCenter: parent.verticalCenter
                            readonly property var colours: space.ramp(sheet.layer === "land" ? "size" : sheet.layer)
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0; color: ramp.colours[0] || "black" }
                                GradientStop { position: 0.33; color: ramp.colours[1] || "black" }
                                GradientStop { position: 0.67; color: ramp.colours[2] || "black" }
                                GradientStop { position: 1; color: ramp.colours[3] || "black" }
                            }
                        }
                        Label {
                            text: sheet.layer === "size" ? qsTr("256 KB a chunk") : qsTr("100 hours")
                            role: "small"
                            color: Theme.onArtMuted
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }
                SeedChip {
                    seed: seed
                    spot: sheet.layer === "land" ? places.picked : null
                }
                Rectangle {
                    height: 32
                    visible: map.under !== null || map.pointed !== null
                    width: read.implicitWidth + 24
                    radius: Theme.radius
                    color: Theme.artTag

                    Label {
                        id: read
                        x: 12
                        anchors.verticalCenter: parent.verticalCenter
                        role: "small"
                        tabular: true
                        color: Theme.onArt
                        text: {
                            const u = map.under
                            if (!u)
                                return map.pointed ? qsTr("%1, %2: ").arg(map.pointed.x).arg(map.pointed.z) + map.pointed.biome : ""
                            return qsTr("%1, %2: ").arg(u.x).arg(u.z) + [u.damaged ? qsTr("cannot be read") : InstanceWords.bytes(u.bytes),
                                    u.lived === 0 ? qsTr("no time recorded") : sheet.span(u.lived)].filter(t => t.length > 0).join(", ")
                        }
                    }
                }
            }

            Column {
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 16
                visible: map.visible
                spacing: 6

                Repeater {
                    model: [
                        { icon: "user", tip: qsTr("Where you stood last"), act: () => map.goToPlayer(), off: !map.stoodHere },
                        { icon: "house", tip: map.homeName, act: () => map.home() },
                        { icon: "maximize", tip: qsTr("Show the whole map"), act: () => map.whole(false) },
                        { icon: "plus", tip: qsTr("Closer"), act: () => map.zoomBy(2, map.midX, map.midY) },
                        { icon: "minus", tip: qsTr("Further away"), act: () => map.zoomBy(0.5, map.midX, map.midY) }
                    ]
                    Rectangle {
                        required property var modelData
                        visible: modelData.off !== true
                        width: 34
                        height: 34
                        radius: Theme.radius
                        color: Theme.artTag
                        IconButton {
                            anchors.fill: parent
                            onImage: true
                            iconName: parent.modelData.icon
                            tip: parent.modelData.tip
                            onClicked: parent.modelData.act()
                        }
                    }
                }
            }

            // Why the map is not all there, when it is not
            Rectangle {
                readonly property string said: sheet.heldUp.length > 0 ? sheet.heldUp
                                               : space.mapping && space.progress < 1 ? qsTr("Drawing the map, %1%").arg(Math.floor(space.progress * 100)) : ""
                anchors.horizontalCenter: parent.horizontalCenter
                y: 68
                visible: map.visible && opacity > 0
                opacity: said.length > 0 ? 1 : 0
                width: Math.min(parent.width - 32, stateWords.implicitWidth + 28)
                height: 30
                radius: 15
                color: Theme.artTag

                Behavior on opacity {
                    NumberAnimation { duration: Theme.slow }
                }
                Label {
                    id: stateWords
                    property string last: ""
                    x: 14
                    width: parent.width - 28
                    anchors.verticalCenter: parent.verticalCenter
                    // It keeps its words while it fades.
                    text: parent.said.length > 0 ? parent.said : last
                    onTextChanged: { if (parent.said.length > 0) last = parent.said }
                    role: "small"
                    tabular: true
                    color: Theme.onArt
                    elide: Text.ElideRight
                }
            }
        }

        Flickable {
            id: side
            x: sheet.narrow ? 0 : stage.width
            y: sheet.narrow ? stage.height : 0
            width: sheet.sideWidth
            height: parent.height - y
            contentHeight: about.height
            boundsBehavior: Flickable.StopAtBounds
            clip: true

            SmoothWheel {
                flickable: side
            }
            T.ScrollBar.vertical: ScrollBar {}

            Column {
                id: about
                width: side.width
                topPadding: 20
                bottomPadding: 24
                spacing: 22

                Item {
                    x: 20
                    width: parent.width - 40
                    height: lead.height

                    Column {
                        id: lead
                        width: parent.width - 40
                        spacing: 4

                        Label {
                            objectName: "worldName"
                            width: parent.width
                            text: sheet.worldName
                            role: "display"
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                        }
                        Label {
                            width: parent.width
                            text: space.state === "ready" ? InstanceWords.bytes(space.bytes) : " "
                            role: "heading"
                            tabular: true
                        }
                        Label {
                            width: parent.width
                            visible: text.length > 0
                            text: space.minecraft.length > 0 ? qsTr("Last played in Minecraft %1").arg(space.minecraft) : ""
                            role: "small"
                            color: Theme.textMuted
                        }
                        // Not a live map.
                        Label {
                            objectName: "worldMapAsOf"
                            width: parent.width
                            visible: space.state === "ready" && map.visible
                            text: qsTr("The map is as of your last evening in it.")
                            role: "small"
                            color: Theme.textMuted
                            wrapMode: Text.WordWrap
                            elide: Text.ElideNone
                        }
                    }
                    IconButton {
                        anchors.right: parent.right
                        anchors.rightMargin: -8
                        iconName: "x"
                        tip: qsTr("Close")
                        onClicked: sheet.close()
                    }
                }

                Column {
                    x: 8
                    width: parent.width - 16
                    visible: space.dimensions.length > 0
                    spacing: 2

                    Label {
                        x: 12
                        text: qsTr("Dimensions")
                        role: "group"
                        color: Theme.textDim
                        bottomPadding: 4
                    }
                    Repeater {
                        model: space.dimensions

                        SpaceRow {
                            required property var modelData
                            objectName: "worldDimension"
                            title: modelData.left ? qsTr("%1, left over").arg(modelData.name) : modelData.name
                            value: InstanceWords.bytes(modelData.bytes)
                            share: space.bytes > 0 ? modelData.bytes / space.bytes : 0
                            chosen: sheet.dimension === modelData.index
                            onPicked: sheet.dimension = modelData.index
                        }
                    }
                }

                Column {
                    x: 8
                    width: parent.width - 16
                    visible: sheet.asMap && space.state === "ready" && sheet.place !== null && map.visible
                    spacing: 2

                    Label {
                        x: 12
                        text: qsTr("Not found yet")
                        role: "group"
                        color: Theme.textDim
                        bottomPadding: 4
                    }
                    Item {
                        width: parent.width
                        height: Math.max(36, offer.height + 8)
                        Column {
                            id: offer
                            x: 12
                            width: parent.width - 24 - giveAway.width - 12
                            anchors.verticalCenter: parent.verticalCenter
                            Label {
                                width: parent.width
                                text: qsTr("Show what the seed has")
                                wrapMode: Text.WordWrap
                            }
                            Label {
                                width: parent.width
                                visible: !sheet.seedOn
                                text: qsTr("Land and structures nobody has seen. This gives things away.")
                                role: "small"
                                color: Theme.textMuted
                                wrapMode: Text.WordWrap
                            }
                        }
                        Switch {
                            id: giveAway
                            objectName: "worldSeed"
                            anchors.right: parent.right
                            anchors.rightMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            checked: sheet.seedOn
                            Accessible.name: qsTr("Show what the seed has")
                            onToggled: {
                                sheet.seedOn = checked
                                if (checked)
                                    sheet.layer = "land"
                            }
                        }
                    }
                    Item {
                        width: parent.width
                        height: 44
                        visible: seed.state === "reading"
                        Spinner {
                            id: checking
                            x: 12
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            x: checking.x + checking.width + 10
                            width: parent.width - x - 12
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Checking the seed against your world")
                            color: Theme.textMuted
                            elide: Text.ElideRight
                        }
                    }
                    SeedPlaces {
                        id: places
                        width: parent.width
                        visible: sheet.seedOn && seed.state !== "reading"
                        seed: seed
                        map: map
                        place: sheet.place
                        walked: true
                        fromX: sheet.place ? (sheet.place.player ? sheet.place.playerX : sheet.place.spawnX) : 0
                        fromZ: sheet.place ? (sheet.place.player ? sheet.place.playerZ : sheet.place.spawnZ) : 0
                    }
                }

                Column {
                    x: 20
                    width: parent.width - 40
                    visible: space.state === "ready"
                    spacing: 10

                    Label {
                        text: qsTr("What you can do")
                        role: "group"
                        color: Theme.textDim
                    }
                    Item {
                        visible: space.lately.length > 0
                        width: parent.width
                        height: lately.height
                        Label {
                            id: lately
                            objectName: "worldLately"
                            width: parent.width
                            text: space.lately
                            wrapMode: Text.WordWrap
                            elide: Text.ElideNone
                            Accessible.role: Accessible.StaticText
                        }
                    }
                    Label {
                        visible: space.findings.length === 0 && space.lately.length === 0
                        width: parent.width
                        text: sheet.reading ? (space.mapping ? qsTr("Still reading. Nothing so far.") : sheet.notAll) : qsTr("Nothing to clean up. All of this is your world.")
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                    }
                    Repeater {
                        model: space.findings

                        Rectangle {
                            id: finding
                            required property var modelData
                            width: parent.width
                            height: words.height + 24
                            radius: Theme.radius
                            color: Theme.raised
                            border.width: 1
                            border.color: Theme.line

                            Column {
                                id: words
                                x: 12
                                y: 12
                                width: parent.width - 24
                                spacing: 4

                                Item {
                                    width: parent.width
                                    height: headline.height
                                    Label {
                                        id: headline
                                        width: parent.width - size.width - 8
                                        text: finding.modelData.title
                                        role: "strong"
                                        wrapMode: Text.WordWrap
                                    }
                                    Label {
                                        id: size
                                        anchors.right: parent.right
                                        visible: finding.modelData.bytes > 0
                                        text: visible ? InstanceWords.bytes(finding.modelData.bytes) : ""
                                        tabular: true
                                        color: Theme.textMuted
                                    }
                                }
                                Label {
                                    width: parent.width
                                    text: finding.modelData.detail
                                    role: "small"
                                    color: Theme.textMuted
                                    wrapMode: Text.WordWrap
                                    lineHeight: 1.25
                                }
                                Button {
                                    objectName: "worldFinding"
                                    visible: (finding.modelData.action || "").length > 0 && !packing.visible
                                    size: "sm"
                                    text: finding.modelData.button || ""
                                    busy: space.busy.length > 0
                                    enabled: !space.open
                                    tip: space.open ? qsTr("Close the world first") : ""
                                    onClicked: finding.modelData.action === "farView" ? space.farViewToBin() : space.tighten()
                                }
                                Column {
                                    id: packing
                                    objectName: "worldPacking"
                                    visible: finding.modelData.action === "tighten" && space.busy === "tighten"
                                    width: parent.width
                                    topPadding: 6
                                    spacing: 8

                                    Label {
                                        text: qsTr("Packing, %1%").arg(Math.floor(space.busyProgress * 100))
                                        role: "small"
                                        tabular: true
                                    }
                                    ProgressBar {
                                        width: parent.width
                                        implicitHeight: 3
                                        value: space.busyProgress
                                    }
                                }
                            }
                        }
                    }
                    Button {
                        size: "sm"
                        variant: "ghost"
                        iconName: "folder-open"
                        text: qsTr("Open folder")
                        onClicked: space.openFolder()
                    }
                }

                Column {
                    x: 20
                    width: parent.width - 40
                    visible: space.kinds.length > 0
                    spacing: 8

                    Label {
                        text: qsTr("By type")
                        role: "group"
                        color: Theme.textDim
                    }
                    Row {
                        id: bar
                        width: parent.width
                        height: 10
                        spacing: 2

                        Repeater {
                            model: space.kinds
                            Rectangle {
                                required property var modelData
                                required property int index
                                // Each gets two dots to be seen at all, and the rest is shared by size.
                                readonly property real room: bar.width - space.kinds.length * 4 + 2
                                height: 10
                                radius: 2
                                width: 2 + room * modelData.bytes / Math.max(1, space.bytes)
                                color: sheet.toneOf(modelData.kind, index)
                            }
                        }
                    }
                    Repeater {
                        model: space.kinds
                        Item {
                            required property var modelData
                            required property int index
                            width: parent.width
                            height: 20
                            Accessible.role: Accessible.StaticText
                            Accessible.name: qsTr("%1, %2").arg(modelData.name).arg(InstanceWords.bytes(modelData.bytes))

                            Rectangle {
                                width: 8
                                height: 8
                                radius: 2
                                anchors.verticalCenter: parent.verticalCenter
                                color: sheet.toneOf(modelData.kind, index)
                            }
                            Label {
                                x: 18
                                width: parent.width - x - amount.width - 10
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.name
                                elide: Text.ElideRight
                            }
                            Label {
                                id: amount
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                text: InstanceWords.bytes(modelData.bytes)
                                tabular: true
                                color: Theme.textMuted
                            }
                        }
                    }
                }

                Column {
                    x: 8
                    width: parent.width - 16
                    visible: sheet.longest.seconds !== undefined
                    spacing: 2

                    Label {
                        x: 12
                        text: qsTr("Where most time was spent")
                        role: "group"
                        color: Theme.textDim
                        bottomPadding: 4
                    }
                    SpaceRow {
                        objectName: "worldLongest"
                        title: sheet.longest.where || ""
                        value: sheet.longest.seconds === undefined ? "" : sheet.longest.seconds < 2700 ? qsTr("%1 min").arg(Math.round(sheet.longest.seconds / 60)) : sheet.longest.seconds < 5400 ? qsTr("about an hour") : qsTr("%1 h").arg(Math.round(sheet.longest.seconds / 3600))
                        tip: qsTr("Show it on the map")
                        onPicked: sheet.goToLongest()
                    }
                }

                Column {
                    x: 8
                    width: parent.width - 16
                    visible: sheet.heavy.length > 0 || (sheet.place !== null && sheet.place.regions > 0 && !sheet.reading)
                    spacing: 2

                    Label {
                        x: 12
                        text: qsTr("Largest areas")
                        role: "group"
                        color: Theme.textDim
                        bottomPadding: 4
                    }
                    Label {
                        x: 12
                        width: parent.width - 24
                        visible: sheet.heavy.length > 0 && sheet.reading
                        text: space.mapping ? qsTr("Still reading. A heavier one may turn up.") : sheet.notAll
                        role: "small"
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        bottomPadding: 4
                    }
                    Label {
                        x: 12
                        width: parent.width - 24
                        visible: sheet.heavy.length === 0
                        text: qsTr("None stands out. The size is spread over all of the land.")
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                    }
                    Repeater {
                        model: sheet.heavy.slice(0, 5)

                        SpaceRow {
                            required property var modelData
                            required property int index
                            objectName: "worldHeavy"
                            title: modelData.why
                            detail: modelData.where
                            value: InstanceWords.bytes(modelData.bytes)
                            chosen: map.lit === index
                            tip: qsTr("Show it on the map")
                            onPicked: sheet.go(index)
                        }
                    }
                }
            }
        }
        Rectangle {
            x: sheet.narrow ? 0 : stage.width
            y: sheet.narrow ? stage.height : 0
            width: sheet.narrow ? parent.width : 1
            height: sheet.narrow ? 1 : parent.height
            color: Theme.line
        }
    }
}
