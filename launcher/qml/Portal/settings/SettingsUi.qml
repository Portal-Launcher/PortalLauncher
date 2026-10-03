pragma Singleton

import QtQuick

// What the settings page is showing right now. Rows read it to decide whether
// they are visible and what to mark, so the search field does not have to know
// every row.
QtObject {
    id: ui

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

    // A row asks to leave for an instance's own page.
    signal openInstance(string instanceId)
}
