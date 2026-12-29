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

    // What is in the search field, as it is typed.
    property string query: ""
    // The same once typing has paused. The page filters and orders by this one, so the
    // results settle once instead of reshuffling under every letter. Emptying the field
    // counts at once: the page goes straight back to how it was.
    property string settledQuery: ""
    onQueryChanged: {
        if (query.trim().length === 0) {
            settle.stop()
            settledQuery = ""
        } else if (settledQuery.length === 0) {
            // The first letter is answered at once; the ones after it wait for a pause.
            settle.stop()
            settledQuery = query
        } else {
            settle.restart()
        }
    }
    property Timer settle: Timer {
        interval: 160
        onTriggered: ui.settledQuery = ui.query
    }
    // Settle now, for Enter: the top result has to be the one for everything typed.
    function settleNow() {
        if (settle.running) {
            settle.stop()
            settledQuery = query
        }
    }

    // The words that carry meaning, for marking them in the rows.
    readonly property var words: Settings.searchWords ? Settings.searchWords(settledQuery) : settledQuery.toLowerCase().split(/\s+/).filter(word => word.length > 0)
    readonly property bool searching: words.length > 0
    // The words worth marking in the rows: one or two letters would light up half of every
    // sentence, and marked text is laid out again as rich text, row by row.
    readonly property var markWords: words.filter(word => word.length >= 3)
    readonly property bool marking: markWords.length > 0

    // Every row of every section, ranked from their files (Settings.searchRank): the best
    // score in each section, the best of all, and the nearest thing when nothing answers.
    readonly property var searchSections: SettingsSections.all().map(s => ({ key: s.key, title: s.title, url: String(Qt.resolvedUrl(s.source)) }))
    readonly property var rank: searching && Settings.searchRank !== undefined ? Settings.searchRank(searchSections, settledQuery) : ({ sections: {}, best: 0 })
    readonly property real bestScore: rank.best ?? 0
    readonly property string bestSection: rank.top ? rank.top.sectionKey : ""
    // Rows that answer far worse than the best are left out once something answers by a
    // name or a question: "instances" lists the instance folders and the rows named for
    // instances, not every sentence that happens to say the word.
    readonly property real floor: bestScore >= 100 ? bestScore * 0.22 : 0
    // Goes up each time the results settle, for whatever puts rows in order.
    property int rankSerial: 0
    onRankChanged: rankSerial++
    function scoreOf(answers, label, keywords, group, description) {
        if (!searching)
            return 0
        if (Settings.searchScore === undefined)
            return SettingsText.matches(label + " " + keywords + " " + group + " " + description, words) ? 1 : 0
        return Settings.searchScore(answers, label, keywords, group, description, settledQuery)
    }

    // `items` best first by `key`, the ones that tie in the order they came.
    function ranked(items, key) {
        return items.map((item, i) => ({ item: item, i: i, k: key(item) }))
            .sort((a, b) => b.k - a.k || a.i - b.i)
            .map(e => e.item)
    }
    // Puts siblings in the order `wanted`, moving only when it is not already so, so a
    // positioner lays them out again once and an order that already holds costs nothing.
    function restack(current, wanted) {
        let same = current.length === wanted.length
        for (let i = 0; same && i < wanted.length; i++)
            same = current[i] === wanted[i]
        if (same)
            return
        for (let i = wanted.length - 2; i >= 0; i--)
            Settings.placeBefore(wanted[i], wanted[i + 1])
    }

    // The keyboard walks the results in the order they are shown; the page answers these.
    signal stepResult(Item from, int step)
    signal leaveResults()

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
    // Something began further down that the reader waits for: bring its row into view, if it is not already.
    signal followRow(Item row)
    // One pane sends the reader to another: "accounts", "privacy", "portal"...
    signal openSection(string key)

    // The settings changed since Portal started that only count from its next start.
    readonly property var restartKeys: (more && more.restartKeys ? more.restartKeys : []).concat(Settings.restartNeeded ? ["uiScale"] : [])
    // Their names, for the notice that offers the restart.
    readonly property var restartNames: ({
        uiScale: qsTr("Interface size"),
        javaDir: qsTr("Java folder"),
        skinsDir: qsTr("Skins folder"),
        systemTitleBar: qsTr("Title bar"),
        uiStyle: qsTr("UI style"),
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
        App.toastAction("success", (Qt.platform.os === "windows" ? qsTr("%1 moved to the recycle bin") : qsTr("%1 moved to the trash")).arg(name), qsTr("Portal now uses %1 less.").arg(SettingsText.bytes(bytes)), qsTr("Undo"), "storage.undoMove:" + id)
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
