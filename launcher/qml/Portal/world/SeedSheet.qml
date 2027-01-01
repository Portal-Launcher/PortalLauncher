import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// A seed before anybody plays it: the land it gives, what is near spawn, and a search for one that
// has what a player wants.
T.Popup {
    id: sheet

    property var instance: null
    readonly property bool narrow: width < 820
    readonly property real sideWidth: narrow ? width : Math.min(360, width * 0.38)
    property int dimension: 0
    readonly property var place: seed.dimensions.length > dimension ? seed.dimensions[dimension] : null
    property var wishes: []
    property var biomes: []
    property var wanted: []
    property string biome: ""
    property int reach: 1000

    function show(inst) {
        instance = inst
        open()
    }
    function lab(c) {
        if (c.seed !== undefined) { field.text = c.seed; seed.type(c.seed) }
        if (c.dimension !== undefined) dimension = c.dimension
        if (c.wanted !== undefined) wanted = c.wanted
        if (c.biome !== undefined) biome = c.biome
        if (c.search === true) find()
        if (c.kind !== undefined) places.choose(seed.places.find(p => p.kind === c.kind))
        return JSON.stringify({ state: seed.state, seed: seed.seed, searching: seed.searching, tried: seed.tried, places: seed.places, marks: seed.marks.length })
    }
    function find() {
        seed.search(wanted, biome, reach)
    }

    parent: T.Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: Math.round((parent.height - height) / 2)
    width: Math.min(1400, parent.width - 48)
    height: Math.min(920, parent.height - 48)
    modal: true
    focus: true
    padding: 0
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    enter: PopupEnter {}
    exit: DialogExit {}

    readonly property FocusReturn keeper: FocusReturn { popup: sheet }
    onAboutToShow: keeper.take()
    onOpened: field.forceActiveFocus(Qt.OtherFocusReason)
    onClosed: {
        seed.stopSearch()
        keeper.give()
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

    SeedView {
        id: seed
        instance: sheet.instance
        on: sheet.visible
        onFound: {
            field.text = seed.seed
            sheet.dimension = 0
        }
        onChanged: {
            if (sheet.wishes.length === 0 && seed.state !== "off" && seed.state !== "version") {
                sheet.wishes = seed.wishes()
                sheet.biomes = [{ value: "", label: qsTr("Any biome") }].concat(seed.biomes())
            }
        }
    }

    contentItem: Item {
        objectName: "seedSheet"
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Look at a seed")

        Item {
            id: stage
            width: sheet.narrow ? parent.width : parent.width - sheet.sideWidth
            height: sheet.narrow ? Math.round(parent.height * 0.5) : parent.height

            WorldMap {
                id: map
                objectName: "seedMap"
                anchors.fill: parent
                visible: sheet.place !== null
                view: seed
                seed: places.usable ? seed : null
                dimension: sheet.dimension
                spots: places.spots
                lastSpot: places.picked
                onSpotPicked: spot => places.pick(spot)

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
            EmptyState {
                visible: !map.visible
                anchors.centerIn: parent
                width: Math.min(380, parent.width - 48)
                iconName: "map"
                title: seed.state === "version" ? qsTr("Not for this version yet") : qsTr("No seed yet")
                detail: seed.state === "version" ? places.note : qsTr("Type one, roll the dice, or let Portal find one with what you want near spawn.")
            }
            Segmented {
                objectName: "seedDimensions"
                visible: map.visible
                anchors.right: parent.right
                anchors.rightMargin: 16
                y: 16
                value: sheet.dimension
                options: seed.dimensions.map(d => ({ value: d.index, label: d.name }))
                onPicked: value => sheet.dimension = value
            }
            Row {
                x: 16
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 16
                spacing: 8
                visible: map.visible

                SeedChip {
                    seed: seed
                    spot: places.picked
                }
                Rectangle {
                    height: 32
                    visible: map.pointed !== null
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
                        text: map.pointed ? qsTr("%1, %2: ").arg(map.pointed.x).arg(map.pointed.z) + map.pointed.biome : ""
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
                        { icon: "house", tip: map.homeName, act: () => map.home() },
                        { icon: "plus", tip: qsTr("Closer"), act: () => map.zoomBy(2, map.midX, map.midY) },
                        { icon: "minus", tip: qsTr("Further away"), act: () => map.zoomBy(0.5, map.midX, map.midY) }
                    ]
                    Rectangle {
                        required property var modelData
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
                            width: parent.width
                            text: qsTr("Look at a seed")
                            role: "display"
                            wrapMode: Text.Wrap
                        }
                        Label {
                            width: parent.width
                            visible: seed.minecraft.length > 0
                            text: qsTr("As Minecraft %1 makes it, without mods").arg(seed.minecraft)
                            role: "small"
                            color: Theme.textMuted
                            wrapMode: Text.WordWrap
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

                Item {
                    x: 20
                    width: parent.width - 40
                    height: field.height
                    enabled: seed.state !== "version"

                    TextField {
                        id: field
                        objectName: "seedField"
                        width: parent.width - tools.width - 6
                        placeholderText: qsTr("Seed")
                        onTextEdited: typed.restart()
                        onAccepted: {
                            typed.stop()
                            seed.type(text)
                        }
                        Timer {
                            id: typed
                            interval: 350
                            onTriggered: seed.type(field.text)
                        }
                    }
                    Row {
                        id: tools
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        IconButton {
                            objectName: "seedRoll"
                            iconName: "dices"
                            tip: qsTr("A random one")
                            onClicked: {
                                seed.roll()
                                field.text = seed.seed
                            }
                        }
                        IconButton {
                            objectName: "seedCopy"
                            iconName: "copy"
                            tip: qsTr("Copy the seed")
                            enabled: seed.seed.length > 0
                            onClicked: seed.copy(seed.seed, qsTr("Seed copied"))
                        }
                    }
                }

                Column {
                    x: 20
                    width: parent.width - 40
                    visible: sheet.wishes.length > 0
                    spacing: 10

                    Label {
                        text: qsTr("Find one with this near spawn")
                        role: "group"
                        color: Theme.textDim
                    }
                    Flow {
                        width: parent.width
                        spacing: 6
                        Repeater {
                            model: sheet.wishes
                            Chip {
                                required property var modelData
                                objectName: "seedWish"
                                quiet: true
                                text: modelData.label
                                checked: sheet.wanted.indexOf(modelData.value) >= 0
                                onToggled: sheet.wanted = checked ? sheet.wanted.concat([modelData.value]) : sheet.wanted.filter(w => w !== modelData.value)
                            }
                        }
                    }
                    Row {
                        width: parent.width
                        spacing: 8
                        Select {
                            objectName: "seedBiome"
                            width: (parent.width - 8) / 2
                            model: sheet.biomes
                            textRole: "label"
                            valueRole: "value"
                            Accessible.name: qsTr("Biome near spawn")
                            onActivated: index => sheet.biome = sheet.biomes[index].value
                        }
                        Select {
                            width: (parent.width - 8) / 2
                            readonly property var steps: [500, 1000, 2000]
                            model: steps.map(s => qsTr("%1 blocks").arg(s.toLocaleString(Qt.locale(), "f", 0)))
                            currentIndex: 1
                            Accessible.name: qsTr("How far from spawn")
                            onActivated: index => sheet.reach = steps[index]
                        }
                    }
                    Row {
                        spacing: 12
                        Button {
                            objectName: "seedFind"
                            size: "sm"
                            iconName: seed.searching ? "x" : "search"
                            text: seed.searching ? qsTr("Stop") : qsTr("Find a seed")
                            enabled: seed.searching || sheet.wanted.length > 0 || sheet.biome.length > 0
                            onClicked: seed.searching ? seed.stopSearch() : sheet.find()
                        }
                        Label {
                            visible: seed.searching
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("%1 seeds tried").arg(seed.tried.toLocaleString(Qt.locale(), "f", 0))
                            role: "small"
                            tabular: true
                            color: Theme.textMuted
                        }
                    }
                }

                Column {
                    x: 8
                    width: parent.width - 16
                    visible: places.ready
                    spacing: 2
                    Label {
                        x: 12
                        text: sheet.dimension === 0 ? qsTr("Nearest to spawn") : sheet.dimension === 1 ? qsTr("Nearest to a portal at spawn") : qsTr("Nearest to the middle")
                        role: "group"
                        color: Theme.textDim
                        bottomPadding: 4
                    }
                    SeedPlaces {
                        id: places
                        width: parent.width
                        seed: seed
                        map: map
                        place: sheet.place
                        fromX: sheet.place ? sheet.place.spawnX : 0
                        fromZ: sheet.place ? sheet.place.spawnZ : 0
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
