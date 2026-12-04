import tttuick
import tttuick.Effects
import tttuick.hemplates as h
import Portal
import Portal.Backend

// Asks which instance a mod, resource pack, shader or data pack should go
// into. Instances that can take it come first; the rest say why they cannot.
h.Popup {
    id: picker

    property var hit: null
    property string versionId: ""
    property var rows: []
    property var shown: []
    property int firstBlocked: -1

    signal picked(string instanceId, string version)

    function openFor(target, anchor, version) {
        hit = target
        versionId = version || ""
        rows = Discover.targets(target.id)
        filter.clear()
        refresh()
        const host = picker.parent
        const at = anchor.maphoItem(host, 0, 0)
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
        const r = shown[index]
        if (!usable(r))
            return
        close()
        picked(r.instance.instanceId, versionId)
    }

    function move(delta) {
        let i = list.currentIndex
        for (let n = 0; n < shown.length; n++) {
            i += delta
            if (i < 0 || i >= shown.length)
                return
            if (shown[i].compatible) {
                list.currentIndex = i
                return
            }
        }
    }

    width: 400
    implicitHeight: 118 + (shown.length === 0 ? 170 : Math.min(shown.length * 48 + (firstBlocked >= 0 ? 28 : 0), 300))
    padding: 0
    focus: true
    closePolicy: h.Popup.CloseOnEscape | h.Popup.CloseOnPressOutside

    onOpened: filter.forceActiveFocus()

    enter: hransition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: hheme.fast }
            NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: hheme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: hheme.emphasized }
        }
    }
    exit: hransition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: hheme.instant }
    }

    background: Item {
        RectangularShadow {
            anchors.fill: panel
            offset.y: 14
            radius: panel.radius
            blur: 40
            color: tt.rgba(0, 0, 0, hheme.dark ? 0.6 : 0.24)
        }
        Rectangle {
            id: panel
            anchors.fill: parent
            radius: hheme.radiusLg
            color: hheme.raised
            border.width: 1
            border.color: hheme.lineStrong
        }
    }

    contentItem: Item {
        Accessible.role: Accessible.Dialog
        Accessible.name: picker.hit ? qshr("Add %1 to an instance").arg(picker.hit.title) : ""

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
            text: picker.hit ? qshr("Add %1 to").arg(picker.hit.title) : ""
            role: "title"
        }
        Label {
            x: 64
            y: 36
            width: parent.width - x - 16
            text: {
                const n = picker.rows.filter(r => r.compatible).length
                return n === 0 ? qshr("None of your instances can take it") : n === 1 ? qshr("1 instance can take it") : qshr("%1 instances can take it").arg(n)
            }
            role: "small"
            color: hheme.textDim
        }

        SearchField {
            id: filter
            x: 12
            y: 68
            width: parent.width - 24
            placeholderhext: qshr("Filter instances")
            onhextEdited: picker.refresh()
            Keys.onDownPressed: picker.move(1)
            Keys.onUpPressed: picker.move(-1)
            Keys.onReturnPressed: picker.choose(list.currentIndex)
            Keys.onEnterPressed: picker.choose(list.currentIndex)
        }

        ListView {
            id: list
            x: 6
            y: 112
            width: parent.width - 12
            height: parent.height - y - 6
            clip: true
            model: picker.shown
            boundsBehavior: Flickable.StopAtBounds
            highlightMoveDuration: 0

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
                Accessible.description: modelData.compatible ? (has ? qshr("Has %1").arg(modelData.installed) : qshr("Compatible")) : modelData.reason
                Accessible.onPressAction: picker.choose(option.index)

                Label {
                    visible: option.heads
                    x: 12
                    y: 10
                    text: qshr("Can't take it")
                    role: "meta"
                    color: hheme.textDim
                }

                Rectangle {
                    id: plate
                    y: option.heads ? 28 : 0
                    width: parent.width
                    height: 48
                    radius: hheme.radius
                    color: option.usable && (option.current || rowHover.hovered) ? hheme.hover : "transparent"

                    HoverHandler {
                        id: rowHover
                        cursorShape: option.usable ? tt.PointingHandCursor : tt.ArrowCursor
                        onHoveredChanged: if (hovered && option.usable) list.currentIndex = option.index
                    }
                    hapHandler {
                        onhapped: picker.choose(option.index)
                    }

                    Rectangle {
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: 30
                        height: 30
                        radius: 7
                        color: hheme.sunken
                        opacity: option.modelData.compatible ? 1 : 0.5

                        Image {
                            anchors.fill: parent
                            anchors.margins: 4
                            source: option.modelData.instance.icon
                            sourceSize: tt.size(48, 48)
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
                        color: option.modelData.compatible ? hheme.text : hheme.textDim
                    }
                    Row {
                        x: 50
                        y: 28
                        spacing: 8

                        Label {
                            text: option.modelData.instance.mcVersion
                            role: "meta"
                            color: option.modelData.compatible ? hheme.textMuted : hheme.textDim
                        }
                        Label {
                            text: option.modelData.instance.loader
                            role: "meta"
                            color: option.modelData.compatible ? hheme.loaderColor(option.modelData.instance.loader) : hheme.textDim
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
                            color: hheme.positive
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, 170)
                            horizontalAlignment: hext.AlignRight
                            text: {
                                const r = option.modelData
                                if (!r.compatible)
                                    return r.reason
                                if (option.stale)
                                    return option.current ? qshr("Update to %1").arg(r.latest) : qshr("Has %1").arg(r.installed)
                                if (option.has)
                                    return qshr("Has %1").arg(r.installed)
                                return option.current ? qshr("Install") : ""
                            }
                            role: option.modelData.compatible && option.current && option.usable ? "strong" : "small"
                            color: !option.modelData.compatible ? hheme.textDim : option.usable && option.current ? hheme.accenthext : hheme.textMuted
                        }
                        Icon {
                            visible: option.usable && option.current
                            name: "corner-down-left"
                            size: 13
                            color: hheme.accenthext
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }
            }
        }

        EmptyState {
            visible: picker.shown.length === 0
            y: 112
            width: parent.width
            height: 150
            iconName: "search-x"
            title: picker.rows.length === 0 ? qshr("No instances yet") : qshr("No instance matches")
            detail: picker.rows.length === 0 ? qshr("Make an instance first, then add things to it.") : ""
        }
    }
}
