import QtQuick
import Portal
import Portal.Backend

// Settings: a section list on the left, every section on one long page on the
// right. Changes apply as they are made. The search field filters rows across
// all sections.
FocusScope {
    id: page

    signal navigate(string page, var args)

    // Set from outside to jump somewhere: a section key, or text for the search field.
    property string section: ""
    property string query: ""

    // Scripted lab runs poke backend state through this. The launcher never sets it.
    property var labCommand: null

    readonly property int gutter: 28
    readonly property bool narrow: width < 940
    readonly property int railWidth: narrow ? 184 : 212
    readonly property int railGap: narrow ? 28 : 44
    readonly property real columnX: gutter + railWidth + railGap
    readonly property real columnWidth: Math.max(300, Math.min(760, width - columnX - gutter))
    readonly property int topPad: 30

    readonly property var sections: [
        { key: "general", title: qsTr("General"), icon: "sliders-horizontal", source: "SettingsPaneGeneral.qml" },
        { key: "appearance", title: qsTr("Appearance"), icon: "palette", source: "SettingsPaneAppearance.qml" },
        { key: "minecraft", title: qsTr("Minecraft"), icon: "pickaxe", source: "SettingsPaneMinecraft.qml" },
        { key: "performance", title: qsTr("Performance"), icon: "gauge", source: "SettingsPanePerformance.qml" },
        { key: "sync", title: qsTr("Sync"), icon: "refresh-cw", source: "SettingsPaneSync.qml" },
        { key: "accounts", title: qsTr("Accounts"), icon: "user-round", source: "SettingsPaneAccounts.qml" },
        { key: "storage", title: qsTr("Storage"), icon: "hard-drive", source: "SettingsPaneStorage.qml" },
        { key: "privacy", title: qsTr("Sharing and privacy"), icon: "shield", source: "SettingsPanePrivacy.qml" },
        { key: "shortcuts", title: qsTr("Shortcuts"), icon: "keyboard", source: "SettingsPaneShortcuts.qml" },
        { key: "about", title: qsTr("About"), icon: "info", source: "SettingsPaneAbout.qml" }
    ]

    property var panes: []
    property int current: 0
    property int pinned: -1
    property bool eager: false

    readonly property bool allLoaded: {
        if (panes.length < sections.length)
            return false
        for (const pane of panes) {
            if (!pane || pane.status !== Loader.Ready)
                return false
        }
        return true
    }
    readonly property int totalShown: panes.reduce((sum, pane) => sum + (pane && pane.item ? pane.item.shownCount : 0), 0)
    readonly property int totalChanged: panes.reduce((sum, pane) => sum + (pane && pane.item ? pane.item.changedCount : 0), 0)
    readonly property real lastPaneHeight: {
        for (let i = panes.length - 1; i >= 0; i--) {
            if (panes[i] && panes[i].visible)
                return panes[i].height
        }
        return 0
    }

    function focusSearch() {
        search.forceActiveFocus()
        search.selectAll()
    }

    function indexOfKey(key) {
        for (let i = 0; i < sections.length; i++) {
            if (sections[i].key === key)
                return i
        }
        return -1
    }

    function jumpTo(index, animated) {
        const pane = panes[index]
        if (!pane)
            return
        eager = true
        const limit = Math.max(0, scroller.contentHeight - scroller.height)
        const target = Math.max(0, Math.min(limit, pane.y))
        pinned = index
        current = index
        jump.stop()
        wheel.glide.stop()
        if (!animated || Theme.reduceMotion || Math.abs(target - scroller.contentY) < 2) {
            scroller.contentY = target
            pinned = -1
            return
        }
        jump.from = scroller.contentY
        jump.to = target
        jump.start()
    }

    function updateCurrent() {
        if (pinned >= 0)
            return
        const line = scroller.contentY + 96
        let found = -1
        for (let i = 0; i < panes.length; i++) {
            const pane = panes[i]
            if (!pane || !pane.visible)
                continue
            if (found < 0 || pane.y <= line)
                found = i
        }
        if (found >= 0)
            current = found
    }

    // Keeps the control that has keyboard focus on screen.
    function followFocus() {
        const item = Window.activeFocusItem
        if (!item || item.visualFocus !== true)
            return
        let target = item
        let inside = false
        for (let p = item; p; p = p.parent) {
            if (p.isSettingRow)
                target = p
            if (p === stack) {
                inside = true
                break
            }
        }
        if (!inside)
            return
        const top = target.mapToItem(stack, 0, 0).y + stack.y
        const bottom = top + target.height
        const limit = Math.max(0, scroller.contentHeight - scroller.height)
        let to = scroller.contentY
        if (top < scroller.contentY + 20)
            to = top - 40
        else if (bottom > scroller.contentY + scroller.height - 20)
            to = bottom - scroller.height + 40
        to = Math.max(0, Math.min(limit, to))
        if (Math.abs(to - scroller.contentY) < 1)
            return
        jump.stop()
        wheel.glide.stop()
        if (Theme.reduceMotion) {
            scroller.contentY = to
            return
        }
        jump.from = scroller.contentY
        jump.to = to
        jump.start()
    }

    onSectionChanged: {
        const index = indexOfKey(section)
        if (index >= 0)
            Qt.callLater(() => jumpTo(index, false))
    }
    onQueryChanged: search.text = query
    onLabCommandChanged: {
        const c = labCommand
        if (!c)
            return
        const targets = { settings: Settings, sync: SettingsSync, storage: Storage, runtime: Runtime, accounts: Accounts, ui: SettingsUi }
        const target = targets[c.target]
        if (c.call)
            target[c.call].apply(target, c.args || [])
        else
            target[c.name] = c.value
    }

    Component.onDestruction: {
        SettingsUi.query = ""
        SettingsUi.changedOnly = false
    }

    // Ctrl+F belongs to this page while it is open; elsewhere it goes to the library.
    Keys.onShortcutOverride: event => {
        event.accepted = (event.key === Qt.Key_F && (event.modifiers & Qt.ControlModifier))
            || (event.matches(StandardKey.Undo) && SettingsUi.undoAction !== null)
    }
    Keys.onPressed: event => {
        if (event.key === Qt.Key_F && (event.modifiers & Qt.ControlModifier)) {
            focusSearch()
            event.accepted = true
        } else if (event.matches(StandardKey.Undo) && SettingsUi.undoAction !== null) {
            SettingsUi.takeUndo()
            event.accepted = true
        } else if (event.text.length === 1 && event.text.trim().length === 1 && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) {
            // Typing anywhere on the page starts a search.
            search.forceActiveFocus()
            search.insert(search.length, event.text)
            event.accepted = true
        }
    }

    Connections {
        target: page.Window.window
        function onActiveFocusItemChanged() {
            Qt.callLater(page.followFocus)
        }
    }

    Connections {
        target: SettingsUi
        function onOpenInstance(instanceId) {
            page.navigate("instance", { id: instanceId })
        }
    }

    // Left: title, search, sections
    Label {
        id: title
        x: page.gutter
        y: 26
        text: qsTr("Settings")
        role: "display"
    }

    SearchField {
        id: search
        objectName: "settingsSearch"
        x: page.gutter
        y: 86
        width: page.railWidth
        placeholderText: qsTr("Search settings")
        hint: "Ctrl F"
        onTextChanged: {
            page.eager = true
            SettingsUi.query = text
            jump.stop()
            scroller.contentY = 0
            page.updateCurrent()
        }
        Keys.onDownPressed: rail.forceActiveFocus()
    }

    SettingsRail {
        id: rail
        x: page.gutter
        y: 136
        width: page.railWidth
        sections: page.sections
        panes: page.panes
        current: page.current
        onPicked: index => page.jumpTo(index, true)
    }

    Chip {
        id: changedChip
        objectName: "settingsChangedChip"
        visible: page.totalChanged > 0 || SettingsUi.changedOnly
        x: page.gutter + 8
        y: rail.y + rail.height + 14
        text: qsTr("Changed")
        iconName: "rotate-ccw"
        count: page.totalChanged
        checked: SettingsUi.changedOnly
        onClicked: {
            page.eager = true
            SettingsUi.changedOnly = !SettingsUi.changedOnly
            checked = Qt.binding(() => SettingsUi.changedOnly)
            scroller.contentY = 0
            page.updateCurrent()
        }

        Tip {
            text: qsTr("Show only settings that differ from their defaults")
            shown: changedChip.hovered
        }
    }

    // Right: every section, one after another
    Flickable {
        id: scroller
        objectName: "settingsScroll"
        x: page.columnX - 16
        width: page.width - x
        height: page.height
        clip: true
        contentWidth: width
        contentHeight: stack.y + stack.height + (SettingsUi.filtering ? 48 : Math.max(48, height - page.lastPaneHeight - page.topPad))
        boundsBehavior: Flickable.StopAtBounds
        onContentYChanged: page.updateCurrent()
        onContentHeightChanged: page.updateCurrent()

        SmoothWheel {
            id: wheel
            flickable: scroller
            onGlidingChanged: {
                if (gliding) {
                    jump.stop()
                    page.pinned = -1
                }
            }
        }

        ScrollBar.vertical: ScrollBar {}

        NumberAnimation {
            id: jump
            target: scroller
            property: "contentY"
            duration: Theme.slow * 1.5
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Theme.emphasized
            onStopped: {
                page.pinned = -1
                page.updateCurrent()
            }
        }

        Column {
            id: stack
            x: 16
            y: page.topPad
            width: page.columnWidth
            spacing: 44

            // What the filter found, in place of a page header.
            Item {
                visible: SettingsUi.filtering && page.totalShown > 0
                width: parent.width
                height: 22

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - clearFilter.width - 12
                    text: {
                        if (SettingsUi.searching)
                            return page.totalShown === 1 ? qsTr("1 setting matches \"%1\"").arg(SettingsUi.query.trim())
                                                         : qsTr("%1 settings match \"%2\"").arg(page.totalShown).arg(SettingsUi.query.trim())
                        return page.totalShown === 1 ? qsTr("1 setting differs from its default") : qsTr("%1 settings differ from their defaults").arg(page.totalShown)
                    }
                    color: Theme.textMuted
                }
                Button {
                    id: clearFilter
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    variant: "ghost"
                    size: "sm"
                    iconName: "x"
                    text: qsTr("Show everything")
                    onClicked: {
                        search.clear()
                        SettingsUi.changedOnly = false
                    }
                }
            }

            Repeater {
                id: paneRepeater
                model: page.sections

                onItemAdded: (index, item) => {
                    const next = page.panes.slice()
                    next[index] = item
                    page.panes = next
                }

                Loader {
                    required property var modelData
                    required property int index

                    width: stack.width
                    // The first screenful loads with the page; the rest follows without holding it up.
                    asynchronous: index > 1 && !page.eager
                    source: modelData.source
                    visible: status === Loader.Ready && item.wanted
                    onYChanged: page.updateCurrent()
                }
            }
        }
    }

    EmptyState {
        x: scroller.x + 16
        width: page.columnWidth
        height: page.height
        visible: SettingsUi.filtering && page.allLoaded && page.totalShown === 0
        iconName: SettingsUi.searching ? "search-x" : "rotate-ccw"
        title: SettingsUi.searching ? qsTr("No setting matches \"%1\"").arg(SettingsUi.query.trim()) : qsTr("Everything is at its default")
        detail: SettingsUi.searching ? qsTr("Try another word, such as memory, theme or keybinds. Rare expert options live in the classic settings window.")
                                     : qsTr("When you change a setting it shows up here, with a way to put it back.")

        Button {
            iconName: "x"
            text: SettingsUi.searching ? qsTr("Clear search") : qsTr("Show everything")
            onClicked: {
                search.clear()
                SettingsUi.changedOnly = false
            }
        }
        Button {
            visible: SettingsUi.searching
            trailingIconName: "arrow-up-right"
            text: qsTr("Open classic settings")
            onClicked: App.openLegacy("settings", "")
        }
    }

    SettingsUndoBar {
        x: scroller.x + 16 + Math.round((page.columnWidth - width) / 2)
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 22
        z: 5
    }
}
