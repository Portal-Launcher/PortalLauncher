import QtQuick
import Portal
import Portal.Backend

// What a seed puts near a spot: the nearest of each kind, and on the map all of the kind that was picked.
Column {
    id: list

    property var seed: null
    property var map: null
    // The dimension's entry, as the map has it.
    property var place: null
    // Somebody has been in this world, so there is land that is found and land that is not.
    property bool walked: false
    property real fromX: 0
    property real fromZ: 0
    property bool fresh: walked
    property string kind: ""
    // The one on the map that was picked: { kind, name, icon, x, z }
    property var picked: null

    readonly property bool ready: seed !== null && seed.state === "ready" && place !== null && seed.ground(place.id) >= 0
    readonly property string agreement: ready && walked ? seed.agreement(place.id) : ""
    // The land is not what the seed says, so neither is anything on it.
    readonly property bool usable: ready && agreement !== "different"
    readonly property bool placed: usable && agreement !== "moved"
    readonly property var spots: !placed ? [] : kind.length > 0 ? seed.marks : seed.places

    readonly property string note: {
        switch (seed ? seed.state : "") {
        case "version": return qsTr("Portal doesn't know yet what Minecraft %1 makes from a seed.").arg(seed.minecraft)
        case "flat": return qsTr("This is a flat world, so the seed has nothing to show.")
        case "seed": return qsTr("This world doesn't say what its seed is.")
        }
        if (!ready)
            return ""
        switch (agreement) {
        case "different": return qsTr("This land was not made the way Minecraft makes it from the seed. A mod, a data pack or an older version made it, so Portal can't tell what comes next.")
        case "moved": return qsTr("The land is right, but structures are not where Minecraft would put them. A mod or data pack moves them, so they are not listed.")
        case "partly": return qsTr("Part of this world was made by another version or a mod. Close to that land, things can be different.")
        case "untested": return walked ? qsTr("There is too little land here to check this against your world. Mods can change what is really there.") : ""
        }
        return ""
    }

    spacing: 2

    function look() {
        kind = ""
        picked = null
        seed.unmark()
        if (placed)
            seed.look(place.id, fromX, fromZ, fresh)
    }
    onPlacedChanged: Qt.callLater(list.look)
    onPlaceChanged: Qt.callLater(list.look)
    onFreshChanged: Qt.callLater(list.look)
    onFromXChanged: Qt.callLater(list.look)

    function choose(one) {
        // A second press lets go of it.
        if (kind === one.kind) {
            kind = ""
            picked = null
            seed.unmark()
            return
        }
        kind = one.kind
        picked = one
        map.goTo(one.x, one.z, Math.max(0.25, Math.min(1, map.toZoom)))
        mark()
    }
    // One of those on the map, which is the kind that is shown already or the nearest of another.
    function pick(spot) {
        const near = seed.places.find(p => p.kind === (spot.kind || kind))
        if (kind.length === 0 && near)
            kind = near.kind
        picked = { kind: kind, name: near ? near.name : "", icon: spot.icon, x: spot.x, z: spot.z }
        mark()
    }
    function mark() {
        if (kind.length === 0 || !placed)
            return
        // From very far away it would only be a carpet of them.
        const wide = Math.min(map.width / map.zoom, 24000)
        const deep = Math.min(map.height / map.zoom, 24000)
        seed.mark(place.id, kind, map.centreX - wide / 2, map.centreZ - deep / 2, map.centreX + wide / 2, map.centreZ + deep / 2)
    }
    Connections {
        target: list.map
        enabled: list.kind.length > 0
        function onCentreXChanged() { settle.restart() }
        function onCentreZChanged() { settle.restart() }
        function onZoomChanged() { settle.restart() }
    }
    Timer {
        id: settle
        interval: 120
        onTriggered: list.mark()
    }

    Label {
        x: 12
        width: parent.width - 24
        visible: list.note.length > 0
        text: list.note
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        bottomPadding: 6
    }
    Item {
        width: parent.width
        height: 32
        visible: list.walked && list.placed
        Label {
            x: 12
            width: parent.width - 24 - only.width - 10
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Only where nobody has been")
            elide: Text.ElideRight
        }
        Switch {
            id: only
            objectName: "seedFresh"
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            quiet: true
            checked: list.fresh
            Accessible.name: qsTr("Only where nobody has been")
            onToggled: list.fresh = checked
        }
    }
    Item {
        width: parent.width
        height: 44
        visible: list.placed && list.seed.looking && list.seed.places.length === 0
        Spinner {
            x: 12
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    Repeater {
        model: list.placed ? list.seed.places : []

        SpaceRow {
            required property var modelData
            objectName: "seedPlace"
            iconName: modelData.icon
            title: modelData.name
            detail: list.walked && !list.fresh && modelData.seen ? qsTr("%1, explored").arg(modelData.where) : modelData.where
            value: qsTr("%1, %2").arg(modelData.x).arg(modelData.z)
            chosen: list.kind === modelData.kind
            tip: chosen ? "" : qsTr("Show all of them on the map")
            onPicked: list.choose(modelData)
        }
    }
    Label {
        x: 12
        width: parent.width - 24
        visible: list.placed && !list.seed.looking && list.seed.places.length === 0
        text: qsTr("Nothing within 20,000 blocks.")
        color: Theme.textMuted
        wrapMode: Text.WordWrap
    }
}
