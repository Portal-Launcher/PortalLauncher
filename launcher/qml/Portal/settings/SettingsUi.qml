pragma Singleton

import QtQuick
import Portal
import Portal.Backend
import "SettingsSections.js" as SettingsSections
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
    // The words that carry meaning: "where are my instances" looks for "instance". The
    // backend reads them the same way for the command palette, so both find the same rows.
    readonly property var words: Settings.searchWords ? Settings.searchWords(query) : query.toLowerCase().split(/\s+/).filter(word => word.length > 0)
    readonly property bool searching: words.length > 0
    // What each row is called and answers to, without its long description, read from the
    // pane files once. While some row answers a search by those alone, only such rows
    // show: "instances" then finds the instance folders, not every sentence that says it.
    property var strongHay: null
    readonly property bool strongOnly: {
        if (!searching)
            return false
        if (strongHay === null)
            Qt.callLater(readStrongHay)
        const list = strongHay ?? []
        return list.some(hay => SettingsText.matches(hay, words))
    }
    function readStrongHay() {
        if (strongHay !== null || Settings.searchRows === undefined)
            return
        const sections = SettingsSections.all().map(s => ({ key: s.key, title: s.title, url: String(Qt.resolvedUrl(s.source)) }))
        strongHay = Settings.searchRows(sections).map(r => (r.label + " " + r.keywords + " " + r.group).toLowerCase())
    }
    property bool changedOnly: false
    readonly property bool filtering: searching || changedOnly

    // Advanced settings: one switch for the whole launcher. Off, the rows marked
    // advanced are not on the page at all. A search or the Changed filter still
    // finds them, and such a row offers to switch this on and take you to it.
    readonly property bool advanced: Settings.advanced === true
    // The settings that are one plain value each, by key. Null where the backend has none.
    readonly property var more: Settings.more ?? null
    // True for a moment after the switch moved: rows glide in or out instead of jumping.
    property bool revealing: false
    property Timer revealDone: Timer {
        interval: Theme.normal + 80
        onTriggered: ui.revealing = false
    }

    function setAdvanced(on) {
        if (on === advanced)
            return
        revealing = !Theme.reduceMotion
        Settings.advanced = on
        revealDone.restart()
    }

    // A row found by a search while Advanced settings is off asks to be shown in its place.
    signal showRow(Item row)

    // The settings changed since Portal started that only count from its next start.
    readonly property var restartKeys: (more && more.restartKeys ? more.restartKeys : []).concat(Settings.restartNeeded ? ["uiScale"] : [])
    // Their names, for the notice that offers the restart.
    readonly property var restartNames: ({
        uiScale: qsTr("Interface size"),
        javaDir: qsTr("Java folder"),
        skinsDir: qsTr("Skins folder"),
        systemTitleBar: qsTr("Title bar"),
        systemLocale: qsTr("Dates and numbers")
    })
    // { key: sentence } for a value that cannot work as it stands.
    readonly property var problems: more && more.problems ? more.problems : ({})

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

    // A list of instances that set their own value asks to leave for one of them,
    // landing on the row for that setting in its Settings tab. The tab takes the
    // key when it shows that instance, and clears it.
    property string landInstance: ""
    property string landKey: ""

    function openInstanceRow(instanceId, key) {
        landInstance = instanceId
        landKey = key
        openInstance(instanceId)
    }
}
