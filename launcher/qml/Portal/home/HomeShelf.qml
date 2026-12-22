import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// Keep playing: the next recent instances as one row of cover cards that
// scrolls sideways. The row runs to the edge of the page and the arrows in
// the header page through it.
FocusScope {
    id: shelf

    property var instances: []
    property int gutter: 28
    property int gap: 16
    // Friends playing right now, to mark the cards they are in.
    property var friends: []
    property var menuInstance: null

    signal opened(var instance)
    signal menuRequested(var instance, Item anchor, real x, real y)
    signal libraryRequested()

    readonly property real usable: Math.max(200, width - gutter * 2)
    readonly property int columns: Math.max(2, Math.floor((usable + gap) / (232 + gap)))
    readonly property bool overflowing: instances.length > columns
    // When there is more than fits, the cards narrow a little so the next one
    // shows at the edge of the page.
    readonly property real cardWidth: Math.floor((usable - (columns - 1) * gap - (overflowing ? 36 : 0)) / columns)
    readonly property real cardHeight: Math.round(cardWidth * 9 / 16) + 56
    readonly property real step: cardWidth + gap

    function pageBy(direction) {
        const first = -gutter
        const last = Math.max(first, list.contentWidth - list.width + gutter)
        const at = Math.round((list.contentX - first) / step)
        slide.to = Math.max(first, Math.min(last, first + (at + direction * columns) * step))
        slide.restart()
    }

    // LB and RB on a controller: a page of cards at a time, as the arrows in the header do.
    // With the keyboard on a card it moves along with the row.
    function padShoulder(step) {
        if (!overflowing)
            return false
        if (list.Window.activeFocusItem === list && list.count > 0)
            list.currentIndex = Math.max(0, Math.min(list.count - 1, list.currentIndex + step * columns))
        else
            pageBy(step)
        return true
    }

    function friendsIn(instance) {
        return instance ? friends.filter(f => f.presence === "playing" && f.instanceId === instance.instanceId) : []
    }

    implicitHeight: header.height + cardHeight

    NumberAnimation {
        id: slide
        target: list
        property: "contentX"
        duration: Theme.glide
        easing.type: Easing.BezierSpline
        easing.bezierCurve: Theme.emphasized
    }

    HomeSection {
        id: header
        z: 2
        x: shelf.gutter
        width: shelf.usable
        title: qsTr("Keep playing")

        HomeArrow {
            objectName: "homeShelfBack"
            visible: shelf.overflowing
            iconName: "chevron-left"
            tip: qsTr("Previous")
            enabled: !list.atXBeginning
            onClicked: shelf.pageBy(-1)
        }
        HomeArrow {
            objectName: "homeShelfNext"
            visible: shelf.overflowing
            iconName: "chevron-right"
            tip: qsTr("Next")
            enabled: !list.atXEnd
            onClicked: shelf.pageBy(1)
        }
        Item { width: 6; height: 1 }
        Button {
            objectName: "homeLibraryLink"
            size: "sm"
            variant: "ghost"
            text: qsTr("Library")
            trailingIconName: "chevron-right"
            onClicked: shelf.libraryRequested()
            Keys.onReturnPressed: clicked()
            Keys.onEnterPressed: clicked()
            Accessible.onPressAction: clicked()
        }
    }

    ListView {
        id: list
        objectName: "homeShelf"
        y: header.height
        width: parent.width
        height: shelf.cardHeight
        orientation: ListView.Horizontal
        leftMargin: shelf.gutter
        rightMargin: shelf.gutter
        spacing: shelf.gap
        model: shelf.instances
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.HorizontalFlick
        reuseItems: true
        cacheBuffer: 600
        focus: true
        activeFocusOnTab: true
        // Left and Right move along the row while the row itself has the keyboard, not while
        // something inside a card does.
        keyNavigationEnabled: Window.activeFocusItem === list
        highlightFollowsCurrentItem: true
        highlightMoveDuration: Theme.slow
        highlightRangeMode: ListView.ApplyRange
        preferredHighlightBegin: shelf.gutter
        preferredHighlightEnd: width - shelf.gutter

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Keep playing")

        // A sideways wheel or Shift with the wheel moves the row; a plain
        // wheel is left alone so it keeps scrolling the page.
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse
            acceptedModifiers: Qt.ShiftModifier
            orientation: Qt.Vertical
            onWheel: event => shelf.pageBy(event.angleDelta.y < 0 ? 1 : -1)
        }
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse
            orientation: Qt.Horizontal
            onWheel: event => shelf.pageBy(event.angleDelta.x < 0 ? 1 : -1)
        }

        Keys.onPressed: event => {
            if (list.Window.activeFocusItem !== list)
                return
            const inst = currentIndex >= 0 ? shelf.instances[currentIndex] : null
            if (event.key === Qt.Key_Home) {
                currentIndex = 0
            } else if (event.key === Qt.Key_End) {
                currentIndex = count - 1
            } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && inst) {
                if (event.modifiers & Qt.ControlModifier)
                    shelf.opened(inst)
                else if (inst.running || inst.launching)
                    Library.stop(inst)
                else
                    Library.launch(inst)
            } else if (event.key === Qt.Key_Space && inst) {
                shelf.opened(inst)
            } else if (event.key === Qt.Key_Menu && inst && currentItem) {
                shelf.menuRequested(inst, currentItem, 24, 24)
            } else {
                return
            }
            event.accepted = true
        }

        delegate: InstanceCard {
            id: card

            required property var modelData
            required property int index
            readonly property var here: shelf.friendsIn(modelData)

            objectName: "homeCard" + index
            width: shelf.cardWidth
            instance: modelData
            // What somebody going back to something wants to know: when they left it, or what is new.
            note: !modelData ? "" : modelData.running ? qsTr("Playing now") : !(modelData.lastPlayed > 0) ? qsTr("Not played yet") : modelData.lastPlayed < Date.now() - 45 * 86400000 ? qsTr("Last played %1").arg(Format.ago(modelData.lastPlayed).toLowerCase()) : Format.ago(modelData.lastPlayed)
            beside: index > 0 ? [shelf.instances[index - 1]] : []
            selected: list.activeFocus && ListView.isCurrentItem
            menuOpen: shelf.menuInstance !== null && shelf.menuInstance === modelData
            onClicked: shelf.opened(modelData)
            onMenuRequested: (x, y) => shelf.menuRequested(modelData, card, x, y)

            // Who is in this pack right now.
            Row {
                visible: card.here.length > 0
                x: card.stampEnd + 8
                y: card.coverHeight - height - 10
                spacing: -7

                Repeater {
                    model: card.here.slice(0, 2)

                    HomeFace {
                        required property var modelData
                        size: 24
                        name: modelData.name
                        image: modelData.avatar || ""
                        presence: "playing"
                        ringColor: Theme.obsidian
                    }
                }
            }
        }
    }
}
