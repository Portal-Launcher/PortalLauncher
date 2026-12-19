import QtQuick
import Portal
import Portal.Backend

// What Discover shows before anything is searched: featured modpacks with
// their cover art, then shelves picked from what is popular, what just
// updated, and what fits the instances you actually play.
//
// The sections are list rows and the cards in them are built a couple per
// frame once the data is in, so the page never stops to build all of it.
ListView {
    id: front
    objectName: "discoverFront"

    required property Item host

    readonly property string type: host.type
    readonly property real rightGutter: host.gutter

    // `origin` is the card it was opened from, when the card has an icon and a name to hand on.
    signal opened(var hit, var origin)
    signal installRequested(var hit, Item anchor)
    signal instanceRequested(string instanceId)
    signal seeAll(var section)

    readonly property var shelves: Discover.front
    readonly property bool loading: Discover.frontState === "loading" || Discover.frontState === "idle"
    readonly property real usable: width - rightGutter
    // A wide window gains columns, not wider cards.
    readonly property int columns: usable >= 1360 ? 4 : usable >= 960 ? 3 : usable >= 540 ? 2 : 1
    readonly property int perShelf: columns >= 2 ? columns * 2 : 4
    readonly property real cardWidth: Math.floor((usable - (columns - 1) * 12) / columns)
    readonly property real featureWidth: Math.round(Math.max(300, Math.min(480, (usable - 16) / 1.62)))
    readonly property real featureHeight: Math.round(featureWidth * 9 / 16)
    readonly property real pickHeight: 106
    readonly property bool hasFeatured: type === "modpack"
    readonly property int railCount: hasFeatured && !loading ? shelves.featured.length : 0

    // How many cards have been built so far, in reading order.
    property int built: 0
    readonly property int total: railCount + 3 * 8

    // The featured rail lives in the header, so it is reached through it.
    function focusFirst() {
        const rail = headerItem ? headerItem.rail : null
        const first = rail && rail.count > 0 && hasFeatured ? rail.itemAtIndex(0) : null
        if (first) {
            positionViewAtBeginning()
            first.forceActiveFocus(Qt.TabFocusReason)
            return true
        }
        const next = nextItemInFocusChain(true)
        if (!next || next === front)
            return false
        next.forceActiveFocus(Qt.TabFocusReason)
        return true
    }

    // A resize makes a list view hold on to its first row and lets the header slide out above
    // the top, so a page that sat at its top came back scrolled with Featured cut off. A page
    // at its top stays at its top; one scrolled down keeps its place as before.
    property bool atTop: true
    property bool reflowing: false

    function holdTop() {
        reflowing = true
        reflow.restart()
        if (atTop)
            contentY = originY
    }

    onContentYChanged: if (!reflowing) atTop = contentY <= originY + 1
    onWidthChanged: holdTop()
    onHeightChanged: holdTop()

    // Rows rebuild for a frame or two after the size changes; the top is held until they settle.
    Timer {
        id: reflow
        interval: 150
        onTriggered: {
            if (front.atTop)
                front.contentY = front.originY
            front.reflowing = false
        }
    }

    onLoadingChanged: {
        if (loading) {
            built = 0
            Qt.callLater(positionViewAtBeginning)
        }
    }
    onTypeChanged: {
        built = 0
        Qt.callLater(positionViewAtBeginning)
    }

    Timer {
        interval: 1
        repeat: true
        running: !front.loading && front.built < front.total
        onTriggered: front.built = Math.min(front.total, front.built + 2)
    }

    clip: true
    boundsBehavior: Flickable.StopAtBounds
    spacing: 30
    cacheBuffer: 200
    bottomMargin: 40
    model: loading ? 2 : shelves.sections.length

    SmoothWheel {
        flickable: front
    }

    DiscoverFocusScroll {
        view: front
    }

    ScrollBar.vertical: ScrollBar {}

    // Featured modpacks. The heading says only Featured: the tab above already says Modpacks,
    // and sections on this page are named like Home's, not in the page title's face.
    header: Item {
        readonly property alias rail: rail
        width: front.usable
        height: front.hasFeatured && Discover.frontState !== "error" ? 34 + 12 + front.featureHeight + 30 : 0
        visible: height > 0

        Item {
            width: parent.width
            height: 34

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Featured")
                role: "heading"
            }
            Row {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                IconButton {
                    iconName: "chevron-left"
                    tip: qsTr("Previous")
                    enabled: rail.contentX > 1
                    onClicked: rail.slide(-1)
                }
                IconButton {
                    iconName: "chevron-right"
                    tip: qsTr("Next")
                    enabled: rail.contentX < rail.contentWidth - rail.width - 1
                    onClicked: rail.slide(1)
                }
            }
        }

        Row {
            y: 46
            visible: front.loading || rail.count < front.railCount
            spacing: 16

            Repeater {
                model: 2
                Skeleton {
                    width: front.featureWidth
                    height: front.featureHeight
                    radius: Theme.radiusLg
                }
            }
        }

        ListView {
            id: rail
            objectName: "discoverFeatured"
            y: 46
            width: parent.width
            height: front.featureHeight
            orientation: ListView.Horizontal
            spacing: 16
            clip: true
            interactive: false
            cacheBuffer: 0
            model: Math.min(front.railCount, front.built)

            function slide(by) {
                const step = front.featureWidth + spacing
                const at = Math.round(contentX / step) + by
                glide.to = Math.max(0, Math.min(contentWidth - width, at * step))
                glide.restart()
            }

            NumberAnimation {
                id: glide
                target: rail
                property: "contentX"
                duration: Theme.slow
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.emphasized
            }

            delegate: DiscoverFeatureCard {
                id: featureCard
                required property int index
                readonly property var item: front.shelves.featured[index]
                width: front.featureWidth
                height: front.featureHeight
                hit: item
                onOpened: front.opened(item, featureCard)
                onInstallRequested: anchor => front.installRequested(item, anchor)
                onInstanceRequested: id => front.instanceRequested(id)
                onActiveFocusChanged: if (activeFocus) rail.positionViewAtIndex(index, ListView.Contain)
                Keys.onRightPressed: event => featureCard.walk(event, 1)
                Keys.onLeftPressed: event => featureCard.walk(event, -1)
                // A controller's pad walks the rail too, the cards past its edge included; at
                // the ends it lets go, so the pad goes on to what is beside it.
                readonly property bool padArrows: true
                function walk(event, by) {
                    const to = index + by
                    if (to < 0 || to >= rail.count) {
                        event.accepted = false
                        return
                    }
                    rail.positionViewAtIndex(to, ListView.Contain)
                    const next = rail.itemAtIndex(to)
                    if (next)
                        next.forceActiveFocus(Qt.TabFocusReason)
                }
            }
        }
    }

    delegate: Column {
        id: shelf

        required property int index
        readonly property var section: front.loading ? null : front.shelves.sections[index]

        width: front.usable
        spacing: 12

        Item {
            width: parent.width
            height: 34

            Skeleton {
                visible: shelf.section === null
                anchors.verticalCenter: parent.verticalCenter
                width: 220
                height: 22
            }
            Label {
                id: shelfTitle
                visible: shelf.section !== null
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, parent.width - more.width - 16)
                text: shelf.section ? shelf.section.title : ""
                role: "heading"
            }
            Label {
                anchors.left: shelfTitle.right
                anchors.leftMargin: 12
                anchors.baseline: shelfTitle.baseline
                width: Math.max(0, parent.width - shelfTitle.width - more.width - 28)
                text: shelf.section ? shelf.section.note : ""
                role: "small"
                color: Theme.textDim
            }
            Button {
                id: more
                visible: shelf.section !== null
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                variant: "ghost"
                text: qsTr("See all")
                trailingIconName: "arrow-right"
                Accessible.name: shelf.section ? qsTr("See all: %1").arg(shelf.section.title) : ""
                onClicked: front.seeAll(shelf.section)
            }
        }

        Grid {
            columns: front.columns
            spacing: 12

            Repeater {
                model: shelf.section ? Math.min(shelf.section.items.length, front.perShelf) : front.columns * 2

                Item {
                    id: slot

                    required property int index
                    readonly property int rank: front.railCount + shelf.index * 8 + index

                    width: front.cardWidth
                    height: front.pickHeight

                    Skeleton {
                        anchors.fill: parent
                        radius: Theme.radiusLg
                        visible: !card.item
                    }
                    Loader {
                        id: card
                        anchors.fill: parent
                        active: shelf.section !== null && slot.rank < front.built
                        sourceComponent: DiscoverPickCard {
                            id: pickCard
                            readonly property var entry: shelf.section.items[slot.index]
                            hit: entry
                            stat: shelf.section.key === "popular" ? "weekly" : shelf.section.key === "updated" ? "updated" : "downloads"
                            onOpened: front.opened(entry, pickCard)
                            onInstallRequested: anchor => front.installRequested(entry, anchor)
                            onInstanceRequested: id => front.instanceRequested(id)
                        }
                    }
                }
            }
        }
    }
}
