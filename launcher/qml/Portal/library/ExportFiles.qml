import QtQuick
import Portal

// The files of an export, to leave some out: folders that open, a tick for each, and
// how big they are. Stays closed, and looks at nothing, until somebody wants it.
Column {
    id: picker

    // The backend's InstanceExportFiles.
    property var files: null
    property bool open: false
    property bool started: false
    readonly property bool ready: files !== null && files.ready

    // The box is as tall as its rows: two at the least, which is also the room the wait and the
    // empty note take, and seven and a half at the most, so a longer list shows that it scrolls.
    readonly property int rowHeight: 30
    readonly property real boxHeight: Math.round(Math.min(Math.max(ready ? list.count : 0, 2), 7.5) * rowHeight) + 10
    // What opening the list can add to the height of what holds it, at the most.
    readonly property real room: Math.round(7.5 * rowHeight) + 10 + spacing

    // The files are wanted now: the dialog has the backend look at them and says what is ticked to begin with.
    signal wanted()

    // Another format or another instance: what was known is of no use any more.
    function startOver(stayOpen) {
        started = false
        open = stayOpen && open
        begin()
    }

    function begin() {
        if (!open || started)
            return
        started = true
        wanted()
    }

    // The same without showing them, for a choice that depends on what is there.
    function take() {
        if (started)
            return
        started = true
        wanted()
    }

    function setGroups(names, on) {
        for (const name of names)
            files.setGroup(name, on)
    }

    // A tick for a whole group, level with what is ticked below.
    function follow(box, names) {
        if (!ready)
            return
        const states = names.map(n => files.groups[n]).filter(s => s !== undefined)
        if (states.length > 0)
            box.checkState = states.every(s => s === "all") ? Qt.Checked : states.every(s => s === "none") ? Qt.Unchecked : Qt.PartiallyChecked
    }

    spacing: 8

    Item {
        width: parent.width
        height: 24

        SettingsLink {
            objectName: "exportChooseFiles"
            anchors.verticalCenter: parent.verticalCenter
            text: picker.open ? qsTr("Hide files and folders") : qsTr("Choose files and folders")
            trailingIconName: picker.open ? "chevron-up" : "chevron-down"
            onClicked: {
                picker.open = !picker.open
                picker.begin()
            }
        }
        Label {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            visible: picker.started && picker.ready && picker.files.count > 0
            text: !visible ? "" : picker.files.leftOutCount > 0 ? qsTr("%1 of %2").arg(picker.files.chosenSize).arg(picker.files.totalSize) : picker.files.totalSize
            role: "small"
            color: Theme.textMuted
        }
    }

    Rectangle {
        visible: picker.open
        width: parent.width
        height: picker.boxHeight
        radius: Theme.radius
        color: Theme.raised
        border.width: 1
        border.color: Theme.line

        // A folder that opens makes room below it in a moment rather than at once.
        Behavior on height {
            enabled: !Theme.reduceMotion && picker.ready
            NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic }
        }

        Row {
            anchors.centerIn: parent
            visible: !picker.ready
            spacing: 10

            Spinner {
                anchors.verticalCenter: parent.verticalCenter
                visible: picker.open && !picker.ready
            }
            Label {
                text: qsTr("Looking at the files")
                color: Theme.textMuted
            }
        }
        Label {
            anchors.centerIn: parent
            visible: picker.ready && picker.files.count === 0
            text: qsTr("There are no files to choose from")
            color: Theme.textMuted
        }

        ListView {
            id: list
            objectName: "exportFileList"
            anchors.fill: parent
            anchors.margins: 5
            visible: picker.ready
            enabled: picker.enabled
            opacity: enabled ? 1 : 0.5
            clip: true
            model: picker.open ? picker.files : null
            reuseItems: true
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: true
            keyNavigationEnabled: true
            highlightMoveDuration: 0

            Accessible.role: Accessible.Tree
            Accessible.name: qsTr("Files and folders to export")

            // Right opens a folder, Left closes it, Space ticks.
            Keys.onSpacePressed: picker.files.toggle(currentIndex)
            Keys.onRightPressed: picker.files.setOpen(currentIndex, true)
            Keys.onLeftPressed: picker.files.setOpen(currentIndex, false)

            SmoothWheel {
                flickable: list
            }

            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: entry

                required property int index
                required property string name
                required property int depth
                required property bool folder
                required property bool open
                required property string size
                required property int ticked
                required property bool locked

                readonly property real indent: Math.min(depth, 8) * 18

                width: list.width
                height: picker.rowHeight

                Accessible.role: Accessible.TreeItem
                Accessible.name: entry.locked ? qsTr("%1, %2, always included").arg(name).arg(size) : qsTr("%1, %2").arg(name).arg(size)
                Accessible.checkable: !locked
                Accessible.checked: ticked === Qt.Checked
                Accessible.onToggleAction: picker.files.toggle(entry.index)
                Accessible.onPressAction: entry.press()

                function press() {
                    list.currentIndex = index
                    if (folder)
                        picker.files.setOpen(index, !open)
                    else
                        picker.files.toggle(index)
                }

                HoverHandler {
                    id: entryHover
                }
                TapHandler {
                    gesturePolicy: TapHandler.ReleaseWithinBounds
                    onTapped: entry.press()
                }
                Rectangle {
                    anchors.fill: parent
                    anchors.rightMargin: 9
                    radius: Theme.radiusSm
                    color: entryHover.hovered ? Theme.hover : "transparent"
                }
                FocusRing {
                    visible: entry.ListView.isCurrentItem && list.activeFocus
                    anchors.margins: 1
                    ringRadius: Theme.radiusSm
                    z: 3
                }
                Icon {
                    x: 6 + entry.indent
                    anchors.verticalCenter: parent.verticalCenter
                    visible: entry.folder
                    name: entry.open ? "chevron-down" : "chevron-right"
                    size: 14
                    color: Theme.textMuted
                }
                CheckBox {
                    id: tick
                    x: 26 + entry.indent
                    anchors.verticalCenter: parent.verticalCenter
                    tristate: true
                    enabled: !entry.locked
                    focusPolicy: Qt.NoFocus
                    Accessible.ignored: true
                    // The list says what is ticked; a click only asks it to change.
                    nextCheckState: () => tick.checkState
                    onClicked: picker.files.toggle(entry.index)

                    Binding {
                        target: tick
                        property: "checkState"
                        value: entry.ticked
                    }
                }
                Icon {
                    id: kind
                    x: 53 + entry.indent
                    anchors.verticalCenter: parent.verticalCenter
                    name: entry.folder ? (entry.open ? "folder-open" : "folder") : "file"
                    size: 15
                    color: entry.ticked === Qt.Unchecked ? Theme.textDim : Theme.textMuted
                }
                Label {
                    x: kind.x + 23
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(0, (entry.locked ? alwaysNote.x : amount.x) - x - 10)
                    text: entry.name
                    elide: Text.ElideMiddle
                    color: entry.ticked === Qt.Unchecked ? Theme.textDim : Theme.text
                }
                // Said, not only shown as a tick that cannot be changed: the export needs these.
                Label {
                    id: alwaysNote
                    visible: entry.locked
                    anchors.right: amount.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("always included")
                    role: "small"
                    color: Theme.textMuted
                }
                Label {
                    id: amount
                    anchors.right: parent.right
                    anchors.rightMargin: 18
                    anchors.verticalCenter: parent.verticalCenter
                    text: entry.size
                    role: "small"
                    color: Theme.textMuted
                }
            }
        }
    }
}
