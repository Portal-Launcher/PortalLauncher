import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// Asks which instance a mod, resource pack, shader or data pack should go
// into. Instances that can take it come first; the rest say why they cannot. A data
// pack goes into one world, which is asked next where there is more than one.
T.Popup {
    id: picker

    property var hit: null
    property string versionId: ""
    property var rows: []
    property var shown: []
    property int firstBlocked: -1
    // The instance whose worlds are listed, or "" while the instances are.
    property string inside: ""
    property var worlds: []
    // Opened for an instance that was chosen before: there is no list of them to go back to.
    property bool straight: false
    // An instance that was picked before its folders were read: which worlds it has is not known yet.
    property string held: ""
    // It changes the land of a world for good: that is said, and no world stands ready to be taken by a press of Enter.
    property bool lasting: false

    signal picked(string instanceId, string version, string world)
    // There is none yet: one is made with this in it.
    signal makeRequested()

    function openFor(target, anchor, version) {
        hit = target
        versionId = version || ""
        held = ""
        inside = ""
        worlds = []
        straight = false
        rows = Discover.targets(target.id, versionId)
        filter.clear()
        refresh()
        show(anchor)
    }
    function openWorlds(target, anchor, version, instanceId) {
        hit = target
        versionId = version || ""
        straight = true
        goInside(instanceId)
        show(anchor)
    }
    function goInside(instanceId) {
        worlds = Discover.worldsOf(instanceId, hit.id, versionId)
        lasting = Discover.changesLand(hit.id)
        inside = instanceId
        worldList.currentIndex = lasting ? -1 : worlds.findIndex(w => !w.same)
    }
    function show(anchor) {
        const host = picker.parent
        const at = anchor.mapToItem(host, 0, 0)
        const h = implicitHeight
        // Stays clear of the install queue docked along the bottom.
        const floor = host.bodyHeight !== undefined ? host.bodyHeight : host.height
        x = Math.round(Math.max(12, Math.min(host.width - width - 12, at.x + anchor.width - width)))
        y = Math.round(at.y + anchor.height + 6 + h > floor - 12 ? Math.max(12, at.y - h - 6) : at.y + anchor.height + 6)
        open()
    }

    function refresh() {
        const words = filter.text.toLowerCase().split(/\s+/).filter(w => w.length > 0)
        const out = rows.filter(r => {
            const hay = (r.instance.name + " " + r.instance.mcVersion + " " + r.instance.loader).toLowerCase()
            return words.every(w => hay.indexOf(w) >= 0)
        })
        shown = out
        firstBlocked = out.findIndex(r => !r.compatible)
        list.currentIndex = out.length > 0 && out[0].compatible ? 0 : -1
    }

    function usable(r) {
        return r && r.compatible && (r.installed === "" || r.installed !== r.latest)
    }

    function choose(index) {
        if (inside !== "") {
            const world = worlds[index]
            if (!world || world.same)
                return
            close()
            picked(inside, versionId, world.folder)
            return
        }
        const r = shown[index]
        if (usable(r))
            take(r.instance.instanceId)
    }
    function take(instanceId) {
        held = ""
        if (hit.type === "datapack") {
            if (!Discover.contentReady(instanceId)) {
                held = instanceId
                return
            }
            if (Discover.worldsOf(instanceId, hit.id).length > (Discover.changesLand(hit.id) ? 0 : 1)) {
                goInside(instanceId)
                worldList.forceActiveFocus(Qt.TabFocusReason)
                return
            }
        }
        close()
        picked(instanceId, versionId, "")
    }
    Connections {
        target: Discover
        enabled: picker.visible && picker.held !== ""
        function onRevisionChanged() {
            if (Discover.contentReady(picker.held))
                picker.take(picker.held)
        }
    }

    // True when it moved.
    function move(delta) {
        const view = inside !== "" ? worldList : list
        const free = i => inside !== "" ? !worlds[i].same : shown[i].compatible
        for (let i = view.currentIndex + delta; i >= 0 && i < view.count; i += delta) {
            if (free(i)) {
                view.currentIndex = i
                view.positionViewAtIndex(i, ListView.Contain)
                return true
            }
        }
        return false
    }

    width: 400
    readonly property real worldsTop: 68 + (lasting ? warned.height + 12 : 0)
    implicitHeight: inside !== "" ? worldsTop + 6 + Math.min(worlds.length * 40, 320)
        : 118 + (rows.length === 0 ? 250 : shown.length === 0 ? 170 : Math.min(shown.length * 48 + (firstBlocked >= 0 ? 28 : 0), 300))
    padding: 0
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside

    // A controller starts on the list, where A picks; typing a filter is a step it takes only if it wants.
    onOpened: {
        if (inside !== "")
            worldList.forceActiveFocus(Qt.TabFocusReason)
        else if (Pad.active && list.currentIndex >= 0)
            list.forceActiveFocus(Qt.TabFocusReason)
        else
            filter.forceActiveFocus()
    }

    enter: PopupEnter {}
    exit: PopupExit {}

    background: Item {
        SoftShadow {
            anchors.fill: panel
            offset.y: 14
            radius: panel.radius
            blur: 40
            color: Theme.alpha(Theme.obsidian, Theme.dark ? 0.6 : 0.24)
        }
        Rectangle {
            id: panel
            anchors.fill: parent
            radius: Theme.radiusLg
            color: Theme.raised
            border.width: 1
            border.color: Theme.lineStrong
        }
    }

    contentItem: Item {
        Accessible.role: Accessible.Dialog
        Accessible.name: picker.hit ? qsTr("Add %1 to an instance").arg(picker.hit.title) : ""

        DiscoverIcon {
            x: 16
            y: 16
            size: 36
            source: picker.hit ? picker.hit.icon : ""
            name: picker.hit ? picker.hit.title : ""
        }
        Label {
            x: 64
            y: 15
            width: parent.width - x - 16
            text: picker.hit ? qsTr("Add %1 to").arg(picker.hit.title) : ""
            role: "title"
        }
        Label {
            x: 64
            y: 36
            width: parent.width - x - 16 - (backward.visible ? backward.width + 6 : 0)
            text: {
                if (picker.inside !== "")
                    return qsTr("Which world in %1?").arg((Library.byId(picker.inside) || { name: "" }).name)
                if (picker.held !== "")
                    return qsTr("Reading what %1 has").arg((Library.byId(picker.held) || { name: "" }).name)
                const n = picker.rows.filter(r => r.compatible).length
                return n === 0 ? qsTr("Doesn't work with any of your instances") : qsTr("Works with %Ln instances", "", n)
            }
            role: "small"
            color: Theme.textDim
        }

        Spinner {
            visible: picker.held !== "" && picker.inside === ""
            running: visible
            size: 16
            anchors.right: parent.right
            anchors.rightMargin: 18
            y: 26
        }
        Label {
            id: warned
            objectName: "pickerLasting"
            visible: picker.inside !== "" && picker.lasting
            x: 16
            y: 66
            width: parent.width - 32
            wrapMode: Text.WordWrap
            text: qsTr("This changes the world for good, so a new world is best. Portal makes a backup first.")
            role: "small"
            color: Theme.warning
        }

        IconButton {
            id: backward
            objectName: "pickerBack"
            visible: picker.inside !== "" && !picker.straight
            anchors.right: parent.right
            anchors.rightMargin: 12
            y: 18
            extent: 32
            iconName: "arrow-left"
            tip: qsTr("Back")
            onClicked: {
                picker.inside = ""
                picker.refresh()
                list.forceActiveFocus(Qt.TabFocusReason)
            }
        }

        SearchField {
            id: filter
            visible: picker.inside === ""
            x: 12
            y: 68
            width: parent.width - 24
            placeholderText: qsTr("Filter instances")
            onTextEdited: picker.refresh()
            // A controller goes down into the list instead, where A picks.
            Keys.onDownPressed: {
                if (Pad.active && list.activeFocusOnTab)
                    list.forceActiveFocus(Qt.TabFocusReason)
                else
                    picker.move(1)
            }
            Keys.onUpPressed: picker.move(-1)
            Keys.onReturnPressed: picker.choose(list.currentIndex)
            Keys.onEnterPressed: picker.choose(list.currentIndex)
        }

        ListView {
            id: list
            visible: picker.inside === ""
            x: 6
            y: 112
            width: parent.width - 12
            height: parent.height - y - 6
            clip: true
            model: picker.shown
            boundsBehavior: Flickable.StopAtBounds
            highlightMoveDuration: 0
            // A stop of its own, so a controller can come down from the filter: Up and Down walk
            // what can take it, Enter picks, and Up past the first goes back to the filter.
            activeFocusOnTab: picker.shown.length > 0
            keyNavigationEnabled: false

            Accessible.role: Accessible.List
            Accessible.name: qsTr("Instances")

            Keys.onPressed: event => {
                if (event.key === Qt.Key_Up) {
                    if (!picker.move(-1))
                        filter.forceActiveFocus(Qt.TabFocusReason)
                } else if (event.key === Qt.Key_Down) {
                    // Past the last it lets go, so a controller can go on to what is below.
                    if (!picker.move(1))
                        return
                } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) && !event.isAutoRepeat) {
                    picker.choose(list.currentIndex)
                } else {
                    return
                }
                event.accepted = true
            }

            SmoothWheel {
                flickable: list
            }

            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: option

                required property var modelData
                required property int index

                readonly property bool current: ListView.isCurrentItem
                readonly property bool heads: index === picker.firstBlocked
                readonly property bool has: modelData.installed !== ""
                readonly property bool stale: has && modelData.compatible && modelData.installed !== modelData.latest
                readonly property bool usable: picker.usable(modelData)

                width: list.width
                height: heads ? 76 : 48

                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.instance.name
                Accessible.description: modelData.compatible ? (has ? qsTr("Has %1").arg(modelData.installed) : qsTr("Compatible")) : modelData.reason
                Accessible.onPressAction: picker.choose(option.index)

                Label {
                    visible: option.heads
                    x: 12
                    y: 10
                    text: qsTr("Not compatible")
                    role: "meta"
                    color: Theme.textDim
                }

                Rectangle {
                    id: plate
                    y: option.heads ? 28 : 0
                    width: parent.width
                    height: 48
                    radius: Theme.radius
                    color: option.usable && (option.current || rowHover.hovered) ? Theme.hover : "transparent"

                    HoverHandler {
                        id: rowHover
                        cursorShape: option.usable ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onHoveredChanged: if (hovered && option.usable) list.currentIndex = option.index
                    }
                    TapHandler {
                        onTapped: picker.choose(option.index)
                    }
                    FocusRing {
                        visible: option.current && option.usable && list.activeFocus
                        // Inside the list, which clips: on the plate's edge, not outside it.
                        anchors.margins: 0
                        ringRadius: Theme.radius - 3
                    }

                    Rectangle {
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: 30
                        height: 30
                        radius: 7
                        color: Theme.sunken
                        opacity: option.modelData.compatible ? 1 : 0.5

                        Image {
                            anchors.fill: parent
                            anchors.margins: 4
                            source: option.modelData.instance.icon
                            sourceSize: Qt.size(48, 48)
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                        }
                    }
                    Label {
                        x: 50
                        y: 7
                        width: parent.width - x - trailing.width - 22
                        text: option.modelData.instance.name
                        role: "strong"
                        color: option.modelData.compatible ? Theme.text : Theme.textDim
                    }
                    Row {
                        x: 50
                        y: 28
                        spacing: 8

                        Label {
                            text: option.modelData.instance.mcVersion
                            role: "meta"
                            color: option.modelData.compatible ? Theme.textMuted : Theme.textDim
                        }
                        Label {
                            text: option.modelData.instance.loader
                            role: "meta"
                            color: option.modelData.compatible ? Theme.loaderColor(option.modelData.instance.loader) : Theme.textDim
                        }
                    }

                    Row {
                        id: trailing
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6

                        Icon {
                            visible: option.has && !option.stale
                            name: "circle-check"
                            size: 14
                            color: Theme.positive
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, 170)
                            horizontalAlignment: Text.AlignRight
                            text: {
                                const r = option.modelData
                                if (!r.compatible)
                                    return r.reason
                                if (option.stale)
                                    return option.current ? (picker.versionId !== "" ? qsTr("Change to %1") : qsTr("Update to %1")).arg(r.latest) : qsTr("Has %1").arg(r.installed)
                                if (option.has)
                                    return qsTr("Has %1").arg(r.installed)
                                return option.current ? qsTr("Install") : ""
                            }
                            role: option.modelData.compatible && option.current && option.usable ? "strong" : "small"
                            color: !option.modelData.compatible ? Theme.textDim : option.usable && option.current ? Theme.accentText : Theme.textMuted
                        }
                    }
                }
            }
        }

        // The worlds of the one that was picked, the last played first.
        ListView {
            id: worldList
            objectName: "pickerWorlds"
            visible: picker.inside !== ""
            x: 6
            y: picker.worldsTop
            width: parent.width - 12
            height: parent.height - y - 6
            clip: true
            model: picker.worlds
            boundsBehavior: Flickable.StopAtBounds
            highlightMoveDuration: 0
            activeFocusOnTab: true
            keyNavigationEnabled: false

            Accessible.role: Accessible.List
            Accessible.name: qsTr("Worlds")

            Keys.onPressed: event => {
                if (event.key === Qt.Key_Up || event.key === Qt.Key_Down)
                    picker.move(event.key === Qt.Key_Up ? -1 : 1)
                else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) && !event.isAutoRepeat)
                    picker.choose(currentIndex)
                else
                    return
                event.accepted = true
            }

            SmoothWheel {
                flickable: worldList
            }
            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: place

                required property var modelData
                required property int index
                readonly property bool free: !modelData.same
                readonly property bool current: ListView.isCurrentItem

                width: worldList.width
                height: 40

                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.name
                Accessible.description: !free ? qsTr("Already there") : modelData.has ? qsTr("Has %1").arg(modelData.installed) : ""
                Accessible.onPressAction: picker.choose(place.index)

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radius
                    color: place.free && (place.ListView.isCurrentItem || over.hovered) ? Theme.hover : "transparent"

                    HoverHandler {
                        id: over
                        cursorShape: place.free ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onHoveredChanged: if (hovered && place.free) worldList.currentIndex = place.index
                    }
                    TapHandler {
                        onTapped: picker.choose(place.index)
                    }
                    FocusRing {
                        visible: place.ListView.isCurrentItem && place.free && worldList.activeFocus
                        anchors.margins: 0
                        ringRadius: Theme.radius - 3
                    }
                    Label {
                        anchors.left: parent.left
                        anchors.leftMargin: 12
                        anchors.right: state_.left
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: place.modelData.name
                        role: "strong"
                        color: place.free ? Theme.text : Theme.textDim
                    }
                    Label {
                        id: state_
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        text: !place.free ? qsTr("Already there")
                            : place.modelData.has ? (place.current ? (picker.versionId !== "" ? qsTr("Change to %1") : qsTr("Update to %1")).arg(place.modelData.latest) : qsTr("Has %1").arg(place.modelData.installed))
                            : place.current ? qsTr("Install") : ""
                        role: place.free && place.current ? "strong" : "small"
                        color: !place.free ? Theme.textDim : place.current ? Theme.accentText : Theme.textMuted
                    }
                }
            }
        }

        EmptyState {
            visible: picker.inside === "" && picker.shown.length === 0
            y: 112
            width: parent.width
            height: parent.height - y - 14
            iconName: picker.rows.length === 0 ? "box" : "search-x"
            quiet: picker.rows.length > 0
            title: picker.rows.length === 0 ? qsTr("No instances yet") : qsTr("No instance matches")
            detail: picker.rows.length === 0 && picker.hit && picker.hit.type === "datapack" ? qsTr("Create an instance first.") : ""

            Button {
                objectName: "pickerMake"
                // A data pack goes into a world, and a new instance has none yet.
                visible: picker.rows.length === 0 && picker.hit !== null && picker.hit.type !== "datapack"
                variant: "primary"
                iconName: "plus"
                text: qsTr("Make an instance")
                onClicked: {
                    picker.close()
                    picker.makeRequested()
                }
            }
        }
    }
}
