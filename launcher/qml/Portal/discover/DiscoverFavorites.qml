import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../Format.js" as Format

// Favorites, as a place in Discover: every starred project, found by the search
// field above, narrowed by kind and by list, and for the instance Discover is
// aimed at, what each one is to it. It draws from the file on disk, so it opens
// at once; the sites are asked what changed behind it, many at a time.
FocusScope {
    id: place

    required property Item host

    property string kind: "all"
    property string listId: ""
    property string sort: "added"

    readonly property var model: Favorites.model
    readonly property bool side: host.wide
    readonly property real sideWidth: 208
    readonly property real mainX: side ? sideWidth + 28 : 0
    readonly property real mainWidth: width - mainX
    readonly property var counts: Favorites.kindCounts
    readonly property var lists: Favorites.lists
    readonly property string listName: listId !== "" ? Favorites.listName(listId) : ""
    readonly property bool aimed: host.context !== null
    readonly property string placeName: listName !== "" ? listName : qsTr("Favorites")
    readonly property alias list: view
    // While there are no lists: the two most people make first, one click each.
    readonly property var offeredLists: [qsTr("Every instance"), qsTr("To try")]

    readonly property var kinds: [
        { key: "all", label: qsTr("Everything"), count: counts.all },
        { key: "mod", label: qsTr("Mods"), count: counts.mod },
        { key: "resourcepack", label: qsTr("Resource packs"), count: counts.resourcepack },
        { key: "shader", label: qsTr("Shaders"), count: counts.shader },
        { key: "datapack", label: qsTr("Data packs"), count: counts.datapack },
        { key: "modpack", label: qsTr("Modpacks"), count: counts.modpack }
    ].filter(k => k.key === "all" || k.count > 0 || k.key === place.kind).concat(counts.gone > 0 || kind === "gone" ? [{ key: "gone", label: qsTr("No longer listed"), count: counts.gone }] : [])

    readonly property var sorts: [
        { value: "added", label: qsTr("Recently added") },
        { value: "name", label: qsTr("Name") }
    ].concat(aimed ? [{ value: "fit", label: qsTr("What fits first") }] : [])

    function apply() {
        model.query = host.typed
        model.kind = kind
        model.listId = listId
        model.sort = sort === "fit" && !aimed ? "added" : sort
        model.instanceId = host.contextId
        model.hideInstalled = aimed && host.hideInstalled
    }

    function focusList() {
        if (view.count === 0)
            return
        view.forceActiveFocus()
        if (view.currentIndex < 0)
            view.currentIndex = 0
    }

    // The way in from the instance's own Content tab: the dialog opens with the place.
    function addInOneGo() {
        host.withPopup("favoritesAdd", "FavoritesAddDialog.qml", d => d.openFor(host.contextId, place.listId))
    }

    function importList() {
        const read = Favorites.chooseImport()
        if (!read.ok && read.error === "cancelled")
            return
        host.withPopup("favoritesImport", "FavoritesImportDialog.qml", d => d.show(read))
    }

    onKindChanged: apply()
    onListIdChanged: apply()
    onSortChanged: apply()
    onListsChanged: if (listId !== "" && !lists.some(l => l.id === listId)) listId = ""
    Component.onCompleted: {
        apply()
        refreshSoon.start()
    }

    Connections {
        target: place.host
        function onTypedChanged() { place.apply() }
        function onContextIdChanged() { place.apply() }
        function onHideInstalledChanged() { place.apply() }
    }

    // Behind the first frame, never in its way.
    Timer {
        id: refreshSoon
        interval: 700
        onTriggered: Favorites.refresh(false)
    }

    component Pick: T.AbstractButton {
        id: pick

        property int count: -1
        property bool chosen: false
        // Where the keyboard is in the column, which takes Tab once and arrows after that.
        property bool keyed: false

        width: parent ? parent.width : 0
        height: 30
        hoverEnabled: true
        focusPolicy: Qt.NoFocus

        Accessible.role: Accessible.RadioButton
        Accessible.checkable: true
        Accessible.checked: chosen
        Accessible.name: text

        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()

        background: Rectangle {
            radius: Theme.radius
            color: pick.chosen ? Theme.accentWash : pick.hovered ? Theme.hover : "transparent"

            FocusRing {
                visible: pick.keyed
            }
        }
        contentItem: Item {
            Label {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - tally.width - 18
                text: pick.text
                role: "strong"
                color: pick.chosen ? Theme.accentText : Theme.text
            }
            Label {
                id: tally
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                visible: pick.count >= 0
                text: pick.count
                role: "small"
                tabular: true
                color: pick.chosen ? Theme.accentText : Theme.textDim
            }
        }
    }

    component Note: Item {
        id: note
        property string iconName: "info"
        property color tone: Theme.textMuted
        property string text: ""
        default property alias buttons: noteButtons.data
        width: parent ? parent.width : 0
        height: 30

        Icon {
            id: noteIcon
            anchors.verticalCenter: parent.verticalCenter
            name: note.iconName
            size: 15
            color: note.tone
        }
        Label {
            anchors.left: noteIcon.right
            anchors.leftMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, note.width - 24 - noteButtons.width - 12)
            text: note.text
            role: "small"
            color: Theme.textMuted
        }
        Row {
            id: noteButtons
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
        }
    }

    // ---- the column beside the list: kinds, then lists ----
    Flickable {
        id: sideColumn
        objectName: "favoritesSide"
        visible: place.side
        width: place.sideWidth
        height: parent.height
        contentHeight: sideInner.height + 24
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        // One Tab stop for the whole column; Up and Down walk kinds then lists and pick as they go.
        activeFocusOnTab: true
        property int cursor: 0
        // The switch and New list are stops too, as are the lists offered while there are none:
        // the arrows reach everything in the column, a controller's pad included.
        readonly property var stops: (place.aimed ? ["hide:"] : []).concat(place.kinds.map(k => "kind:" + k.key)).concat(["new:", "list:"]).concat(place.lists.map(l => "list:" + l.id)).concat(place.lists.length === 0 ? place.offeredLists.map(n => "make:" + n) : []).concat(Creators.count > 0 ? ["creators:"] : [])
        readonly property string at: activeFocus ? (stops[cursor] || "") : ""
        // A controller's Up and Down come here rather than going past the column.
        readonly property bool padArrows: true

        function walkTo(to) {
            cursor = to
            const stop = stops[cursor] || ""
            if (stop.indexOf("kind:") === 0)
                place.kind = stop.slice(5)
            else if (stop.indexOf("list:") === 0)
                place.listId = stop.slice(5)
            Qt.callLater(revealStop)
        }
        // The pick or button the keyboard is on.
        function stopItem() {
            const stop = stops[cursor] || ""
            if (stop === "hide:")
                return hideRow
            if (stop === "new:")
                return newList
            if (stop === "creators:")
                return creatorsPick
            if (stop === "list:")
                return allPick
            const list = stop.indexOf("list:") === 0 ? place.lists.findIndex(l => "list:" + l.id === stop) : -1
            if (list >= 0)
                return listPicks.itemAt(list)
            const kind = stop.indexOf("kind:") === 0 ? place.kinds.findIndex(k => "kind:" + k.key === stop) : -1
            if (kind >= 0)
                return kindPicks.itemAt(kind)
            const make = stop.indexOf("make:") === 0 ? place.offeredLists.indexOf(stop.slice(5)) : -1
            return make >= 0 ? makePicks.itemAt(make) : null
        }
        function revealStop() {
            const item = stopItem()
            if (!item || contentHeight <= height)
                return
            const y = item.mapToItem(sideInner, 0, 0).y
            if (y < contentY)
                contentY = Math.max(0, y - 8)
            else if (y + item.height > contentY + height)
                contentY = Math.min(contentHeight - height, y + item.height + 8 - height)
        }
        function make(name) {
            const id = Favorites.addList(name)
            place.listId = id
            Qt.callLater(() => {
                const at = stops.indexOf("list:" + id)
                if (at >= 0)
                    cursor = at
            })
        }

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Kinds and lists")

        onActiveFocusChanged: if (activeFocus) cursor = Math.max(0, stops.indexOf("kind:" + place.kind))
        Keys.onPressed: event => {
            // Only the column's own: the switch and New list, when they have the keyboard, keep theirs.
            if (sideColumn.Window.activeFocusItem !== sideColumn)
                return
            const stop = stops[cursor] || ""
            if (event.key === Qt.Key_Down || event.key === Qt.Key_Up) {
                const to = cursor + (event.key === Qt.Key_Down ? 1 : -1)
                // A controller at either end goes on to what is past the column.
                if (Pad.active && (to < 0 || to >= stops.length))
                    return
                sideColumn.walkTo(Math.max(0, Math.min(stops.length - 1, to)))
            } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) && !event.isAutoRepeat) {
                if (stop === "hide:")
                    place.host.setHideInstalled(!place.host.hideInstalled)
                else if (stop === "new:")
                    naming.ask("", "")
                else if (stop === "creators:")
                    creatorsPick.clicked()
                else if (stop.indexOf("make:") === 0)
                    sideColumn.make(stop.slice(5))
                else
                    return
            } else if (event.key === Qt.Key_Menu && stop.indexOf("list:") === 0 && stop.length > 5) {
                // What the list's own ... button offers.
                const pick = sideColumn.stopItem()
                if (!pick)
                    return
                pick.openMenu()
            } else {
                return
            }
            event.accepted = true
        }

        SmoothWheel {
            flickable: sideColumn
        }

        Column {
            id: sideInner
            width: parent.width
            spacing: 2

            // The same switch the search results have, and remembered with them.
            Item {
                id: hideRow
                visible: place.aimed
                width: parent.width
                height: visible ? 40 : 0

                Label {
                    y: 4
                    width: parent.width - hideSwitch.width - 8
                    text: qsTr("Hide what it has")
                    role: "strong"
                }
                Switch {
                    id: hideSwitch
                    objectName: "favoritesHideInstalled"
                    anchors.right: parent.right
                    y: 0
                    checked: place.host.hideInstalled
                    Accessible.name: qsTr("Hide what %1 already has").arg(place.host.context ? place.host.context.name : "")
                    onClicked: {
                        place.host.setHideInstalled(!place.host.hideInstalled)
                        checked = Qt.binding(() => place.host.hideInstalled)
                    }

                    FocusRing {
                        parent: hideSwitch.indicator
                        visible: sideColumn.at === "hide:"
                        ringRadius: 11
                    }
                }
            }
            Label {
                height: 24
                text: qsTr("Kind")
                role: "group"
                color: Theme.textMuted
            }
            Repeater {
                id: kindPicks
                model: place.kinds

                Pick {
                    required property var modelData
                    objectName: "favoritesKind-" + modelData.key
                    text: modelData.label
                    count: modelData.count
                    chosen: place.kind === modelData.key
                    keyed: sideColumn.at === "kind:" + modelData.key
                    onClicked: place.kind = modelData.key
                }
            }
            Item {
                width: 1
                height: 14
            }
            Item {
                width: parent.width
                height: 24

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Lists")
                    role: "group"
                    color: Theme.textMuted
                }
                IconButton {
                    id: newList
                    objectName: "favoritesNewList"
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    extent: 24
                    iconName: "plus"
                    iconSize: 14
                    tip: qsTr("New list")
                    onClicked: naming.ask("", "")

                    FocusRing {
                        parent: newList.background
                        visible: sideColumn.at === "new:"
                    }
                }
            }
            Pick {
                id: allPick
                objectName: "favoritesListAll"
                text: qsTr("All favorites")
                count: place.counts.all
                chosen: place.listId === ""
                keyed: sideColumn.at === "list:"
                onClicked: place.listId = ""
            }
            Repeater {
                id: listPicks
                model: place.lists

                Pick {
                    id: listPick
                    required property var modelData
                    objectName: "favoritesList-" + modelData.name
                    text: modelData.name
                    count: hovered || listMenu.visible || keyed ? -1 : modelData.count
                    chosen: place.listId === modelData.id
                    keyed: sideColumn.at === "list:" + modelData.id
                    onClicked: place.listId = modelData.id

                    function openMenu() {
                        listMenu.popup(listMore, 0, listMore.height + 4)
                    }

                    IconButton {
                        id: listMore
                        // Shown while the keyboard is on the list too: the Menu key opens it.
                        visible: listPick.hovered || listMenu.visible || listPick.visualFocus || listPick.keyed
                        anchors.right: parent.right
                        anchors.rightMargin: 3
                        anchors.verticalCenter: parent.verticalCenter
                        extent: 24
                        iconName: "ellipsis"
                        iconSize: 14
                        tip: qsTr("List")
                        onClicked: listMenu.popup(listMore, 0, listMore.height + 4)
                    }
                    Menu {
                        id: listMenu
                        MenuItem {
                            text: qsTr("Rename")
                            iconName: "pencil"
                            onTriggered: naming.ask(listPick.modelData.id, listPick.modelData.name)
                        }
                        MenuItem {
                            text: qsTr("Save as a file")
                            iconName: "file-down"
                            onTriggered: Favorites.exportList(listPick.modelData.id)
                        }
                        MenuSeparator {}
                        MenuItem {
                            text: qsTr("Remove list")
                            iconName: "trash-2"
                            destructive: true
                            onTriggered: Favorites.removeList(listPick.modelData.id)
                        }
                    }
                }
            }
            // No lists yet: the two most people make first, one click each.
            Repeater {
                id: makePicks
                model: place.lists.length === 0 ? place.offeredLists : []

                Pick {
                    required property var modelData
                    text: qsTr("Make %1").arg(modelData)
                    keyed: sideColumn.at === "make:" + modelData
                    onClicked: place.listId = Favorites.addList(modelData)

                    Accessible.name: qsTr("Make a list called %1").arg(modelData)
                }
            }
            // The other thing somebody keeps here: whose work they do not want to miss.
            Item {
                visible: creatorsPick.visible
                width: 1
                height: 14
            }
            Pick {
                id: creatorsPick
                objectName: "favoritesCreators"
                visible: Creators.count > 0
                text: qsTr("Creators you follow")
                count: Creators.count
                keyed: sideColumn.at === "creators:"
                Accessible.role: Accessible.Button
                Accessible.checkable: false
                onClicked: place.host.openPlace({ kind: "creators", from: "favorites" })
            }
        }
    }

    // ---- the list ----
    Item {
        id: main
        x: place.mainX
        width: place.mainWidth
        height: parent.height

        Item {
            id: bar
            width: parent.width
            height: 34

            Label {
                id: heading
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, Math.max(80, tools.x - 16 - tally.width - 8))
                text: place.placeName
                role: "title"
            }
            Label {
                id: tally
                anchors.left: heading.right
                anchors.leftMargin: 8
                anchors.baseline: heading.baseline
                text: place.model.count === Favorites.count || place.listId !== "" ? String(place.model.count) : qsTr("%1 of %2").arg(place.model.count).arg(Favorites.count)
                role: "small"
                tabular: true
                color: Theme.textDim
            }

            Row {
                id: tools
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                Select {
                    objectName: "favoritesKindSelect"
                    visible: !place.side
                    width: 150
                    model: place.kinds
                    textRole: "label"
                    currentIndex: place.kinds.findIndex(k => k.key === place.kind)
                    onActivated: index => place.kind = place.kinds[index].key
                    Accessible.name: qsTr("Kind")
                }
                Select {
                    objectName: "favoritesListSelect"
                    visible: !place.side
                    width: 150
                    model: [{ id: "", name: qsTr("All favorites") }].concat(place.lists)
                    textRole: "name"
                    currentIndex: Math.max(0, place.lists.findIndex(l => l.id === place.listId) + 1)
                    onActivated: index => place.listId = index === 0 ? "" : place.lists[index - 1].id
                    Accessible.name: qsTr("List")
                }
                Select {
                    objectName: "favoritesSort"
                    width: place.side ? 170 : 150
                    model: place.sorts
                    textRole: "label"
                    currentIndex: Math.max(0, place.sorts.findIndex(s => s.value === place.sort))
                    onActivated: index => place.sort = place.sorts[index].value
                    Accessible.name: qsTr("Sort")
                }
                Button {
                    id: addButton
                    objectName: "favoritesAdd"
                    variant: "primary"
                    iconName: "plus"
                    enabled: place.model.count > 0
                    width: Math.min(implicitWidth, place.side ? 260 : 200)
                    text: place.aimed ? qsTr("Add to %1").arg(place.host.context.name) : qsTr("Add to an instance")
                    tip: place.listId !== "" ? qsTr("Everything in %1 that fits, in one go").arg(place.listName) : qsTr("Every favorite that fits, in one go")
                    onClicked: place.addInOneGo()
                }
                IconButton {
                    id: moreButton
                    objectName: "favoritesMore"
                    iconName: "ellipsis"
                    tip: qsTr("More")
                    onClicked: moreMenu.popup(moreButton, moreButton.width - moreMenu.width, moreButton.height + 6)

                    Menu {
                        id: moreMenu
                        width: 240
                        MenuItem {
                            visible: !place.side && Creators.count > 0
                            text: qsTr("Creators you follow")
                            iconName: "users"
                            onTriggered: place.host.openPlace({ kind: "creators", from: "favorites" })
                        }
                        MenuItem {
                            text: qsTr("Open a list from a file")
                            iconName: "file-up"
                            onTriggered: place.importList()
                        }
                        MenuItem {
                            text: place.listId !== "" ? qsTr("Save %1 as a file").arg(place.listName) : qsTr("Save all as a file")
                            iconName: "file-down"
                            enabled: place.model.count > 0
                            onTriggered: Favorites.exportList(place.listId)
                        }
                        MenuItem {
                            text: qsTr("Check them all again")
                            iconName: "refresh-cw"
                            enabled: Favorites.refreshState !== "checking" && Favorites.count > 0
                            onTriggered: Favorites.refresh(true)
                        }
                        MenuItem {
                            visible: place.aimed && !place.side
                            height: visible ? implicitHeight : 0
                            checkable: true
                            checked: place.host.hideInstalled
                            text: place.host.context ? qsTr("Hide what %1 has").arg(place.host.context.name) : ""
                            onTriggered: place.host.setHideInstalled(!place.host.hideInstalled)
                        }
                        MenuSeparator {}
                        MenuItem {
                            text: qsTr("New list")
                            iconName: "list-plus"
                            onTriggered: naming.ask("", "")
                        }
                        MenuItem {
                            visible: place.listId !== ""
                            height: visible ? implicitHeight : 0
                            text: qsTr("Rename %1").arg(place.listName)
                            iconName: "pencil"
                            onTriggered: naming.ask(place.listId, place.listName)
                        }
                        MenuItem {
                            visible: place.listId !== ""
                            height: visible ? implicitHeight : 0
                            text: qsTr("Remove %1").arg(place.listName)
                            iconName: "trash-2"
                            destructive: true
                            onTriggered: Favorites.removeList(place.listId)
                        }
                    }
                }
            }
        }

        // What is worth knowing before the list: a file that was damaged, sites that could not
        // be asked, favorites that were taken down. One line each, only when true.
        Column {
            id: notes
            y: bar.height + 10
            width: parent.width
            spacing: 6

            Note {
                objectName: "favoritesFileNote"
                visible: Favorites.fileState !== "ok"
                iconName: "file-warning"
                tone: Theme.warning
                text: Favorites.fileState === "restored"
                    ? qsTr("Your favorites file was damaged. Showing the copy from %1.").arg(Format.ago(Favorites.restoredFrom).toLowerCase())
                    : qsTr("Your favorites file could not be read. It is kept as %1.").arg(Favorites.setAside.split(/[\\/]/).pop())
                Button {
                    size: "sm"
                    variant: "ghost"
                    text: qsTr("Show file")
                    onClicked: Favorites.revealFile()
                }
                Button {
                    size: "sm"
                    text: qsTr("Try again")
                    onClicked: Favorites.retryFile()
                }
            }
            Note {
                objectName: "favoritesOffline"
                visible: Favorites.refreshState === "offline" && Favorites.count > 0
                iconName: "wifi-off"
                text: qsTr("Modrinth and CurseForge can't be reached. Showing what was saved.")
                Button {
                    size: "sm"
                    variant: "ghost"
                    text: qsTr("Try again")
                    onClicked: Favorites.refresh(true)
                }
            }
            Note {
                objectName: "favoritesGoneNote"
                visible: place.counts.gone > 0 && place.kind !== "gone"
                iconName: "circle-slash"
                text: Format.count(place.counts.gone, qsTr("1 favorite is no longer listed on its site"), qsTr("%1 favorites are no longer listed on their sites"))
                Button {
                    size: "sm"
                    variant: "ghost"
                    text: qsTr("Show")
                    onClicked: place.kind = "gone"
                }
                Button {
                    size: "sm"
                    text: place.counts.gone === 1 ? qsTr("Remove it") : qsTr("Remove them")
                    onClicked: Favorites.removeGone()
                }
            }
            Note {
                objectName: "favoritesHiddenNote"
                visible: place.aimed && place.host.hideInstalled && place.model.hidden > 0
                iconName: "eye-off"
                text: place.host.context ? Format.count(place.model.hidden, qsTr("1 that %2 already has is hidden"), qsTr("%1 that %2 already has are hidden")).arg(place.host.context.name) : ""
                Button {
                    size: "sm"
                    variant: "ghost"
                    text: qsTr("Show them")
                    onClicked: place.host.setHideInstalled(false)
                }
            }
        }

        ListView {
            id: view
            objectName: "favoritesList"
            y: notes.y + notes.height + (notes.height > 0 ? 8 : 0)
            width: parent.width
            height: parent.height - y
            clip: true
            model: place.model
            reuseItems: true
            cacheBuffer: 400
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: true
            keyNavigationEnabled: false
            highlightFollowsCurrentItem: false
            bottomMargin: 24
            currentIndex: -1

            Accessible.role: Accessible.List
            Accessible.name: place.placeName

            SmoothWheel {
                flickable: view
            }
            ScrollBar.vertical: ScrollBar {}

            function go(to) {
                currentIndex = Math.max(0, Math.min(count - 1, to))
                positionViewAtIndex(currentIndex, ListView.Contain)
            }

            LazyMenu {
                id: rowMenu
                prebuild: false
                menu: DiscoverResultMenu {}
            }
            function offer(hit, key, cell) {
                const m = rowMenu.build()
                if (!m)
                    return
                m.hit = hit
                m.what = key
                m.contextId = place.host.contextId
                m.act = () => place.host.install(hit, cell)
                m.openInstance = id => place.host.openInstance(Library.byId(id))
                m.popup(cell, Math.max(12, cell.width - 260), Math.min(cell.height - 8, 56))
            }

            Keys.onPressed: event => {
                const page = Math.max(1, Math.floor(height / 84))
                const key = place.model.keyAt(currentIndex)
                if (event.key === Qt.Key_Down) {
                    // A controller past the last row goes on to what is below, if anything.
                    if (Pad.active && currentIndex >= count - 1)
                        return
                    go(currentIndex + 1)
                } else if (event.key === Qt.Key_Up) {
                    if (currentIndex <= 0) {
                        currentIndex = -1
                        place.host.focusSearch()
                    } else {
                        go(currentIndex - 1)
                    }
                } else if (event.key === Qt.Key_PageDown) {
                    go(currentIndex + page)
                } else if (event.key === Qt.Key_PageUp) {
                    go(currentIndex - page)
                } else if (event.key === Qt.Key_Home) {
                    go(0)
                } else if (event.key === Qt.Key_End) {
                    go(count - 1)
                } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && key !== "") {
                    const hit = Favorites.hitFor(key)
                    if (!hit)
                        return
                    if (event.modifiers & Qt.ControlModifier)
                        place.host.install(hit, currentItem)
                    else
                        place.host.showProject(hit)
                } else if ((event.key === Qt.Key_Delete || (event.key === Qt.Key_D && (event.modifiers & Qt.ControlModifier))) && key !== "") {
                    // Out of Favorites, with Undo in the message; the cursor stays where it was.
                    const at = currentIndex
                    Favorites.remove(key)
                    Qt.callLater(() => view.go(Math.min(at, view.count - 1)))
                } else if (event.key === Qt.Key_Menu && currentItem) {
                    // What the row's button does as well, when the row is still listed: a
                    // controller has no Ctrl+Enter. The lists are in it too.
                    const hit = key !== "" ? Favorites.hitFor(key) : null
                    if (hit)
                        view.offer(hit, key, currentItem)
                    else
                        currentItem.openLists()
                } else {
                    return
                }
                event.accepted = true
            }

            delegate: Item {
                id: cell

                required property int index
                required property string key
                required property string title
                required property string author
                required property string summary
                required property string type
                required property string icon
                required property bool gone
                required property var lists
                required property bool known
                required property string former

                width: view.width
                height: 84

                function openLists() {
                    rowItem.listsAt()
                }

                FavoriteRow {
                    id: rowItem
                    width: parent.width
                    host: place.host
                    key: cell.key
                    title: cell.title
                    author: cell.author
                    summary: cell.summary
                    type: cell.type
                    icon: cell.icon
                    gone: cell.gone
                    lists: cell.lists
                    known: cell.known
                    former: cell.former
                    current: view.activeFocus && view.currentIndex === cell.index
                    onClicked: view.currentIndex = cell.index
                    onOpened: {
                        const hit = Favorites.hitFor(cell.key)
                        if (hit)
                            place.host.showProject(hit)
                    }
                }
            }
        }

        // Nothing starred at all: a place nobody has used yet.
        EmptyState {
            objectName: "favoritesEmpty"
            visible: Favorites.count === 0 && Favorites.fileState === "ok"
            y: view.y
            width: parent.width
            height: Math.min(380, parent.height - y)
            iconName: "star"
            title: qsTr("No favorites yet")
            detail: qsTr("Star a mod here in Discover, or in an instance's Content tab. Favorites keeps it for every instance, and adds them to a new one in one go.")

            Button {
                variant: "primary"
                iconName: "puzzle"
                text: qsTr("Browse mods")
                onClicked: place.host.type = "mod"
            }
            Button {
                iconName: "file-up"
                text: qsTr("Open a list from a file")
                onClicked: place.importList()
            }
        }

        // A search, a kind or a list that has nothing in it: words only.
        EmptyState {
            objectName: "favoritesNone"
            visible: Favorites.count > 0 && place.model.count === 0
            y: view.y
            width: parent.width
            height: Math.min(300, parent.height - y)
            quiet: true
            title: place.host.typed !== "" ? qsTr("Nothing in %1 matches \"%2\"").arg(place.placeName).arg(place.host.typed)
                 : place.model.hidden > 0 ? qsTr("%1 has all of these").arg(place.host.context ? place.host.context.name : "")
                 : place.listId !== "" ? qsTr("Nothing in %1 yet").arg(place.listName)
                 : qsTr("No %1 in Favorites").arg((place.kinds.find(k => k.key === place.kind) || { label: "" }).label.toLowerCase())
            detail: place.host.typed !== "" ? qsTr("Search looks at names, old names, authors and descriptions.")
                  : place.listId !== "" && place.kind === "all" ? qsTr("Right-click a star anywhere in Discover to put it in this list.") : ""

            Button {
                visible: place.host.typed !== ""
                iconName: "search"
                text: qsTr("Search Discover instead")
                onClicked: place.host.type = "mod"
            }
            Button {
                visible: place.kind !== "all" || place.listId !== ""
                iconName: "x"
                text: qsTr("Show all favorites")
                onClicked: {
                    place.kind = "all"
                    place.listId = ""
                }
            }
        }
    }

    FavoriteNameDialog {
        id: naming
        onNamed: (id, name) => {
            if (id === "")
                place.listId = Favorites.addList(name)
            else
                Favorites.renameList(id, name)
        }
    }
}
