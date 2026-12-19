import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// Asks which instance a mod, resource pack, shader or data pack should go
// into. Instances that can take it come first; the rest say why they cannot.
T.Popup {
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
        const r = shown[index]
        if (!usable(r))
            return
        close()
        picked(r.instance.instanceId, versionId)
    }

    // True when it moved.
    function move(delta) {
        let i = list.currentIndex
        for (let n = 0; n < shown.length; n++) {
            i += delta
            if (i < 0 || i >= shown.length)
                return false
            if (shown[i].compatible) {
                list.currentIndex = i
                list.positionViewAtIndex(i, ListView.Contain)
                return true
            }
        }
        return false
    }

    width: 400
    implicitHeight: 118 + (shown.length === 0 ? 170 : Math.min(shown.length * 48 + (firstBlocked >= 0 ? 28 : 0), 300))
    padding: 0
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside

    // A controller starts on the list, where A picks; typing a filter is a step it takes only if it wants.
    onOpened: {
        if (Pad.active && list.currentIndex >= 0)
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
            width: parent.width - x - 16
            text: {
                const n = picker.rows.filter(r => r.compatible).length
                return n === 0 ? qsTr("None of your instances can take it") : n === 1 ? qsTr("1 instance can take it") : qsTr("%1 instances can take it").arg(n)
            }
            role: "small"
            color: Theme.textDim
        }

        SearchField {
            id: filter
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
                    text: qsTr("Can't take it")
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
                                    return option.current ? qsTr("Update to %1").arg(r.latest) : qsTr("Has %1").arg(r.installed)
                                if (option.has)
                                    return qsTr("Has %1").arg(r.installed)
                                return option.current ? qsTr("Install") : ""
                            }
                            role: option.modelData.compatible && option.current && option.usable ? "strong" : "small"
                            color: !option.modelData.compatible ? Theme.textDim : option.usable && option.current ? Theme.accentText : Theme.textMuted
                        }
                        Icon {
                            visible: option.usable && option.current
                            name: "corner-down-left"
                            size: 13
                            color: Theme.accentText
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
            iconName: picker.rows.length === 0 ? "box" : "search-x"
            quiet: picker.rows.length > 0
            title: picker.rows.length === 0 ? qsTr("No instances yet") : qsTr("No instance matches")
            detail: picker.rows.length === 0 ? qsTr("Create an instance first.") : ""
        }
    }
}
