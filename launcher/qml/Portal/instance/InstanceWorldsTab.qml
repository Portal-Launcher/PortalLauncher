import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords

// The worlds of this instance, with backups one click away.
Item {
    id: tab

    property var host: null
    readonly property var inst: host.instance
    readonly property var worlds: host.detail.worlds
    // Set by the page: rows come once the tab is finished, and leave before it does (see InstancePage).
    property bool built: false
    // What Minecraft counted in each world, read off the interface thread; a line on each card.
    readonly property var counted: {
        Stats.revision
        const out = {}
        if (inst)
            for (const p of Stats.game(inst.instanceId).places || [])
                if (p.kind === "world" && p.state !== "none")
                    out[p.folder] = p
        return out
    }
    readonly property bool anyCounted: Object.values(counted).some(p => p.state === "ok")
    readonly property int cardHeight: 118
    readonly property int rowGap: 28
    onInstChanged: if (inst) Qt.callLater(() => { if (tab.inst) Stats.want(tab.inst.instanceId) })
    Component.onCompleted: if (inst) Stats.want(inst.instanceId)
    readonly property real scrollY: list.visible ? list.contentY - list.originY + list.topMargin : 0

    readonly property int barHeight: 62
    readonly property int gap: 32
    readonly property int columns: Math.max(1, Math.floor((host.usable + gap) / (470 + gap)))
    readonly property real cardWidth: Math.floor((host.usable - (columns - 1) * gap) / columns)
    readonly property var rows: {
        const out = []
        const all = sorted
        for (let i = 0; i < all.length; i += columns)
            out.push(all.slice(i, i + columns))
        return out
    }

    // "played" is the order the worlds come in.
    property string sort: Library.pref("worlds.sort", "played")
    readonly property var sorted: {
        if (sort === "name")
            return worlds.all.slice().sort((a, b) => a.name.localeCompare(b.name))
        if (sort === "size")
            return worlds.all.slice().sort((a, b) => b.size - a.size)
        return worlds.all
    }
    function setSort(key) {
        sort = key
        Library.setPref("worlds.sort", key)
    }

    // What was photographed in each world, by its folder.
    readonly property var pictures: {
        const out = {}
        for (const p of host.detail.screenshots.places)
            if (p.kind === "world" && p.folder.length > 0)
                out[p.folder] = p
        return out
    }

    // What stands in for those without a picture.
    readonly property var scenes: InstanceWords.scenesFor(worlds.all.map(w => ({ id: w.folder, name: w.name })), Scenes)

    // The screenshots the player gave to worlds. What the game keeps of one is only 64 dots wide.
    readonly property var chosen: host.detail.screenshots.worldPictures

    function askName(world, copying) {
        namer.active = true
        namer.item.ask(world, copying)
    }
    function about(world) {
        sheet.active = true
        sheet.item.show(world)
    }

    // The entries are made when the menu opens, because the list of deleted worlds changes.
    function showDeleted(anchor) {
        while (deletedMenu.count > 0)
            deletedMenu.takeItem(0).destroy()
        for (const w of worlds.removed) {
            deletedMenu.addItem(restoreEntry.createObject(null, {
                world: w,
                enabled: w.busy.length === 0,
                text: qsTr("Restore %1").arg(w.name.length > 30 ? w.name.substring(0, 29) + "..." : w.name)
            }))
        }
        deletedMenu.popup(anchor, anchor.width - deletedMenu.width, anchor.height + 6)
    }

    function showMenu(world, anchor) {
        worldMenu.target = world
        worldMenu.popup(anchor, 0, anchor.height + 4)
    }

    function lab(c) {
        if (c.what === "restore" && worlds.all.length > 0) {
            restore.world = worlds.all[0]
            restore.open()
        } else if (c.what === "delete" && worlds.all.length > 0) {
            worlds.remove(worlds.all[c.index || 0])
        } else if (c.what === "worldName" && worlds.all.length > 0) {
            askName(sorted[c.index || 0], c.copying === true)
            if (c.name !== undefined)
                namer.item.commit(c.name)
        } else if (c.what === "about" && worlds.all.length > 0) {
            about(sorted[c.index || 0])
        } else if (c.what === "sortWorlds") {
            setSort(c.by)
        } else if (c.what === "menu" && worlds.all.length > 0) {
            worldMenu.target = worlds.all[0]
            worldMenu.popup(list, host.gutter + 240, host.inset + barHeight + 100)
        }
    }

    ListView {
        id: list
        objectName: "worldList"
        anchors.fill: parent
        visible: tab.worlds.all.length > 0
        topMargin: tab.host.fullInset + tab.barHeight
        bottomMargin: 28
        model: tab.built ? tab.rows : null
        boundsBehavior: Flickable.StopAtBounds
        reuseItems: true
        // The arrows are for going from card to card; a list that took them would only move its
        // own current row and keep them from getting there.
        keyNavigationEnabled: false

        SmoothWheel {
            flickable: list
        }
        ScrollBar.vertical: ScrollBar {
            topPadding: tab.host.inset + tab.barHeight + 3
        }

        delegate: Item {
            id: rowItem

            required property var modelData

            width: list.width
            height: tab.cardHeight + tab.rowGap

            Row {
                x: tab.host.gutter
                spacing: tab.gap

                Repeater {
                    model: tab.columns

                    InstanceWorldCard {
                        id: cardItem
                        required property int index
                        width: tab.cardWidth
                        world: rowItem.modelData[index] ?? null
                        counted: world ? tab.counted[world.folder] ?? null : null
                        showCounted: tab.anyCounted
                        height: tab.cardHeight
                        menuOpen: worldMenu.opened && worldMenu.target === world
                        place: world ? tab.pictures[world.folder] ?? null : null
                        chosen: world ? tab.chosen[world.folder] ?? "" : ""
                        scene: world ? tab.scenes[world.folder] ?? -1 : -1
                        onAboutRequested: tab.about(world)
                        onPlaceRequested: tab.host.openPlace(place.key)
                        onPlayRequested: tab.worlds.play(world)
                        onBackupRequested: tab.worlds.backUp(world)
                        onMenuRequested: anchor => tab.showMenu(world, anchor)
                    }
                }
            }
        }
    }

    // Where the first card goes. The bar above keeps Import and the deleted worlds,
    // which matters most right after the last world was deleted.
    EmptyList {
        objectName: "noWorlds"
        visible: tab.worlds.all.length === 0
        x: tab.host.gutter
        y: tab.host.fullInset + tab.barHeight
        width: tab.columns > 1 ? tab.cardWidth : tab.host.usable
        height: 132
        outlined: false
        text: qsTr("No worlds in this instance")
        detail: qsTr("Make one in game, or drop a world folder or .zip here.")

        Button {
            size: "sm"
            iconName: "play"
            text: qsTr("Play")
            onClicked: Library.launch(tab.inst)
        }
    }

    // A world folder or a .zip of one, dropped anywhere on the tab, is imported.
    DropArea {
        id: drop
        anchors.fill: parent
        anchors.topMargin: tab.host.inset
        keys: ["text/uri-list"]
        onDropped: event => {
            if (event.hasUrls) {
                tab.worlds.importFrom(event.urls)
                event.accept()
            }
        }

        Rectangle {
            visible: drop.containsDrag
            anchors.fill: parent
            anchors.margins: 12
            radius: Theme.radiusLg
            color: Theme.alpha(Theme.accent, 0.1)
            border.width: 2
            border.color: Theme.accent
            z: 10

            Label {
                anchors.centerIn: parent
                text: qsTr("Drop to import the world")
                role: "title"
            }
        }
    }

    Rectangle {
        y: tab.host.inset
        width: parent.width
        height: tab.barHeight
        color: Theme.window

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
            opacity: tab.scrollY > 2 ? 1 : 0
        }
        Label {
            x: tab.host.gutter
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, parent.width - x - barTools.width - tab.host.gutter - 16)
            text: tab.worlds.all.length === 0 ? qsTr("No worlds")
                : InstanceWords.listed([qsTr("%Ln worlds", "", tab.worlds.all.length),
                  qsTr("%1 on disk").arg(InstanceWords.bytes(tab.worlds.all.reduce((sum, w) => sum + w.size, 0)))])
            color: Theme.textMuted
        }
        Row {
            id: barTools
            anchors.right: parent.right
            anchors.rightMargin: tab.host.gutter
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

            Button {
                id: sortButton
                objectName: "worldSort"
                visible: tab.worlds.all.length > 1 && tab.host.usable > 620
                variant: "ghost"
                iconName: "arrow-down-up"
                text: sortMenu.labels[tab.sort] || sortMenu.labels.played
                tip: qsTr("Sort by")
                onClicked: sortMenu.popup(sortButton, sortButton.width - sortMenu.width, sortButton.height + 6)

                Menu {
                    id: sortMenu
                    readonly property var labels: ({ "played": qsTr("Last played"), "name": qsTr("Name"), "size": qsTr("Size") })
                    MenuItem {
                        text: sortMenu.labels.played
                        checkable: true
                        autoExclusive: true
                        checked: tab.sort !== "name" && tab.sort !== "size"
                        onTriggered: tab.setSort("played")
                    }
                    MenuItem {
                        text: sortMenu.labels.name
                        checkable: true
                        autoExclusive: true
                        checked: tab.sort === "name"
                        onTriggered: tab.setSort("name")
                    }
                    MenuItem {
                        text: sortMenu.labels.size
                        checkable: true
                        autoExclusive: true
                        checked: tab.sort === "size"
                        onTriggered: tab.setSort("size")
                    }
                }
            }
            Button {
                id: deletedButton
                objectName: "deletedWorlds"
                visible: tab.worlds.removed.length > 0
                variant: "ghost"
                iconName: "archive-restore"
                text: qsTr("Deleted %1").arg(tab.worlds.removed.length)
                tip: qsTr("Worlds you deleted are kept in backups")
                onClicked: tab.showDeleted(deletedButton)

                Menu {
                    id: deletedMenu
                    width: 300
                }
            }
            IconButton {
                iconName: "folder-open"
                tip: qsTr("Open the saves folder")
                onClicked: App.openLegacy("folder", tab.inst.instanceId + "/saves")
            }
            Button {
                objectName: "importWorld"
                iconName: "download"
                text: qsTr("Import a world")
                tip: qsTr("Pick a .zip, or drop a world folder or .zip anywhere on this tab")
                busy: tab.worlds.importing
                onClicked: tab.worlds.importWorld()
            }
        }
    }

    Component {
        id: restoreEntry

        MenuItem {
            property var world: null
            iconName: "archive-restore"
            onTriggered: tab.worlds.restoreRemoved(world)
        }
    }

    Menu {
        id: worldMenu

        property var target: null
        // One thing at a time is done to a world.
        readonly property bool free: target !== null && target.busy.length === 0
        readonly property var place: target ? tab.pictures[target.folder] ?? null : null

        MenuItem {
            text: qsTr("Play this world")
            iconName: "play"
            enabled: worldMenu.free
            onTriggered: tab.worlds.play(worldMenu.target)
        }
        MenuItem {
            objectName: "worldMenuAbout"
            text: qsTr("About this world")
            iconName: "info"
            onTriggered: tab.about(worldMenu.target)
        }
        MenuItem {
            visible: worldMenu.place !== null
            text: worldMenu.place ? qsTr("%Ln screenshots from here", "", worldMenu.place.count) : ""
            iconName: "images"
            onTriggered: tab.host.openPlace(worldMenu.place.key)
        }
        MenuSeparator {}
        MenuItem {
            objectName: "worldMenuRename"
            text: qsTr("Rename")
            iconName: "pencil"
            enabled: worldMenu.free
            onTriggered: tab.askName(worldMenu.target, false)
        }
        MenuItem {
            objectName: "worldMenuDuplicate"
            text: qsTr("Duplicate")
            iconName: "copy-plus"
            enabled: worldMenu.free
            onTriggered: tab.askName(worldMenu.target, true)
        }
        MenuItem {
            objectName: "worldMenuBackup"
            text: qsTr("Back up now")
            iconName: "archive"
            enabled: worldMenu.free
            onTriggered: tab.worlds.backUp(worldMenu.target)
        }
        MenuItem {
            objectName: "worldMenuRestore"
            text: qsTr("Restore a backup")
            iconName: "archive-restore"
            enabled: worldMenu.free
            onTriggered: {
                restore.world = worldMenu.target
                restore.open()
            }
        }
        MenuItem {
            text: qsTr("Save as a .zip")
            iconName: "file-archive"
            enabled: worldMenu.free
            onTriggered: tab.worlds.saveAs(worldMenu.target)
        }
        Menu {
            id: copyMenu
            title: qsTr("Copy to another instance")
            iconName: "arrow-right-left"
            enabled: worldMenu.free
            // Every other instance, made a few at a time while the world's menu is open: a library can be long.
            Instantiator {
                active: worldMenu.visible
                asynchronous: true
                model: Library.all.filter(i => i !== tab.inst)
                delegate: MenuItem {
                    required property var modelData
                    text: modelData.name.length > 36 ? modelData.name.substring(0, 35) + "..." : modelData.name
                    onTriggered: tab.worlds.copyTo(worldMenu.target, modelData)
                }
                onObjectAdded: (index, object) => copyMenu.insertItem(index, object)
                onObjectRemoved: (index, object) => copyMenu.removeItem(object)
            }
        }
        MenuItem {
            text: qsTr("Open folder")
            iconName: "folder-open"
            onTriggered: tab.worlds.openFolder(worldMenu.target)
        }
        MenuItem {
            text: qsTr("Make a desktop shortcut")
            iconName: "monitor"
            onTriggered: App.makeShortcut({ instanceId: tab.inst.instanceId, kind: "world", name: worldMenu.target.name, folder: worldMenu.target.folder })
        }
        MenuSeparator {}
        MenuItem {
            objectName: "worldMenuDelete"
            text: qsTr("Delete")
            iconName: "trash-2"
            destructive: true
            enabled: worldMenu.free
            onTriggered: tab.worlds.remove(worldMenu.target)
        }
    }

    Dialog {
        id: restore

        property var world: null
        readonly property var backups: world ? world.backups : []

        objectName: "restoreDialog"
        width: Math.min(520, roomWide - 48)
        title: world ? qsTr("Restore \"%1\"").arg(world.name) : ""
        subtitle: qsTr("Pick a moment to go back to. The world as it is now is saved as a new backup first.")

        Column {
            width: parent.width

            // Six in sight; the older ones are further down.
            ListView {
                id: backupList
                objectName: "backupList"
                readonly property bool scrolls: count > 6
                width: parent.width
                height: Math.min(count, 6) * 50
                clip: true
                model: restore.backups
                interactive: scrolls
                boundsBehavior: Flickable.StopAtBounds
                // The arrows go from button to button down the rows, not to the list's own current row.
                keyNavigationEnabled: false

                Accessible.role: Accessible.List
                Accessible.name: qsTr("Backups")

                SmoothWheel {
                    flickable: backupList
                    enabled: backupList.scrolls
                }
                ScrollBar.vertical: ScrollBar {
                    persistent: true
                }

                delegate: Item {
                    id: backup

                    required property var modelData
                    required property int index

                    width: backupList.width - (backupList.scrolls ? 16 : 0)
                    height: 50

                    Rectangle {
                        visible: backup.index > 0
                        width: parent.width
                        height: 1
                        color: Theme.line
                    }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - restoreButton.width - 12
                        spacing: 2

                        Label {
                            width: parent.width
                            text: InstanceWords.day(backup.modelData.when)
                            role: "strong"
                        }
                        Label {
                            width: parent.width
                            text: InstanceWords.listed([Format.ago(backup.modelData.when), InstanceWords.backupReason(backup.modelData.reason), InstanceWords.bytes(backup.modelData.size)])
                            role: "small"
                            color: Theme.textMuted
                        }
                    }
                    Button {
                        id: restoreButton
                        objectName: "restore-" + backup.index
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        text: qsTr("Restore")
                        enabled: restore.world !== null && restore.world.busy.length === 0
                        onActiveFocusChanged: if (activeFocus) backupList.positionViewAtIndex(backup.index, ListView.Contain)
                        onClicked: {
                            tab.worlds.restore(restore.world, backup.modelData.backupId)
                            restore.close()
                        }
                    }
                }
            }
            Label {
                visible: restore.world !== null && restore.world.backups.length === 0
                width: parent.width
                text: qsTr("This world has no backups yet. Portal makes one before each launch when World backups is on in Settings, or you can make one now.")
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.3
            }
        }

        actions: [
            Button {
                visible: restore.world !== null && restore.world.backups.length === 0
                iconName: "archive"
                text: qsTr("Back up now")
                enabled: restore.world !== null && restore.world.busy.length === 0
                onClicked: {
                    tab.worlds.backUp(restore.world)
                    restore.close()
                }
            },
            Button {
                variant: "ghost"
                text: qsTr("Close")
                onClicked: restore.close()
            }
        ]
    }

    // Both are built when they are first asked for.
    Loader {
        id: namer
        active: false
        sourceComponent: InstanceWorldName {
            worlds: tab.worlds
        }
    }
    Loader {
        id: sheet
        active: false
        sourceComponent: InstanceWorldSheet {
            worlds: tab.worlds
            host: tab.host
            counted: world ? tab.counted[world.folder] ?? null : null
            place: world ? tab.pictures[world.folder] ?? null : null
            chosen: world ? tab.chosen[world.folder] ?? "" : ""
        }
    }
}
