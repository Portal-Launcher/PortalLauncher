import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "SettingsText.js" as SettingsText

// Every instance by the room it takes, the ones nobody has started for months,
// and the archives. Archive packs an instance into one file and takes it out of
// the library; Restore brings it back. Removing goes to the recycle bin and can
// be undone. Totals at the top follow every change.
Dialog {
    id: dlg

    // all, stale, archived
    property string tab: "all"
    property string filter: ""
    property string note: ""
    property var noteUndo: null
    // Set while the note offers to take something back out of the recycle bin,
    // so closing the dialog hands the Undo over to a toast.
    property var noteMove: null

    readonly property var words: filter.toLowerCase().split(/\s+/).filter(w => w.length > 0)
    readonly property var source: tab === "stale" ? Storage.staleInstances : tab === "archived" ? Storage.archives : Storage.instances
    readonly property var rows: {
        if (words.length === 0)
            return source
        return source.filter(r => {
            const hay = r.name.toLowerCase()
            return words.every(w => hay.indexOf(w) >= 0)
        })
    }
    readonly property real biggest: rows.reduce((best, r) => Math.max(best, r.bytes), 1)
    readonly property bool archivedTab: tab === "archived"

    function openOn(which) {
        tab = which
        open()
    }

    function say(text, undo) {
        note = text
        noteUndo = undo ?? null
        noteMove = null
        noteTimer.restart()
    }

    function sayMoved(id, name, bytes) {
        say((Qt.platform.os === "windows" ? qsTr("%1 moved to the recycle bin. Portal now uses %2 less.") : qsTr("%1 moved to the trash. Portal now uses %2 less.")).arg(name).arg(SettingsText.bytes(bytes)), () => Storage.undoMove(id))
        noteMove = { id: id, name: name, bytes: bytes }
    }

    function archiveAllStale() {
        LibraryFlow.archiveMany(Storage.staleInstances.map(row => row.instanceId))
    }

    // LB and RB on a controller: the list before or after this one. A popup is not on the
    // way up from the focused control, so the header and the list each hand it here.
    function stepTab(step) {
        const order = ["all", "stale", "archived"]
        const to = order.indexOf(tab) + step
        if (to >= 0 && to < order.length)
            tab = order[to]
        return true
    }

    width: Math.min(800, roomWide - 48)
    title: qsTr("Instance storage")
    subtitle: Storage.archives.length > 0
              ? qsTr("%1 using %2. %3 archived, using %4.").arg(qsTr("%Ln instances", "", Storage.instances.length)).arg(SettingsText.bytes(Storage.instancesBytes)).arg(Storage.archives.length).arg(SettingsText.bytes(Storage.archivesBytes))
              : qsTr("%1 using %2.").arg(qsTr("%Ln instances", "", Storage.instances.length)).arg(SettingsText.bytes(Storage.instancesBytes))

    onAboutToShow: {
        LibraryFlow.archivesSaid = true
        filter = ""
        filterField.clear()
        note = ""
        noteMove = null
    }
    onClosed: {
        LibraryFlow.archivesSaid = false
        // Leaving with an Undo still on offer: it moves to a toast.
        const move = noteMove
        note = ""
        noteMove = null
        if (move)
            SettingsUi.recycleToast(move.id, move.name, move.bytes)
    }
    Component.onDestruction: LibraryFlow.archivesSaid = false
    onRowsChanged: {
        const keep = list.contentY
        Qt.callLater(() => list.contentY = Math.max(0, Math.min(keep, list.contentHeight - list.height)))
    }

    Timer {
        id: noteTimer
        interval: 9000
        onTriggered: {
            dlg.note = ""
            dlg.noteMove = null
        }
    }

    Connections {
        target: Storage
        enabled: dlg.opened
        function onArchived(instanceId, name, freed, inBin) {
            const much = SettingsText.bytes(freed)
            const frees = !(freed >= 1e6) ? "" : !inBin ? qsTr("That freed %1.").arg(much)
                        : Qt.platform.os === "windows" ? qsTr("Emptying the recycle bin frees %1.").arg(much) : qsTr("Emptying the trash frees %1.").arg(much)
            dlg.say((qsTr("Archived %1.").arg(name) + " " + frees).trim(), () => Storage.restore("ar-" + instanceId))
        }
        // What it came back without is said by the window, which has room for the names.
        function onRestored(name, instanceId, missing) {
            if (missing === 0)
                dlg.say(qsTr("%1 is back in your library.").arg(name))
        }
        // An instance goes the library's way, and the window already says so with its own Undo.
        function onMovedToRecycleBin(id, name, freed) {
            if (Storage.isArchive(id))
                dlg.sayMoved(id, name, freed)
        }
        function onMovedBack(id, name, bytes) {
            dlg.say(qsTr("%1 is back.").arg(name))
        }
    }

    SettingsFocusFollow {}

    Item {
        width: parent.width
        height: Theme.controlHeight

        function padShoulder(step) {
            return dlg.stepTab(step)
        }

        Segmented {
            id: tabs
            objectName: "storageTabs"
            options: [
                { value: "all", label: qsTr("Largest first") },
                { value: "stale", label: qsTr("Not played in %1 months").arg(Storage.staleMonths) + (Storage.staleInstances.length > 0 ? " (" + Storage.staleInstances.length + ")" : "") },
                { value: "archived", label: qsTr("Archived") + (Storage.archives.length > 0 ? " (" + Storage.archives.length + ")" : "") }
            ]
            value: dlg.tab
            onPicked: v => {
                dlg.tab = v
                value = Qt.binding(() => dlg.tab)
            }
        }
        SearchField {
            id: filterField
            objectName: "storageFilter"
            anchors.right: parent.right
            width: Math.max(150, Math.min(240, parent.width - tabs.width - 16))
            placeholderText: qsTr("Filter by name")
            onTextChanged: dlg.filter = text
        }
    }

    Label {
        visible: text.length > 0
        width: parent.width
        text: {
            if (dlg.tab === "stale" && Storage.staleInstances.length > 0)
                return qsTr("%1 using %2. Archiving packs each into one smaller file and takes it out of your library.").arg(qsTr("%Ln instances", "", Storage.staleInstances.length)).arg(SettingsText.bytes(Storage.staleBytes))
            if (dlg.tab === "archived" && Storage.archives.length > 0)
                return qsTr("Kept as one file each in %1. Restore any of them and it returns to your library as it was.").arg(Storage.archiveFolder)
            return ""
        }
        color: Theme.textMuted
        role: "small"
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        lineHeight: 1.3
    }

    Rectangle {
        width: parent.width
        height: Math.max(232, Math.min(list.contentHeight + 2, (dlg.parent ? dlg.parent.height : 720) - 380))
        radius: Theme.radiusLg
        color: Theme.window
        border.width: 1
        border.color: Theme.line

        function padShoulder(step) {
            return dlg.stepTab(step)
        }

        ListView {
            id: list
            objectName: "storageList"
            anchors.fill: parent
            anchors.margins: 1
            clip: true
            model: dlg.rows
            reuseItems: true
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: true
            keyNavigationEnabled: true
            highlightMoveDuration: 0
            Accessible.role: Accessible.List
            Accessible.name: dlg.title

            // Enter archives (or restores) the row the keyboard is on, Delete
            // moves it to the recycle bin, Ctrl+Z takes the last move back.
            function act(remove) {
                const row = dlg.rows[currentIndex]
                if (!row)
                    return
                const id = row.archiveId ?? row.instanceId
                if (remove)
                    Storage.moveToRecycleBin(id)
                else if (row.archiveId !== undefined)
                    Storage.restore(id)
                else
                    LibraryFlow.archive(id)
            }
            Keys.onReturnPressed: act(false)
            Keys.onEnterPressed: act(false)
            Keys.onDeletePressed: act(true)
            // Right goes into the row's buttons, for a controller that has no Delete key.
            Keys.onRightPressed: {
                const row = itemAtIndex(currentIndex)
                if (row)
                    row.focusActions(0)
            }

            // From a button, Up and Down take the same button to the row above or below.
            function stepRows(by, slot) {
                const to = currentIndex + by
                if (to < 0 || to >= count) {
                    forceActiveFocus(Qt.TabFocusReason)
                    return
                }
                currentIndex = to
                positionViewAtIndex(to, ListView.Contain)
                const row = itemAtIndex(to)
                if (!row || !row.focusActions(slot))
                    forceActiveFocus(Qt.TabFocusReason)
            }
            Keys.onPressed: event => {
                if (event.matches(StandardKey.Undo) && dlg.noteUndo !== null) {
                    undoLink.clicked()
                    event.accepted = true
                }
            }

            SmoothWheel {
                flickable: list
            }

            ScrollBar.vertical: ScrollBar {}

            delegate: SettingsStorageRow {
                id: entry

                required property var modelData
                required property int index
                readonly property bool isArchive: modelData.archiveId !== undefined
                readonly property string key: isArchive ? modelData.archiveId : (modelData.instanceId ?? "")

                width: list.width
                row: modelData
                prefix: "storageDialog"
                actionsOnHover: true
                listKeys: true
                archived: isArchive
                maxBytes: dlg.biggest
                first: index === 0
                current: ListView.isCurrentItem && list.activeFocus
                progress: Storage.working[key] ?? -1
                onArchive: LibraryFlow.archive(key)
                onRestore: Storage.restore(key)
                onRecycle: Storage.moveToRecycleBin(key)
                onLeaveActions: list.forceActiveFocus(Qt.TabFocusReason)
                onStepRows: (by, slot) => list.stepRows(by, slot)
            }
        }

        EmptyState {
            anchors.fill: parent
            visible: dlg.rows.length === 0
            quiet: dlg.words.length > 0
            iconName: dlg.words.length > 0 ? "search-x" : dlg.tab === "stale" ? "check" : dlg.tab === "archived" ? "archive" : "package-open"
            title: dlg.words.length > 0 ? qsTr("Nothing is called \"%1\"").arg(dlg.filter.trim())
                 : dlg.tab === "stale" ? qsTr("Nothing has been left alone that long")
                 : dlg.tab === "archived" ? qsTr("No archives yet")
                 : qsTr("No instances yet")
            detail: dlg.words.length > 0 ? ""
                  : dlg.tab === "stale" ? qsTr("Every instance was played in the last %1 months.").arg(Storage.staleMonths)
                  : dlg.tab === "archived" ? qsTr("Archive an instance you are not using and it takes less room, and comes back whenever you want it.")
                  : ""
        }
    }

    Item {
        width: parent.width
        height: 24

        Label {
            visible: dlg.note.length > 0
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - undoLink.width - 12
            text: dlg.note
            role: "small"
            color: Theme.textMuted
        }
        SettingsLink {
            id: undoLink
            objectName: "storageDialogUndo"
            visible: dlg.note.length > 0 && dlg.noteUndo !== null
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Undo")
            onClicked: {
                const undo = dlg.noteUndo
                dlg.note = ""
                dlg.noteUndo = null
                dlg.noteMove = null
                if (undo)
                    undo()
            }
        }
    }

    actions: [
        Button {
            visible: dlg.tab === "stale" && Storage.staleInstances.length > 0 && dlg.words.length === 0
            objectName: "storageArchiveAllStale"
            iconName: "archive"
            text: qsTr("Archive all %1").arg(Storage.staleInstances.length)
            onClicked: dlg.archiveAllStale()
        },
        Button {
            objectName: "storageDone"
            variant: "secondary"
            text: qsTr("Done")
            onClicked: dlg.close()
        }
    ]
}
