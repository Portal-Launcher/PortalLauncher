import QtQuick
import Portal
import Portal.Backend

// Right-click menu for an instance. One is shared by a whole page: set
// `instance`, then popup(). The menu is built on first use or when the window
// is quiet (see LazyMenu), not with the page.
Item {
    id: actions

    property var instance: null
    // Set to more than one instance for the menu of a selection: what can be done to all of them.
    property var many: []
    readonly property bool bulk: many.length > 1
    readonly property bool busy: instance !== null && (instance.running || instance.launching)
    readonly property bool opened: lazy.opened || bulkLazy.opened
    readonly property bool allPinned: bulk && many.every(i => i.pinned)
    readonly property bool anyBusy: bulk && many.some(i => i.running || i.launching)

    signal openRequested(var instance)
    signal packVersionsRequested(var instance)
    signal personalizeRequested(var instance)
    // `instance` is one instance, or a list of them from the menu of a selection.
    signal newGroupRequested(var instance)
    signal removeManyRequested(var instances)
    // Picking without Ctrl or Shift, for a controller: offered only where `selectable` says
    // there is a selection to make (the library), and `picked` says this one is in it.
    property bool selectable: false
    property bool picked: false
    property bool allPicked: false
    signal selectRequested(var instance)
    signal selectAllRequested()
    signal clearSelectionRequested()

    width: 0
    height: 0

    function popup(anchor, x, y) {
        if (bulk)
            bulkLazy.popup(anchor, x, y)
        else
            lazy.popup(anchor, x, y)
    }

    LazyMenu {
        id: bulkLazy

        menu: Menu {
            MenuItem {
                enabled: false
                text: qsTr("%1 instances").arg(actions.many.length)
            }
            MenuItem {
                visible: actions.selectable && !actions.allPicked
                text: qsTr("Select all")
                onTriggered: actions.selectAllRequested()
            }
            MenuItem {
                visible: actions.selectable
                text: qsTr("Clear selection")
                onTriggered: actions.clearSelectionRequested()
            }
            MenuSeparator {}
            MenuItem {
                text: actions.allPinned ? qsTr("Unpin from sidebar") : qsTr("Pin to sidebar")
                iconName: actions.allPinned ? "pin-off" : "pin"
                onTriggered: Library.setPinnedMany(actions.many, !actions.allPinned)
            }
            Menu {
                id: bulkGroupMenu
                title: qsTr("Move to group")

                Instantiator {
                    model: Library.groups
                    delegate: MenuItem {
                        required property var modelData
                        text: modelData.title
                        iconName: modelData.icon
                        onTriggered: Library.setGroupMany(actions.many, modelData.name)
                    }
                    onObjectAdded: (index, object) => bulkGroupMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => bulkGroupMenu.removeItem(object)
                }
                MenuSeparator {}
                MenuItem {
                    text: qsTr("New group")
                    iconName: "folder-plus"
                    onTriggered: actions.newGroupRequested(actions.many)
                }
            }
            MenuSeparator {}
            MenuItem {
                objectName: "menuArchiveMany"
                text: qsTr("Archive %1").arg(actions.many.length)
                iconName: "archive"
                enabled: !actions.anyBusy
                onTriggered: LibraryFlow.archiveMany(actions.many.map(i => i.instanceId))
            }
            MenuItem {
                text: qsTr("Delete %1").arg(actions.many.length)
                iconName: "trash-2"
                destructive: true
                enabled: !actions.anyBusy
                onTriggered: actions.removeManyRequested(actions.many)
            }
        }
    }

    // Straight to the recycle bin; the toast the shell shows afterwards can undo it.
    function remove(target) {
        if (!target)
            return
        if (target.running || target.launching) {
            App.toast("warning", qsTr("%1 is running").arg(target.name), qsTr("Stop it before deleting it."))
            return
        }
        Library.remove(target)
    }

    LazyMenu {
        id: lazy

        menu: Menu {
            MenuItem {
                text: actions.busy ? qsTr("Stop") : qsTr("Play")
                iconName: actions.busy ? "stop" : "play"
                onTriggered: actions.busy ? Library.stop(actions.instance) : Library.launch(actions.instance)
            }
            MenuItem {
                visible: actions.instance !== null && actions.instance.running
                text: actions.instance !== null && actions.instance.asideState === "aside" ? qsTr("Continue") : qsTr("Set aside")
                iconName: actions.instance !== null && actions.instance.asideState === "aside" ? "play" : "pause"
                onTriggered: actions.instance.asideState === "aside" ? Library.press(actions.instance) : Library.setAside(actions.instance)
            }
            MenuItem {
                text: qsTr("Open")
                iconName: "panel-right-open"
                onTriggered: actions.openRequested(actions.instance)
            }
            MenuItem {
                objectName: "menuPackVersions"
                visible: actions.instance !== null && !!actions.instance.pack.project
                text: qsTr("Modpack versions and updates")
                iconName: "package"
                onTriggered: actions.packVersionsRequested(actions.instance)
            }
            MenuItem {
                visible: actions.selectable
                text: qsTr("Select")
                checkable: true
                checked: actions.picked
                onTriggered: actions.selectRequested(actions.instance)
            }
            MenuSeparator {}
            MenuItem {
                text: actions.instance && actions.instance.pinned ? qsTr("Unpin from sidebar") : qsTr("Pin to sidebar")
                iconName: actions.instance && actions.instance.pinned ? "pin-off" : "pin"
                onTriggered: Library.togglePinned(actions.instance)
            }
            Menu {
                id: groupMenu
                title: qsTr("Move to group")

                // Items made by an Instantiator, so the list follows the groups.
                Instantiator {
                    model: Library.groups
                    delegate: MenuItem {
                        required property var modelData
                        text: modelData.title
                        iconName: modelData.icon
                        checkable: true
                        checked: actions.instance !== null && actions.instance.group === modelData.name
                        onTriggered: Library.setGroup(actions.instance, modelData.name)
                    }
                    onObjectAdded: (index, object) => groupMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => groupMenu.removeItem(object)
                }
                MenuSeparator {}
                MenuItem {
                    text: qsTr("New group")
                    iconName: "folder-plus"
                    onTriggered: actions.newGroupRequested(actions.instance)
                }
            }
            MenuItem {
                text: qsTr("Change icon and cover")
                iconName: "image"
                onTriggered: actions.personalizeRequested(actions.instance)
            }
            MenuItem {
                text: qsTr("Rename")
                iconName: "pencil"
                onTriggered: actions.personalizeRequested(actions.instance)
            }
            MenuSeparator {}
            MenuItem {
                text: qsTr("Share with friends")
                iconName: "send"
                onTriggered: ShareFlow.share(actions.instance)
            }
            MenuItem {
                text: qsTr("Open folder")
                iconName: "folder-open"
                onTriggered: App.openLegacy("folder", actions.instance.instanceId)
            }
            MenuItem {
                objectName: "menuShortcut"
                text: qsTr("Make a desktop shortcut")
                iconName: "monitor"
                onTriggered: App.makeShortcut({ instanceId: actions.instance.instanceId })
            }
            MenuItem {
                text: qsTr("Duplicate")
                iconName: "copy"
                onTriggered: LibraryFlow.duplicate(actions.instance)
            }
            MenuItem {
                text: qsTr("Export")
                iconName: "package"
                onTriggered: LibraryFlow.exportInstance(actions.instance)
            }
            MenuItem {
                objectName: "menuDownloadFiles"
                enabled: actions.instance !== null && !actions.instance.fetching && !actions.busy
                text: actions.instance && actions.instance.fetching ? qsTr("Downloading the game files") : qsTr("Download all game files now")
                iconName: "download"
                onTriggered: Library.downloadGameFiles(actions.instance)
            }
            MenuItem {
                objectName: "menuRepairFiles"
                enabled: actions.instance !== null && !actions.instance.fetching && !actions.busy
                text: qsTr("Check and repair game files")
                iconName: "shield-check"
                onTriggered: Library.repairGameFiles(actions.instance)
            }
            MenuSeparator {}
            MenuItem {
                objectName: "menuArchive"
                enabled: !actions.busy
                text: qsTr("Archive")
                iconName: "archive"
                onTriggered: LibraryFlow.archive(actions.instance.instanceId)
            }
            MenuItem {
                objectName: "menuDelete"
                text: qsTr("Delete")
                iconName: "trash-2"
                destructive: true
                onTriggered: actions.remove(actions.instance)
            }
        }
    }
}
