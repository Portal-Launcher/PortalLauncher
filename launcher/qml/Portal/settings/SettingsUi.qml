pragma Singleton

import QtQuick
import Portal
import Portal.Backend
import "SettingsText.js" as SettingsText

// What the settings page is showing right now. Rows read it to decide whether
// they are visible and what to mark, so the search field does not have to know
// every row.
QtObject {
    id: ui

    // Where the disk space goes, by part. The storage bar, its legend and the
    // instance lists all read these: steps of the accent and the quiet text
    // colors, laid out so neighbours alternate light and dark and stay apart in
    // both looks.
    readonly property var storageColors: ({
        instances: Theme.accent,
        pool: Theme.mix(Theme.accent, Theme.text, 0.75),
        caches: Theme.mix(Theme.accent, Theme.surface, 0.3),
        java: Theme.mix(Theme.accent, Theme.text, 0.5),
        backups: Theme.textDisabled,
        archives: Theme.textMuted
    })

    property string query: ""
    readonly property var words: query.toLowerCase().split(/\s+/).filter(word => word.length > 0)
    readonly property bool searching: words.length > 0
    property bool changedOnly: false
    readonly property bool filtering: searching || changedOnly

    // One pending undo at a time; the bar at the bottom of the page shows it.
    property string undoText: ""
    property var undoAction: null
    property int undoSerial: 0

    function offerUndo(text, action) {
        undoText = text
        undoAction = action
        undoSerial++
    }

    function takeUndo() {
        const action = undoAction
        dismissUndo()
        if (action)
            action()
    }

    function dismissUndo() {
        undoAction = null
        undoText = ""
    }

    // The toast for something Storage moved to the recycle bin: the same words
    // and the same Undo button the library uses. The storage section listens for
    // the key and calls Storage.undoMove with the id.
    function recycleToast(id, name, bytes) {
        App.toastAction("success", qsTr("%1 moved to the recycle bin").arg(name), qsTr("Portal now uses %1 less.").arg(SettingsText.bytes(bytes)), qsTr("Undo"), "storage.undoMove:" + id)
    }

    // A row asks to leave for an instance's own page.
    signal openInstance(string instanceId)
}
