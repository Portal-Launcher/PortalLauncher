import QtQuick
import Portal
import Portal.Backend

// Right-click menu for an instance. One menu is shared by the whole page.
Menu {
    id: actions

    property var instance: null
    readonly property bool busy: instance !== null && (instance.running || instance.launching)

    signal openRequested(var instance)
    signal personalizeRequested(var instance)
    signal newGroupRequested(var instance)

    MenuItem {
        text: actions.busy ? qsTr("Stop") : qsTr("Play")
        iconName: actions.busy ? "square" : "play"
        shortcut: "Enter"
        onTriggered: actions.busy ? Library.stop(actions.instance) : Library.launch(actions.instance)
    }
    MenuItem {
        text: qsTr("Open")
        iconName: "panel-right-open"
        onTriggered: actions.openRequested(actions.instance)
    }
    MenuSeparator {}
    MenuItem {
        text: actions.instance && actions.instance.pinned ? qsTr("Unpin from sidebar") : qsTr("Pin to sidebar")
        iconName: actions.instance && actions.instance.pinned ? "pin-off" : "pin"
        onTriggered: Library.togglePinned(actions.instance)
    }
    Menu {
        title: qsTr("Move to group")
        Repeater {
            model: Library.groups
            MenuItem {
                required property var modelData
                text: modelData.title
                iconName: modelData.icon
                checkable: true
                checked: actions.instance !== null && actions.instance.group === modelData.name
                onTriggered: Library.setGroup(actions.instance, modelData.name)
            }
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
        shortcut: "F2"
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
        text: qsTr("Duplicate")
        iconName: "copy"
        onTriggered: App.openLegacy("copy", actions.instance.instanceId)
    }
    MenuItem {
        text: qsTr("Export")
        iconName: "package"
        onTriggered: App.openLegacy("export", actions.instance.instanceId)
    }
    MenuSeparator {}
    MenuItem {
        text: qsTr("Delete")
        iconName: "trash-2"
        destructive: true
        shortcut: "Del"
        onTriggered: App.openLegacy("delete", actions.instance.instanceId)
    }
}
