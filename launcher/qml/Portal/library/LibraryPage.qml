import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

Item {
    id: page

    property string view: "grid"   // grid, list
    property var selected: null

    signal openInstance(var instance)
    signal createRequested(string how)

    readonly property int gutter: 28
    readonly property int gap: 16
    readonly property int minCard: 232
    readonly property real usable: Math.max(200, width - gutter * 2)
    readonly property int gridColumns: Math.max(1, Math.floor((usable + gap) / (minCard + gap)))
    readonly property real cardWidth: Math.floor((usable - (gridColumns - 1) * gap) / gridColumns)
    readonly property real cardHeight: Math.round(cardWidth * 9 / 16) + 64
    readonly property bool filtering: lib.search.length > 0 || lib.filter !== "all"

    function focusSearch() {
        search.forceActiveFocus()
        search.selectAll()
    }

    function clearFilters() {
        search.clear()
        lib.filter = "all"
    }

    function showMenu(instance, item, x, y) {
        page.selected = instance
        menu.instance = instance
        menu.popup(item, x, y)
    }

    // Arrow keys walk the grid in reading order.
    function moveSelection(delta) {
        const flat = lib.flat
        if (flat.length === 0)
            return
        let i = flat.indexOf(page.selected)
        i = i < 0 ? 0 : Math.max(0, Math.min(flat.length - 1, i + delta))
        page.selected = flat[i]
        for (let r = 0; r < lib.rows.length; r++) {
            if (lib.rows[r].kind === "cards" && lib.rows[r].items.indexOf(page.selected) >= 0) {
                list.positionViewAtIndex(r, ListView.Contain)
                break
            }
        }
    }

    LibraryView {
        id: lib
        columns: page.view === "grid" ? page.gridColumns : 1
        search: search.text
    }

    InstanceMenu {
        id: menu
        onOpenRequested: instance => page.openInstance(instance)
        onPersonalizeRequested: instance => personalize.show(instance)
        onNewGroupRequested: instance => {
            groupDialog.pending = instance
            groupDialog.create()
        }
    }

    CreateInstanceDialog {
        id: createDialog
        onCreated: instance => {
            page.selected = instance
            App.toast("success", qsTr("%1 is ready").arg(instance.name), qsTr("Press Play to download the game and start."))
        }
    }

    PersonalizeDialog {
        id: personalize
    }

    GroupDialog {
        id: groupDialog
        property var pending: null
        onCreated: name => {
            if (pending)
                Library.setGroup(pending, name)
            pending = null
        }
    }

    function labPersonalize(index) {
        personalize.show(Library.all[index])
    }

    function labEditGroup(index) {
        groupDialog.edit(Library.groups[index])
    }

    function create(how) {
        if (how === "create")
            createDialog.open()
        else
            page.createRequested(how)
    }

    Keys.onPressed: event => {
        const step = page.view === "grid" ? page.gridColumns : 1
        if (event.key === Qt.Key_Right) {
            moveSelection(page.view === "grid" ? 1 : 0)
        } else if (event.key === Qt.Key_Left) {
            moveSelection(page.view === "grid" ? -1 : 0)
        } else if (event.key === Qt.Key_Down) {
            moveSelection(step)
        } else if (event.key === Qt.Key_Up) {
            moveSelection(-step)
        } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && page.selected) {
            if (event.modifiers & Qt.ControlModifier)
                page.openInstance(page.selected)
            else
                Library.launch(page.selected)
        } else if (event.key === Qt.Key_Space && page.selected) {
            page.openInstance(page.selected)
        } else if (event.key === Qt.Key_Menu && page.selected) {
            showMenu(page.selected, list, page.gutter, 80)
        } else {
            return
        }
        event.accepted = true
    }

    // Header
    Item {
        id: header
        width: parent.width
        height: page.view === "list" && lib.rows.length > 0 ? 166 : 138
        z: 2

        Rectangle {
            anchors.fill: parent
            color: Theme.window
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
            opacity: list.contentY > list.originY + 2 ? 1 : 0

            Behavior on opacity {
                NumberAnimation { duration: Theme.fast }
            }
        }

        ListHeader {
            visible: page.view === "list" && lib.rows.length > 0
            x: page.gutter - 10
            width: page.usable + 20
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 2
            sort: lib.sort
            onSortPicked: key => lib.sort = key
        }

        Label {
            id: title
            x: page.gutter
            y: 26
            text: qsTr("Library")
            role: "display"
        }
        Label {
            anchors.left: title.right
            anchors.leftMargin: 14
            anchors.baseline: title.baseline
            visible: Library.count > 0
            text: Format.count(Library.count, qsTr("1 instance"), qsTr("%1 instances")) + "  /  " + qsTr("%1 h played").arg(Format.hours(Library.totalPlaytime))
            role: "meta"
            color: Theme.textDim
        }

        Button {
            id: createButton
            objectName: "newInstanceButton"
            anchors.right: parent.right
            anchors.rightMargin: page.gutter
            y: 28
            variant: "primary"
            iconName: "plus"
            text: qsTr("New instance")
            onClicked: createMenu.popup(createButton, 0, createButton.height + 6)

            Menu {
                id: createMenu
                MenuItem {
                    text: qsTr("Create from scratch")
                    iconName: "box"
                    shortcut: "Ctrl+N"
                    onTriggered: page.create("create")
                }
                MenuItem {
                    text: qsTr("Browse modpacks")
                    iconName: "compass"
                    onTriggered: page.createRequested("browse")
                }
                MenuSeparator {}
                MenuItem {
                    text: qsTr("Import a file or link")
                    iconName: "download"
                    onTriggered: page.createRequested("import")
                }
                MenuItem {
                    text: qsTr("Bring in from another launcher")
                    iconName: "arrow-right-left"
                    onTriggered: page.createRequested("launchers")
                }
                MenuItem {
                    text: qsTr("Join a friend's shared pack")
                    iconName: "users"
                    onTriggered: page.createRequested("join")
                }
            }
        }

        Row {
            id: tools
            x: page.gutter
            y: 86
            spacing: 8

            SearchField {
                id: search
                objectName: "librarySearch"
                width: 250
                placeholderText: qsTr("Filter instances")
                hint: "Ctrl F"
                Keys.onDownPressed: {
                    list.forceActiveFocus()
                    page.moveSelection(0)
                }
            }

            Item { width: 4; height: 1 }

            Repeater {
                model: [
                    { key: "all", label: qsTr("All"), icon: "" },
                    { key: "pinned", label: qsTr("Pinned"), icon: "pin" },
                    { key: "modded", label: qsTr("Modded"), icon: "" },
                    { key: "vanilla", label: qsTr("Vanilla"), icon: "" },
                    { key: "shared", label: qsTr("Shared"), icon: "users" },
                    { key: "updates", label: qsTr("Updates"), icon: "arrow-up" }
                ]

                Chip {
                    required property var modelData
                    visible: page.width > 980 || modelData.key === "all" || modelData.key === "pinned"
                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData.label
                    iconName: modelData.icon
                    checked: lib.filter === modelData.key
                    onClicked: lib.filter = modelData.key
                }
            }
        }

        Row {
            anchors.right: parent.right
            anchors.rightMargin: page.gutter
            anchors.verticalCenter: tools.verticalCenter
            spacing: 8

            Button {
                id: sortButton
                variant: "ghost"
                iconName: "arrow-down-up"
                text: sortMenu.labels[lib.sort]
                tip: qsTr("Sort by")
                onClicked: sortMenu.popup(sortButton, 0, sortButton.height + 6)

                Menu {
                    id: sortMenu
                    readonly property var labels: ({
                        "lastPlayed": qsTr("Last played"),
                        "name": qsTr("Name"),
                        "playtime": qsTr("Most played"),
                        "created": qsTr("Newest"),
                        "version": qsTr("Minecraft version")
                    })
                    Repeater {
                        model: ["lastPlayed", "name", "playtime", "created", "version"]
                        MenuItem {
                            required property string modelData
                            text: sortMenu.labels[modelData]
                            checkable: true
                            checked: lib.sort === modelData
                            onTriggered: lib.sort = modelData
                        }
                    }
                }
            }
            IconButton {
                iconName: "folders"
                active: lib.grouped
                tip: lib.grouped ? qsTr("Stop grouping") : qsTr("Group instances")
                onClicked: lib.grouped = !lib.grouped
            }
            Segmented {
                objectName: "viewToggle"
                value: page.view
                options: [
                    { value: "grid", icon: "layout-grid", tip: qsTr("Grid") },
                    { value: "list", icon: "list", tip: qsTr("List") }
                ]
                onPicked: v => page.view = v
            }
        }
    }

    ListView {
        id: list
        objectName: "libraryList"
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        clip: true
        topMargin: 6
        bottomMargin: 28
        model: lib.rows
        reuseItems: true
        cacheBuffer: 600
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        focus: true
        visible: lib.matchCount > 0 || lib.rows.length > 0

        SmoothWheel {
            flickable: list
        }

        ScrollBar.vertical: ScrollBar {}

        delegate: Item {
            id: rowItem

            required property var modelData
            required property int index

            readonly property bool isHeader: modelData.kind === "header"

            width: list.width
            height: isHeader ? 44 : page.view === "grid" ? page.cardHeight + page.gap : 52

            Loader {
                active: rowItem.isHeader
                x: page.gutter
                width: page.usable
                height: 44
                sourceComponent: GroupHeader {
                    group: rowItem.modelData.group
                    onEditRequested: groupDialog.edit(group)
                }
            }

            Loader {
                active: !rowItem.isHeader && page.view === "grid"
                x: page.gutter
                sourceComponent: Row {
                    spacing: page.gap

                    Repeater {
                        model: page.gridColumns

                        InstanceCard {
                            id: cardItem
                            required property int index
                            width: page.cardWidth
                            instance: rowItem.modelData.items[index] ?? null
                            selected: instance !== null && page.selected === instance
                            menuOpen: menu.opened && menu.instance === instance
                            onOpened: {
                                page.selected = instance
                                page.openInstance(instance)
                            }
                            onMenuRequested: (x, y) => page.showMenu(instance, cardItem, x, y)
                        }
                    }
                }
            }

            Loader {
                active: !rowItem.isHeader && page.view === "list"
                x: page.gutter - 10
                width: page.usable + 20
                sourceComponent: InstanceRow {
                    id: listRow
                    instance: rowItem.modelData.items[0] ?? null
                    selected: instance !== null && page.selected === instance
                    menuOpen: menu.opened && menu.instance === instance
                    onOpened: {
                        page.selected = instance
                        page.openInstance(instance)
                    }
                    onMenuRequested: (x, y) => page.showMenu(instance, listRow, x, y)
                }
            }
        }
    }

    EmptyState {
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        visible: Library.count === 0
        iconName: "box"
        title: qsTr("Your library is empty")
        detail: qsTr("An instance is one copy of Minecraft with its own version, mods and worlds. Make one, or bring over what you already have.")

        Button {
            variant: "primary"
            iconName: "plus"
            text: qsTr("Create an instance")
            onClicked: page.create("create")
        }
        Button {
            iconName: "arrow-right-left"
            text: qsTr("Bring in from another launcher")
            onClicked: page.createRequested("launchers")
        }
    }

    EmptyState {
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        visible: Library.count > 0 && lib.matchCount === 0 && lib.rows.length === 0
        iconName: "search-x"
        title: search.text.length > 0 ? qsTr("Nothing matches \"%1\"").arg(search.text) : qsTr("Nothing here yet")
        detail: search.text.length > 0 ? qsTr("Check the spelling, or search by Minecraft version, loader or group name.") : qsTr("No instance fits this filter.")

        Button {
            iconName: "x"
            text: qsTr("Clear filters")
            onClicked: page.clearFilters()
        }
    }
}
