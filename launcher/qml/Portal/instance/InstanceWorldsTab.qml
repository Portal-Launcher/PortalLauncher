import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "../friends"
import "../world"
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
    readonly property int cardHeight: 132
    onInstChanged: if (inst) Qt.callLater(() => { if (tab.inst) Stats.want(tab.inst.instanceId) })
    Component.onCompleted: {
        if (inst)
            Stats.want(inst.instanceId)
        sortOut()
        findTrial()
    }
    readonly property real scrollY: list.visible ? list.contentY - list.originY + list.topMargin : 0

    readonly property int barHeight: 62
    readonly property int gap: 16
    readonly property int columns: Math.max(1, Math.floor((host.usable + gap) / (300 + gap)))
    readonly property real cardWidth: Math.floor((host.usable - (columns - 1) * gap) / columns)
    // Worlds friends keep going together stand first. While one is out to this PC its folder is among Minecraft's own;
    // it has its card already.
    readonly property var together: SharedWorlds.revision >= 0 && inst ? SharedWorlds.inInstance(inst.instanceId) : []
    readonly property string togetherKey: together.join() + "|" + (inst ? SharedWorlds.foldersIn(inst.instanceId).join("/").toLowerCase() : "")
    property var own: []
    function sortOut() {
        const folders = inst ? SharedWorlds.foldersIn(inst.instanceId).map(f => f.toLowerCase()) : []
        own = worlds.all.filter(w => folders.indexOf(w.folder.toLowerCase()) < 0)
        shared = together
    }
    // The same list until one comes or goes, so the cards aren't made again each time something moves on one.
    property var shared: []
    onTogetherKeyChanged: sortOut()
    readonly property int shownCount: shared.length + own.length
    readonly property var rows: {
        const out = []
        const all = shared.map(id => ({ sharedId: id })).concat(own)
        for (let i = 0; i < all.length; i += columns)
            out.push(all.slice(i, i + columns))
        return out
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

    // Where the size of a world is, on a map of it.
    function showSpace(world) {
        if (!world)
            return
        space.active = true
        space.item.show(tab.inst, world)
    }

    // Whether a world survives another version, tried on a copy.
    function showTrial(world) {
        if (!world)
            return
        trial.active = true
        trial.item.show(tab.inst, world)
    }
    // The bell leads here when a trial is over. The list of worlds may still be on its way.
    readonly property string trialWanted: host.trialWanted
    onTrialWantedChanged: findTrial()
    function findTrial() {
        const world = trialWanted.length > 0 ? worlds.all.find(w => w.folder === trialWanted) : undefined
        if (!world)
            return
        host.trialWanted = ""
        showTrial(world)
    }
    Connections {
        target: tab.worlds
        function onAllChanged() {
            tab.sortOut()
            tab.findTrial()
        }
    }

    function lab(c) {
        if (c.what === "trial") {
            showTrial(worlds.all.find(w => w.folder === c.world) || worlds.all[0])
            if (trial.item)
                console.info("trial " + trial.item.lab(c))
        } else if (c.what === "restore" && worlds.all.length > 0) {
            restore.world = worlds.all[0]
            restore.open()
        } else if (c.what === "delete" && worlds.all.length > 0) {
            worlds.remove(worlds.all[c.index || 0])
        } else if (c.what === "menu" && worlds.all.length > 0) {
            worldMenu.target = worlds.all[0]
            worldMenu.popup(list, host.gutter + 240, host.inset + barHeight + 100)
        } else if (c.what === "space") {
            if (c.world !== undefined || !space.item)
                showSpace(worlds.all.find(w => w.folder === c.world) || worlds.all[0])
            if (space.item)
                console.info("space " + space.item.lab(c))
        }
    }

    ListView {
        id: list
        objectName: "worldList"
        anchors.fill: parent
        visible: tab.shownCount > 0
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
            height: tab.cardHeight + tab.gap

            Row {
                x: tab.host.gutter
                spacing: tab.gap

                Repeater {
                    model: tab.columns

                    Item {
                        id: cell
                        required property int index
                        readonly property var entry: rowItem.modelData[index] ?? null
                        readonly property string sharedId: entry && entry.sharedId !== undefined ? entry.sharedId : ""
                        width: tab.cardWidth
                        height: tab.cardHeight

                        Loader {
                            anchors.fill: parent
                            active: cell.sharedId.length > 0
                            sourceComponent: SharedWorldCard {
                                worldId: cell.sharedId
                            }
                        }
                        InstanceWorldCard {
                            id: cardItem
                            anchors.fill: parent
                            world: cell.sharedId.length > 0 ? null : cell.entry
                            counted: world ? tab.counted[world.folder] ?? null : null
                            showCounted: tab.anyCounted
                            canShare: SharedWorlds.available && Crew.testOf(tab.inst.instanceId).test === undefined
                            onShareRequested: ShareFlow.keepGoing(tab.inst.instanceId, world)
                            menuOpen: worldMenu.opened && worldMenu.target === world
                            onPlayRequested: tab.worlds.play(world)
                            onBackupRequested: tab.worlds.backUp(world)
                            onMenuRequested: anchor => tab.showMenu(world, anchor)
                        }
                    }
                }
            }
        }
    }

    // Where the first card goes. The bar above keeps Import and the deleted worlds,
    // which matters most right after the last world was deleted.
    EmptyList {
        objectName: "noWorlds"
        visible: tab.shownCount === 0
        x: tab.host.gutter
        y: tab.host.fullInset + tab.barHeight
        width: tab.columns > 1 ? tab.cardWidth : tab.host.usable
        height: 132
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
            text: tab.shownCount === 0 ? qsTr("No worlds")
                : Format.count(tab.shownCount, qsTr("1 world"), qsTr("%1 worlds")) + "  /  "
                  + qsTr("%1 on disk").arg(InstanceWords.bytes(tab.worlds.all.reduce((sum, w) => sum + w.size, 0)))
            color: Theme.textMuted
        }
        Row {
            id: barTools
            anchors.right: parent.right
            anchors.rightMargin: tab.host.gutter
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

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

        MenuItem {
            text: qsTr("Play this world")
            iconName: "play"
            enabled: worldMenu.free
            onTriggered: tab.worlds.play(worldMenu.target)
        }
        MenuItem {
            objectName: "worldMenuTogether"
            visible: SharedWorlds.available && Crew.testOf(tab.inst.instanceId).test === undefined
            text: qsTr("Keep it going together")
            iconName: "users"
            enabled: worldMenu.free
            onTriggered: ShareFlow.keepGoing(tab.inst.instanceId, worldMenu.target)
        }
        MenuSeparator {}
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
        Menu {
            id: copyMenu
            title: qsTr("Copy to another instance")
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
            objectName: "worldSpaceEntry"
            text: qsTr("What takes up space")
            iconName: "map"
            onTriggered: tab.showSpace(worldMenu.target)
        }
        MenuItem {
            objectName: "worldTrialEntry"
            text: qsTr("Try on another version")
            iconName: "flask-conical"
            onTriggered: tab.showTrial(worldMenu.target)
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

    // Built when it is first asked for.
    Loader {
        id: space
        active: false
        sourceComponent: WorldSpaceSheet {}
    }
    Loader {
        id: trial
        active: false
        sourceComponent: WorldTrialSheet {
            game: tab.host.detail.game
            worlds: tab.worlds
            onPackWanted: tab.host.openPackVersions()
        }
    }

    // Built when it is first asked for.
    Loader {
        id: space
        active: false
        sourceComponent: WorldSpaceSheet {}
    }
    Loader {
        id: trial
        active: false
        sourceComponent: WorldTrialSheet {
            game: tab.host.detail.game
            worlds: tab.worlds
            onPackWanted: tab.host.openPackVersions()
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
                            text: Format.ago(backup.modelData.when) + "  /  " + InstanceWords.backupReason(backup.modelData.reason) + "  /  " + InstanceWords.bytes(backup.modelData.size)
                            role: "small"
                            color: Theme.textDim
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
}
