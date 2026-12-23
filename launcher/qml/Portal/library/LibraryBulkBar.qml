import QtQuick
import Portal
import Portal.Backend

// What can be done to many instances at once. It rises from the bottom edge while
// two or more are selected (one is what the card's own menu is for) and leaves
// when the selection does.
Item {
    id: bar

    property var view: null
    readonly property int count: view ? view.selectedCount : 0
    readonly property bool shown: count > 1
    // Read when a button is pressed, not kept: the selection changes under it.
    function picked() {
        return view ? view.selectedItems() : []
    }
    readonly property bool allPinned: {
        if (!view || count === 0)
            return false
        view.selectionRevision
        Library.revision
        return picked().every(i => i.pinned)
    }
    readonly property bool anyBusy: {
        if (!view || count === 0)
            return false
        view.selectionRevision
        Library.running.length
        return picked().some(i => i.running || i.launching)
    }

    signal newGroupRequested(var instances)
    signal removeRequested(var instances)

    width: row.implicitWidth + 20
    height: 50
    y: parent ? parent.height - (shown ? height + 20 : -12) : 0
    opacity: shown ? 1 : 0
    visible: opacity > 0

    Accessible.role: Accessible.ToolBar
    Accessible.name: qsTr("%1 instances selected").arg(count)

    Behavior on y {
        NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }
    Behavior on opacity {
        NumberAnimation { duration: Theme.fast }
    }

    SoftShadow {
        anchors.fill: plate
        offset.y: 12
        radius: plate.radius
        blur: 34
        color: Theme.shadow
    }
    Rectangle {
        id: plate
        anchors.fill: parent
        radius: Theme.radiusLg
        color: Theme.raised
        border.width: 1
        border.color: Theme.lineStrong
    }
    // Presses on the bar stay on the bar.
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
    }

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 4

        Label {
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: 8
            rightPadding: 10
            text: qsTr("%1 selected").arg(bar.count)
            role: "strong"
            tabular: true
        }
        Button {
            id: groupButton
            objectName: "bulkGroup"
            variant: "ghost"
            iconName: "folder-input"
            text: qsTr("Move to group")
            onClicked: groupMenu.popup(groupButton, 0, -groupMenu.implicitHeight - 8)

            Menu {
                id: groupMenu

                Instantiator {
                    model: Library.groups
                    delegate: MenuItem {
                        required property var modelData
                        text: modelData.title
                        iconName: modelData.icon
                        onTriggered: Library.setGroupMany(bar.picked(), modelData.name)
                    }
                    onObjectAdded: (index, object) => groupMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => groupMenu.removeItem(object)
                }
                MenuSeparator {}
                MenuItem {
                    text: qsTr("New group")
                    iconName: "folder-plus"
                    onTriggered: bar.newGroupRequested(bar.picked())
                }
            }
        }
        Button {
            objectName: "bulkPin"
            variant: "ghost"
            iconName: bar.allPinned ? "pin-off" : "pin"
            text: bar.allPinned ? qsTr("Unpin") : qsTr("Pin")
            tip: bar.allPinned ? qsTr("Take them out of the sidebar") : qsTr("Keep them in the sidebar")
            onClicked: Library.setPinnedMany(bar.picked(), !bar.allPinned)
        }
        Button {
            objectName: "bulkArchive"
            variant: "ghost"
            iconName: "archive"
            text: qsTr("Archive")
            enabled: !bar.anyBusy
            tip: bar.anyBusy ? qsTr("Stop the ones that are running first") : qsTr("Pack each into one file and take it out of your library")
            onClicked: LibraryFlow.archiveMany(bar.picked().map(i => i.instanceId))
        }
        Button {
            objectName: "bulkDelete"
            variant: "ghost"
            iconName: "trash-2"
            text: qsTr("Delete")
            enabled: !bar.anyBusy
            tip: bar.anyBusy ? qsTr("Stop the ones that are running first") : (Qt.platform.os === "windows" ? qsTr("To the recycle bin. One Undo brings them all back.") : qsTr("To the trash. One Undo brings them all back."))
            onClicked: bar.removeRequested(bar.picked())
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 1
            height: 22
            color: Theme.line
        }
        Button {
            objectName: "bulkSelectAll"
            variant: "ghost"
            visible: bar.view !== null && bar.count < bar.view.matchCount
            text: qsTr("Select all %1").arg(bar.view ? bar.view.matchCount : 0)
            onClicked: bar.view.selectAll()
        }
        IconButton {
            objectName: "bulkClear"
            iconName: "x"
            tip: qsTr("Clear selection")
            shortcut: "Esc"
            onClicked: bar.view.clearSelection()
        }
    }
}
