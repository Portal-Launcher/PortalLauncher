import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../Format.js" as Format

// The results of a search as a list or a grid, plus what stands in for them
// while the search runs, when nothing matched, and when it failed.
Item {
    id: area

    required property Item host

    property alias list: list
    property alias shown: shownModel

    readonly property int rowHeight: 112
    // Modpacks are chosen by their pictures, so their grid is of covers.
    readonly property bool covers: host.type === "modpack" && shape === "grid"
    // A wide window gains columns rather than longer rows.
    readonly property int across: covers ? Math.max(1, Math.floor((host.areaWidth + host.gap) / (300 + host.gap)))
        : shape === "grid" ? host.columns
        : host.areaWidth >= 1240 ? 2 : 1
    readonly property real cellWidth: Math.floor((host.areaWidth + host.gap) / across)
    readonly property real coverHeight: Math.round((cellWidth - host.gap) * 0.6)
    readonly property string cellShape: covers ? "covers" : shape

    // What the list currently shows. It follows host.view only after the old rows
    // are gone, so a switch never builds a screenful of new rows in one frame.
    property string shape: "list"
    Component.onCompleted: {
        shape = host.view
        // A search can have answered before this view existed.
        if (Discover.results.count > 0)
            fill.start()
    }

    // The list is fed a few rows per frame, so a page of results landing never
    // asks for every row at once.
    ListModel {
        id: shownModel
    }
    // Switching between list and grid builds the rows again, a few at a time.
    Connections {
        target: host
        function onViewChanged() {
            shownModel.clear()
            area.shape = host.view
            fill.start()
        }
    }
    Connections {
        target: Discover.results
        function onCountChanged() {
            if (Discover.results.count < shownModel.count || Discover.results.count === 0)
                shownModel.clear()
            if (shownModel.count < Discover.results.count)
                fill.start()
        }
    }
    Timer {
        id: fill
        interval: 1
        repeat: true
        onTriggered: {
            const step = shownModel.count < 12 ? 2 : 60
            const to = Math.min(Discover.results.count, shownModel.count + step)
            while (shownModel.count < to)
                shownModel.append({ modelData: Discover.results.get(shownModel.count).modelData })
            if (shownModel.count >= Discover.results.count)
                stop()
        }
    }

    Rectangle {
        width: parent.width
        height: 1
        z: 1
        color: Theme.line
        opacity: list.visible && list.contentY > list.originY + 2 ? 1 : 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.fast }
        }
    }

    GridView {
        id: list
        objectName: "discoverList"
        anchors.fill: parent
        visible: !host.showFront && !host.busy && !host.failed && !host.empty
        clip: true
        cellWidth: area.across > 1 ? area.cellWidth : width
        cellHeight: area.covers ? area.coverHeight + host.gap : area.shape === "grid" ? 214 + host.gap : area.rowHeight
        topMargin: 2
        bottomMargin: 24
        model: shownModel
        reuseItems: true
        cacheBuffer: 500
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        keyNavigationEnabled: false
        highlightFollowsCurrentItem: false

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Results")

        // What the instance already has is left out, and the list says how much.
        header: Item {
            readonly property bool saying: Discover.hiddenCount > 0 && area.host.hideInstalled

            width: list.width
            height: saying ? 40 : 0
            visible: saying

            Row {
                y: 6
                spacing: 8

                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: "eye-off"
                    size: 14
                    color: Theme.textDim
                }
                Label {
                    objectName: "discoverHiddenNote"
                    anchors.verticalCenter: parent.verticalCenter
                    text: area.host.context ? Format.count(Discover.hiddenCount, qsTr("1 that %2 already has is hidden"), qsTr("%1 that %2 already has are hidden")).arg(area.host.context.name) : ""
                    role: "small"
                    color: Theme.textMuted
                }
                Button {
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    variant: "ghost"
                    text: qsTr("Show them")
                    onClicked: area.host.setHideInstalled(false)
                }
            }
        }

        SmoothWheel {
            flickable: list
        }

        ScrollBar.vertical: ScrollBar {}

        onContentYChanged: {
            if (Discover.hasMore && !Discover.loadingMore && contentY + height > contentHeight - 900)
                Discover.loadMore()
        }

        // Tabbing back in after scrolling with the wheel brings the current row into view.
        onActiveFocusChanged: if (activeFocus && currentIndex >= 0) positionViewAtIndex(currentIndex, GridView.Contain)

        function go(to) {
            currentIndex = Math.max(0, Math.min(count - 1, to))
            positionViewAtIndex(currentIndex, GridView.Contain)
        }

        Keys.onPressed: event => {
            const across = area.across
            const perPage = Math.max(1, Math.floor(height / cellHeight)) * across
            if (event.key === Qt.Key_Down) {
                go(currentIndex < 0 ? 0 : currentIndex + across)
            } else if (event.key === Qt.Key_Up) {
                if (currentIndex < across) {
                    currentIndex = -1
                    host.focusSearch()
                } else {
                    go(currentIndex - across)
                }
            } else if (event.key === Qt.Key_Right && across > 1) {
                // A controller stops at the end of a row rather than going on to the next one.
                if (Pad.active && currentIndex >= 0 && (currentIndex % across === across - 1 || currentIndex === count - 1))
                    return
                go(currentIndex + 1)
            } else if (event.key === Qt.Key_Left && across > 1) {
                // And at the start of one, so it can go on to the filters beside the results.
                if (Pad.active && currentIndex >= 0 && currentIndex % across === 0)
                    return
                go(currentIndex - 1)
            } else if (event.key === Qt.Key_PageDown) {
                go(currentIndex + perPage)
            } else if (event.key === Qt.Key_PageUp) {
                go(currentIndex - perPage)
            } else if (event.key === Qt.Key_Home) {
                go(0)
            } else if (event.key === Qt.Key_End) {
                go(count - 1)
            } else if (event.key === Qt.Key_D && (event.modifiers & Qt.ControlModifier) && currentIndex >= 0) {
                Favorites.toggle(area.hitAt(currentIndex))
            } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && currentIndex >= 0) {
                const hit = area.hitAt(currentIndex)
                if (event.modifiers & Qt.ControlModifier)
                    host.install(hit, currentItem)
                else
                    host.showProject(hit, currentItem)
            } else if (event.key === Qt.Key_Menu && currentIndex >= 0 && currentItem) {
                area.offer(currentIndex, currentItem)
            } else {
                return
            }
            event.accepted = true
        }

        delegate: Item {
            id: cell

            required property var modelData
            required property int index

            readonly property bool current: GridView.isCurrentItem && list.activeFocus
            // Taken when the delegate is made or reused, so a pooled one is not rebuilt
            // for the other shape until a row actually needs it.
            property string myShape: ""

            Component.onCompleted: myShape = area.cellShape
            GridView.onReused: myShape = area.cellShape

            // The card inside, for what it hands on when it is opened from the keyboard.
            readonly property Item card: asRow.item || asTile.item
            readonly property Item flightIcon: card ? card.flightIcon : null
            readonly property Item flightTitle: card ? card.flightTitle : null
            // Where the result's menu opens: under its button.
            readonly property Item offerAnchor: card ? card.offerAnchor : asCover.item ? asCover.item.offerAnchor : null

            width: list.cellWidth
            height: list.cellHeight

            Loader {
                id: asRow
                active: cell.myShape === "list"
                width: area.across > 1 ? cell.width - host.gap : host.areaWidth
                height: cell.height
                sourceComponent: DiscoverResultRow {
                    id: rowCard
                    hit: cell.modelData
                    contextId: host.contextId
                    current: cell.current
                    showLoaders: host.context === null || !host.compatOnly
                    onOpened: {
                        list.currentIndex = cell.index
                        host.showProject(cell.modelData, rowCard)
                    }
                    onInstallRequested: anchor => host.install(cell.modelData, anchor)
                }
            }
            Loader {
                id: asCover
                active: cell.myShape === "covers"
                width: cell.width - host.gap
                height: area.coverHeight
                sourceComponent: DiscoverFeatureCard {
                    hit: cell.modelData
                    compact: true
                    current: cell.current
                    onOpened: {
                        list.currentIndex = cell.index
                        host.showProject(cell.modelData)
                    }
                    onInstallRequested: anchor => host.install(cell.modelData, anchor)
                    onInstanceRequested: id => host.openInstance(Library.byId(id))
                }
            }
            Loader {
                id: asTile
                active: cell.myShape === "grid"
                width: cell.width - host.gap
                height: 214
                sourceComponent: DiscoverResultTile {
                    id: tileCard
                    hit: cell.modelData
                    contextId: host.contextId
                    current: cell.current
                    onOpened: {
                        list.currentIndex = cell.index
                        host.showProject(cell.modelData, tileCard)
                    }
                    onInstallRequested: anchor => host.install(cell.modelData, anchor)
                }
            }
        }

        footer: Item {
            width: host.areaWidth
            height: Discover.hasMore || stopped ? 56 : 0

            // A page that did not come is not the end of the list.
            readonly property bool stopped: !Discover.hasMore && Discover.moreFailed.sources !== undefined

            Row {
                objectName: "discoverMoreFailed"
                visible: parent.stopped
                anchors.centerIn: parent
                spacing: 12

                Label {
                    text: !parent.visible ? ""
                        : Discover.moreFailed.problem === "offline" ? qsTr("The rest could not be loaded without a connection.")
                        : Discover.moreFailed.problem === "rateLimited" ? qsTr("%1 asked for a short break. There is more to see.").arg(Discover.moreFailed.sources.join(qsTr(" and ")))
                        : qsTr("%1 stopped answering. There is more to see.").arg(Discover.moreFailed.sources.join(qsTr(" and ")))
                    color: Theme.textMuted
                    anchors.verticalCenter: parent.verticalCenter
                }
                Button {
                    objectName: "discoverMoreRetry"
                    size: "sm"
                    iconName: "refresh-cw"
                    text: qsTr("Try again")
                    anchors.verticalCenter: parent.verticalCenter
                    onClicked: Discover.retryMore()
                }
            }

            Row {
                visible: Discover.hasMore
                anchors.centerIn: parent
                spacing: 10

                Spinner {
                    size: 16
                    running: parent.visible && list.visible
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: qsTr("Loading more")
                    color: Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }
    }

    function hitAt(index) {
        return index >= 0 && index < shownModel.count ? shownModel.get(index).modelData : null
    }

    // The Menu key on a result, and a controller's X: what its button and its star do,
    // under the button.
    LazyMenu {
        id: resultMenu
        prebuild: false
        menu: DiscoverResultMenu {}
    }
    function offer(index, cell) {
        const hit = hitAt(index)
        const m = resultMenu.build()
        if (!hit || !m)
            return
        const anchor = cell.offerAnchor && cell.offerAnchor.visible ? cell.offerAnchor : cell
        m.hit = hit
        m.contextId = host.contextId
        m.act = () => host.install(hit, anchor)
        m.openInstance = id => host.openInstance(Library.byId(id))
        m.popup(anchor, 0, anchor.height + 6)
    }

    // Search in flight: placeholders in the shape of what is coming.
    Loader {
        y: 2
        width: host.areaWidth + host.gap
        height: parent.height - y
        active: host.busy
        visible: active
        sourceComponent: Flow {
            clip: true
            spacing: host.view === "grid" ? host.gap : 8

            // Covers stand in for covers.
            Repeater {
                model: host.type === "modpack" && host.view === "grid" ? Math.max(1, Math.floor((host.areaWidth + host.gap) / (300 + host.gap))) * 3 : 0

                Skeleton {
                    readonly property real across: Math.max(1, Math.floor((host.areaWidth + host.gap) / (300 + host.gap)))
                    width: Math.floor((host.areaWidth + host.gap) / across) - host.gap
                    height: Math.round(width * 0.6)
                    radius: Theme.radiusLg
                }
            }
            Repeater {
                model: host.type === "modpack" && host.view === "grid" ? 0 : host.view === "grid" ? host.columns * 3 : 7

                Rectangle {
                    id: ghost
                    readonly property bool tile: host.view === "grid"
                    width: tile ? Math.floor((host.areaWidth + host.gap) / host.columns) - host.gap : host.areaWidth
                    height: tile ? 214 : area.rowHeight - 8
                    radius: Theme.radiusLg
                    color: Theme.surface
                    border.width: 1
                    border.color: Theme.line

                    Skeleton {
                        x: 16
                        y: ghost.tile ? 16 : 20
                        width: ghost.tile ? 48 : 56
                        height: width
                        radius: 12
                    }
                    Skeleton {
                        x: ghost.tile ? 76 : 88
                        y: ghost.tile ? 20 : 16
                        width: Math.min(220, parent.width - x - 30)
                        height: 14
                    }
                    Skeleton {
                        x: ghost.tile ? 16 : 88
                        y: ghost.tile ? 82 : 40
                        width: ghost.tile ? parent.width - 32 : Math.max(80, parent.width - 88 - 240)
                        height: 11
                    }
                    Skeleton {
                        x: ghost.tile ? 16 : 88
                        y: ghost.tile ? 102 : 58
                        width: ghost.tile ? parent.width * 0.6 : Math.max(60, (parent.width - 88 - 240) * 0.6)
                        height: 11
                    }
                    Skeleton {
                        x: ghost.tile ? 16 : parent.width - 166
                        y: ghost.tile ? 152 : 30
                        width: ghost.tile ? parent.width - 32 : 150
                        height: 34
                        radius: Theme.radius
                    }
                }
            }
        }
    }

    // The picture steps down in size when there is little room for it.
    EmptyState {
        objectName: "discoverEmpty"
        x: Math.round((host.areaWidth - width) / 2)
        width: area.height >= 400 ? host.areaWidth : area.height >= 300 ? 340 : 290
        height: Math.min(390, parent.height)
        visible: host.empty
        iconName: host.link !== "" ? "link" : "search-x"
        art: true
        title: host.link !== "" ? host.linkRead.title : host.address ? qsTr("Portal cannot open that link") : host.appliedQuery !== "" ? qsTr("Nothing matches \"%1\"").arg(host.appliedQuery) : qsTr("Nothing fits these filters")
        detail: {
            if (host.link !== "")
                return host.context !== null ? qsTr("Its page opens for %1. Nothing is added until you say so there.").arg(host.context.name)
                                             : qsTr("Nothing is downloaded until you say so on the next page.")
            if (host.address)
                return qsTr("Links to a project on Modrinth or CurseForge open here, and so does a link that ends in .mrpack or .zip. For anything else, search by its name.")
            const where = qsTr("%1 on %2").arg(host.typeLabel).arg(host.sourceText)
            if (host.suggestions.length === 0)
                return qsTr("Looked through %1. Check the spelling, or try a shorter search.").arg(where)
            return qsTr("Looked through %1. Loosening one of these usually helps.").arg(where)
        }

        Repeater {
            model: host.suggestions

            Button {
                required property var modelData
                required property int index
                variant: index === 0 ? "primary" : "secondary"
                iconName: modelData.icon
                text: modelData.label
                onClicked: modelData.run()
            }
        }
    }
}
