import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "InstanceWords.js" as InstanceWords
import "../settings/SettingsText.js" as SettingsText

// Settings for this instance. Every control applies as you change it.
//
// The launcher's settings are defaults: a row here follows them until it is
// changed, and says which of the two it is. Rows only a guide or a pack author
// asks for are advanced: they sit in the group they belong to and are there
// only while Advanced settings is on, the same switch as on the Settings page.
// The groups, rows and head are the Settings page's own, so the two read as
// one system: the facts this instance starts with, then the rows.
Item {
    id: tab

    property var host: null
    readonly property var inst: host.instance
    readonly property var prefs: host.detail.settings
    readonly property var parts: prefs.components
    readonly property real scrollY: flick.contentY - flick.originY + flick.topMargin
    readonly property real column: Math.min(host.usable, 980)
    readonly property bool busy: inst !== null && (inst.running || inst.launching)

    // Rows find the tab by this, and through it the settings and the undo.
    readonly property bool isInstanceSettingsTab: true

    function offerUndo(message, undo) {
        host.offerUndo(message, undo)
    }

    // Minecraft's own settings file, read while this tab is on screen.
    readonly property var options: host.detail.options
    Binding {
        target: tab.options
        property: "active"
        value: tab.visible
    }

    // The rows this instance keeps for itself, in the words of the head. One row can stand for several settings.
    readonly property int ownCount: {
        let n = 0
        for (const child of groups.children)
            n += (child.isSettingsGroup === true ? child : child.item)?.ownCount ?? 0
        return n
    }

    // A row the Settings page sent us to: scroll it into view and wash it in the accent.
    function landOn(key) {
        const row = findRow(groups, key)
        if (!row)
            return
        if (row.advanced && !SettingsUi.advanced)
            SettingsUi.setAdvanced(true)
        landing.row = row
        landing.restart()
    }

    // The tab may have just been made: its column lays itself out, and the banner
    // settles, a moment after. The scroll waits for both.
    Timer {
        id: landing
        property Item row: null
        interval: Theme.page + 120
        onTriggered: {
            const row = landing.row
            landing.row = null
            if (!row)
                return
            const y = row.mapToItem(groups, 0, 0).y
            flick.contentY = Math.max(flick.originY - flick.topMargin,
                                      Math.min(flick.originY + flick.contentHeight - flick.height + flick.bottomMargin,
                                               flick.originY - flick.topMargin + y - Math.round(flick.height * 0.25)))
            row.flash()
            const control = row.nextItemInFocusChain(true)
            if (control && row.contains(row.mapFromItem(control, 0, 0)))
                control.forceActiveFocus(Qt.OtherFocusReason)
        }
    }

    function findRow(root, key) {
        if (root.isInstanceSettingRow === true && root.present && (root.keys.indexOf(key) >= 0 || root.landsFor.indexOf(key) >= 0))
            return root
        const kids = root.children || []
        for (let i = 0; i < kids.length; i++) {
            const hit = findRow(kids[i], key)
            if (hit)
                return hit
        }
        return null
    }

    function takeLanding() {
        if (!visible || !inst || SettingsUi.landInstance !== inst.instanceId || SettingsUi.landKey.length === 0)
            return
        const key = SettingsUi.landKey
        SettingsUi.landKey = ""
        SettingsUi.landInstance = ""
        landOn(key)
    }

    Component.onCompleted: Qt.callLater(takeLanding)
    onVisibleChanged: Qt.callLater(takeLanding)
    onInstChanged: {
        nameField.keep()
        Qt.callLater(takeLanding)
    }

    Connections {
        target: SettingsUi
        function onLandKeyChanged() {
            Qt.callLater(tab.takeLanding)
        }
    }

    // Keeps the control the keyboard is on clear of the banner and the bottom edge.
    function followFocus() {
        const item = Window.activeFocusItem
        if (!item || item.visualFocus !== true || !visible)
            return
        let target = item
        let inside = false
        for (let p = item; p; p = p.parent) {
            if (p.isInstanceSettingRow === true && target === item && p.height < flick.height * 0.6)
                target = p
            if (p === groups) {
                inside = true
                break
            }
        }
        if (!inside)
            return
        const top = target.mapToItem(flick.contentItem, 0, 0).y
        const bottom = top + target.height
        const viewTop = flick.contentY + tab.host.fullInset + 12
        const viewBottom = flick.contentY + flick.height - 16
        let to = flick.contentY
        if (top < viewTop)
            to = top - tab.host.fullInset - 24
        else if (bottom > viewBottom)
            to = bottom - flick.height + 32
        flick.contentY = Math.max(flick.originY - flick.topMargin, Math.min(flick.originY + flick.contentHeight - flick.height + flick.bottomMargin, to))
    }

    Connections {
        target: tab.Window.window
        function onActiveFocusItemChanged() {
            Qt.callLater(tab.followFocus)
        }
    }

    function lab(c) {
        if (c.what === "end")
            flick.contentY = flick.originY + flick.contentHeight - flick.height + flick.bottomMargin
        else if (c.what === "at")
            flick.contentY = flick.originY - flick.topMargin + c.y
        else if (c.what === "advanced")
            SettingsUi.setAdvanced(c.on !== false)
        else if (c.what === "env")
            prefs.setEnvironment(c.name, c.value)
        else if (c.what === "jvmArgs")
            prefs.jvmArgs = c.value
        else if (c.what === "set")
            prefs.set(c.key, c.value)
        else if (c.what === "reset")
            prefs.resetOwn(c.keys)
        else if (c.what === "show")
            showObject(c.object)
        else if (c.what === "pickVersion")
            versionDialog.show(parts.all.find(p => p.uid === c.uid))
        else if (c.what === "addEmpty")
            emptyDialog.open()
    }

    // Scrolls so that a named thing on the tab is in view, for scripted runs.
    function showObject(name) {
        const item = find(groups, name)
        if (!item)
            return
        const y = item.mapToItem(groups, 0, 0).y
        flick.contentY = flick.originY - flick.topMargin + Math.max(0, y - 80)
    }

    function find(root, name) {
        if (root.objectName === name)
            return root
        const kids = root.children || []
        for (let i = 0; i < kids.length; i++) {
            const hit = find(kids[i], name)
            if (hit)
                return hit
        }
        return null
    }

    // What a scripted run asks the tab about itself.
    function probe() {
        return {
            advanced: SettingsUi.advanced,
            own: Object.keys(prefs.own).filter(k => prefs.own[k] === true),
            ownCount: ownCount,
            memoryMb: prefs.memoryMb,
            memoryDefaultMb: prefs.memoryDefaultMb,
            consoleMode: prefs.consoleMode,
            joinKind: prefs.joinKind,
            components: SettingsUi.advanced ? parts.all.map(p => p.uid + "@" + p.version + (p.custom ? "*" : "")) : [],
            contentHeight: Math.round(flick.contentHeight),
            contentY: Math.round(flick.contentY)
        }
    }

    function megabytes(mb) {
        return mb >= 1024 ? gigabytes(mb) : qsTr("%1 MB").arg(mb)
    }

    function focusName() {
        flick.contentY = flick.originY - flick.topMargin
        nameField.forceActiveFocus()
        nameField.selectAll()
    }

    // Settings sync is one thing for the whole launcher; this page only says whether
    // this instance is in it, and shows what it shares.
    readonly property bool syncMember: host.detail.has("sync") && SettingsSync.enabled && inst !== null && SettingsSync.isMember(inst.instanceId)

    function setSyncMember(on) {
        if (!on)
            SettingsSync.leaveOut(inst.instanceId)
        else if (SettingsSync.scope !== "all")
            SettingsSync.setMember(inst.instanceId, true)
    }

    function gigabytes(mb) {
        const g = mb / 1024
        return qsTr("%1 GB").arg(SettingsText.number(g, g === Math.round(g) ? 0 : 1))
    }

    readonly property var consoleWords: ({ never: qsTr("never"), crash: qsTr("if the game crashes"), always: qsTr("always") })

    component Group: Column {
        id: group

        property string title
        property string note: ""
        default property alias rows: inner.data
        readonly property bool isSettingsGroup: true

        readonly property int shownCount: {
            let n = 0
            for (const child of inner.children) {
                if (child.isInstanceSettingRow && child.shown)
                    n++
            }
            return n
        }
        readonly property int ownCount: {
            let n = 0
            for (const child of inner.children) {
                if (child.isInstanceSettingRow && child.present && child.own)
                    n++
            }
            return n
        }
        // Stays until the last row has finished leaving, so a group of advanced rows closes with them.
        readonly property bool live: {
            for (const child of inner.children) {
                if (child.isInstanceSettingRow && child.reveal > 0)
                    return true
            }
            return false
        }

        width: parent ? parent.width : 0
        spacing: 10
        visible: live
        opacity: shownCount > 0 ? 1 : 0

        Behavior on opacity {
            enabled: SettingsUi.revealing
            NumberAnimation { duration: Theme.normal }
        }

        // The same head and ground as a group on the Settings page.
        SettingsGroupHead {
            title: group.title
            caption: group.note
        }
        Rectangle {
            width: parent.width
            height: inner.height
            radius: Theme.radius
            color: Theme.surface

            Column {
                id: inner
                width: parent.width

                readonly property Item firstShown: {
                    for (const child of children) {
                        if (child.isInstanceSettingRow && child.shown)
                            return child
                    }
                    return null
                }
            }
        }
    }

    // The page scrolls under the banner, and a banner whose cover does not span it lets
    // whatever is underneath show. Nothing of this tab is drawn above the tab strip.
    Item {
        id: view
        y: tab.host.inset
        width: parent.width
        height: Math.max(0, parent.height - y)
        clip: true

    Flickable {
        id: flick
        objectName: "settingsScroll"
        y: -view.y
        width: tab.width
        height: tab.height
        topMargin: tab.host.fullInset + 18
        bottomMargin: 36
        contentWidth: width
        contentHeight: groups.height
        boundsBehavior: Flickable.StopAtBounds

        // A flickable does not start at its top margin by itself.
        property real lastTop: topMargin
        onTopMarginChanged: {
            contentY -= topMargin - lastTop
            lastTop = topMargin
        }
        Component.onCompleted: contentY = originY - topMargin

        SmoothWheel {
            flickable: flick
        }
        ScrollBar.vertical: ScrollBar {
            topPadding: tab.host.inset + 3
        }

        Column {
            id: groups
            x: tab.host.gutter
            width: tab.column
            spacing: 28

            // What this instance starts with, the same band that heads each Settings pane.
            SettingsFacts {
                objectName: "instanceFacts"

                SettingsFact {
                    label: qsTr("Memory")
                    value: tab.gigabytes(tab.prefs.memoryMb)
                    detail: tab.prefs.own.memoryMb === true ? qsTr("Set for this instance. Settings has %1.").arg(tab.gigabytes(tab.prefs.memoryDefaultMb))
                                                            : qsTr("From Settings")
                    valueColor: tab.prefs.own.memoryMb === true ? Theme.accentText : Theme.text
                    meter: Rectangle {
                        visible: tab.prefs.systemMemoryMb > 0
                        width: parent ? parent.width : 0
                        height: 3
                        radius: 1.5
                        color: Theme.hover

                        Rectangle {
                            width: Math.min(1, tab.prefs.memoryMb / Math.max(1, tab.prefs.systemMemoryMb)) * parent.width
                            height: parent.height
                            radius: parent.radius
                            color: Theme.accent
                        }
                    }
                }
                SettingsFact {
                    readonly property string path: tab.prefs.javaPath
                    label: qsTr("Java")
                    display: false
                    readonly property string inherited: tab.prefs.javaDefaultText
                    value: tab.prefs.own.java === true ? SettingsText.javaName(path)
                         : /[\\/]|\.exe$/i.test(inherited) ? SettingsText.javaName(inherited)
                         : inherited.indexOf(" ") > 0 ? inherited.charAt(0).toUpperCase() + inherited.slice(1) : inherited
                    detail: tab.prefs.own.java === true ? qsTr("Picked for this instance") : qsTr("From Settings")
                    valueColor: tab.prefs.own.java === true ? Theme.accentText : Theme.text
                }
                SettingsFact {
                    label: qsTr("Own values")
                    value: String(tab.ownCount)
                    detail: tab.ownCount === 0 ? qsTr("Every row follows Settings")
                          : tab.ownCount === 1 ? qsTr("One row is set here; the rest follow Settings")
                          : qsTr("Set here; the rest follow Settings")
                    valueColor: tab.ownCount > 0 ? Theme.accentText : Theme.text
                }
            }

            // The version file cannot be read: the rows still save, but the game will not start
            // until the launcher knows which game this is. The one way out is to pick it again.
            SettingsNote {
                objectName: "unreadableNote"
                visible: tab.inst !== null && !tab.inst.versionKnown
                tone: "danger"
                text: qsTr("mmc-pack.json cannot be read, so the launcher does not know which game this instance runs. These settings are kept and apply once a version is chosen.")
                actionText: qsTr("Choose a version")
                actionIcon: "git-branch"
                onTriggered: tab.host.changeGame()
            }

            // How to read the page, and the one switch that brings the advanced rows.
            Item {
                width: parent.width
                height: Math.max(advancedSwitch.height, lead.height)

                Button {
                    id: restartGame
                    objectName: "settingsRestart"
                    visible: tab.inst !== null && tab.inst.running
                    enabled: visible && !tab.inst.closing
                    anchors.right: advancedSwitch.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    iconName: "rotate-ccw"
                    text: qsTr("Restart the game")
                    onClicked: Library.restart(tab.inst)
                }
                Label {
                    id: lead
                    x: 2
                    width: parent.width - advancedSwitch.width - 22 - (restartGame.visible ? restartGame.width + 12 : 0)
                    anchors.verticalCenter: parent.verticalCenter
                    text: tab.busy ? qsTr("The game is open. Changes here take effect the next time you launch.")
                                   : qsTr("Changes here only apply to this instance. The arrow beside a setting goes back to the one in Settings.")
                    color: tab.busy ? Theme.warning : Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.3
                }
                SettingsAdvancedSwitch {
                    id: advancedSwitch
                    objectName: "instanceAdvancedSwitch"
                    anchors.right: parent.right
                    width: 236
                    explain: false
                }
            }

            Group {
                title: qsTr("This instance")

                InstanceSettingRow {
                    title: qsTr("Name")

                    TextField {
                        id: nameField
                        objectName: "settingsName"
                        width: Math.min(320, tab.column * 0.5)
                        text: tab.inst ? tab.inst.name : ""
                        // A long name is read from its start, not from where the caret was left at its end.
                        onTextChanged: if (!activeFocus) cursorPosition = 0
                        onActiveFocusChanged: if (!activeFocus) cursorPosition = 0
                        invalid: text.trim().length === 0
                        // Kept once the field is left, its page is, or Portal closes, and when another instance takes the
                        // page. Left empty, the old name comes back.
                        property var typedFor: null
                        property string typed: ""
                        function store() {
                            if (typedFor && typed.trim().length > 0)
                                typedFor.name = typed
                            typedFor = null
                        }
                        function keep() {
                            store()
                            text = Qt.binding(() => tab.inst ? tab.inst.name : "")
                        }
                        onTextEdited: {
                            typedFor = tab.inst
                            typed = text
                        }
                        onEditingFinished: keep()
                        onVisibleChanged: if (!visible && typedFor !== null) keep()
                        Component.onDestruction: store()
                        Accessible.name: qsTr("Name")

                        Connections {
                            target: nameField.Window.window
                            function onClosing() { nameField.store() }
                        }
                    }
                }
                InstanceSettingRow {
                    title: qsTr("Group")
                    detail: qsTr("Its group in your library.")

                    Select {
                        id: groupSelect
                        readonly property var names: [""].concat(Library.groups.filter(g => g.name.length > 0).map(g => g.name))
                        width: 220
                        model: names.map(n => n.length > 0 ? n : qsTr("No group"))
                        // A new list puts a Select on its first row, so each one here asks again after one.
                        currentIndex: {
                            const m = model
                            return Math.max(0, names.indexOf(tab.inst ? tab.inst.group : ""))
                        }
                        onActivated: index => Library.setGroup(tab.inst, names[index])
                        Accessible.name: qsTr("Group")
                    }
                }
                InstanceSettingRow {
                    title: qsTr("Icon and cover")
                    detail: qsTr("Any screenshot can be the cover: open it and choose Use as cover.")

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 40
                        height: 40
                        radius: 9
                        color: Theme.sunken

                        Image {
                            anchors.fill: parent
                            anchors.margins: 5
                            source: tab.inst ? tab.inst.icon : ""
                            sourceSize: Qt.size(64, 64)
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                        }
                    }
                    InstanceArt {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 71
                        height: 40
                        radius: 7
                        instance: tab.inst
                        decodeSize: Qt.size(384, 216)
                    }
                    Button {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Change")
                        onClicked: tab.host.personalize()
                    }
                }
            }

            Group {
                title: qsTr("Minecraft and loader")

                InstanceSettingRow {
                    title: tab.inst ? qsTr("Minecraft %1").arg(tab.inst.mcVersion) : qsTr("Minecraft")
                    detail: {
                        if (!tab.inst)
                            return ""
                        const loader = tab.inst.loader.length > 0 && tab.inst.loader !== "Vanilla"
                            ? qsTr("With %1.").arg(tab.inst.loader + (tab.host.detail.loaderVersion.length > 0 ? " " + tab.host.detail.loaderVersion : ""))
                            : qsTr("No mod loader.")
                        return loader + " " + qsTr("Before either changes, you see which mods have a version for it and what happens to your worlds.")
                    }

                    Button {
                        objectName: "changeGame"
                        text: qsTr("Change")
                        enabled: !tab.busy
                        busy: tab.host.detail.game.busy
                        tip: tab.busy ? qsTr("Close the game first") : ""
                        onClicked: tab.host.changeGame("")
                    }
                }
                InstanceSettingRow {
                    objectName: "waitingRow"
                    present: waiting.list.length > 0
                    title: qsTr("%Ln mods wait for a version for Minecraft %1", "", waiting.list.length).arg(tab.inst ? tab.inst.mcVersion : "")
                    detail: qsTr("They were switched off when the version changed: %1").arg(waiting.list.slice(0, 5).map(m => m.title).join(", ")) + (waiting.list.length > 5 ? qsTr(" and %1 more").arg(waiting.list.length - 5) : "")

                    Button {
                        objectName: "waitingLook"
                        text: qsTr("Look again")
                        enabled: !tab.busy
                        busy: waiting.lookingAgain || waiting.job.state === "working"
                        tip: tab.busy ? qsTr("Close the game first") : ""
                        onClicked: waiting.lookAgain()
                    }
                    InstanceMove {
                        id: waiting
                        readonly property var list: note.waiting || []
                        instance: tab.inst
                    }
                }
                InstanceSettingRow {
                    id: newestRow
                    key: "stayOnNewest"
                    kind: "toggle"
                    title: qsTr("Always update to the newest Minecraft")
                    detail: qsTr("Before each launch, Portal moves this instance to the newest Minecraft version. Mods aren't updated, so this is best for instances without mods.")
                }
                InstanceSettingRow {
                    key: "newestKind"
                    kind: "choice"
                    title: qsTr("Which versions count as newest")
                    detail: value === "any" ? qsTr("Snapshots and pre-releases count too.") : qsTr("Only finished releases.")
                    dimmed: newestRow.value !== true
                    options: [
                        { value: "release", label: qsTr("Releases") },
                        { value: "any", label: qsTr("Snapshots too") }
                    ]
                }
                InstanceSettingRow {
                    id: partsRow
                    objectName: "componentsRow"
                    advanced: true
                    stacked: true
                    present: tab.prefs.has("components")
                    title: qsTr("Components")
                    detail: qsTr("The parts of this instance, in the order they load. Changing a version here skips the checks that Change above makes.")

                    Column {
                        width: partsRow.slotWidth
                        spacing: 4

                        Repeater {
                            // Read only while the row is there: asking for the list opens the instance's components.
                            model: partsRow.shown ? tab.parts.all : []

                            Rectangle {
                                id: part

                                required property var modelData
                                required property int index

                                width: parent.width
                                height: 40
                                radius: Theme.radius
                                color: Theme.sunken
                                opacity: modelData.enabled ? 1 : 0.6

                                Column {
                                    x: 12
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 24 - partActions.width - 8
                                    spacing: 1

                                    Row {
                                        spacing: 8

                                        Label {
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: part.modelData.name
                                            role: "strong"
                                        }
                                        Label {
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: part.modelData.version
                                            role: "small"
                                            tabular: true
                                            color: Theme.textMuted
                                        }
                                        Label {
                                            visible: part.modelData.custom
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: qsTr("Customized")
                                            role: "small"
                                            color: Theme.accentText
                                        }
                                        Label {
                                            visible: !part.modelData.enabled
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: qsTr("Off")
                                            role: "small"
                                            color: Theme.textDim
                                        }
                                        Label {
                                            visible: !part.modelData.loaded
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: qsTr("Details not fetched yet")
                                            role: "small"
                                            color: Theme.textDim
                                        }
                                        Label {
                                            visible: part.modelData.problem.length > 0
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: part.modelData.problem
                                            role: "small"
                                            color: Theme.warning
                                        }
                                    }
                                }

                                Row {
                                    id: partActions
                                    anchors.right: parent.right
                                    anchors.rightMargin: 6
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 2

                                    Button {
                                        objectName: "partVersion-" + part.index
                                        visible: part.modelData.canChangeVersion
                                        size: "sm"
                                        variant: "ghost"
                                        text: qsTr("Change version")
                                        enabled: !tab.busy
                                        onClicked: versionDialog.show(part.modelData)
                                    }
                                    IconButton {
                                        id: partMore
                                        objectName: "partMore-" + part.index
                                        extent: 28
                                        iconSize: 15
                                        iconName: "ellipsis"
                                        tip: qsTr("More for %1").arg(part.modelData.name)
                                        onClicked: partMenu.popup(partMore, 0, partMore.height + 4)

                                        Menu {
                                            id: partMenu

                                            MenuItem {
                                                text: qsTr("Move up")
                                                iconName: "arrow-up"
                                                enabled: part.modelData.canMove && part.index > 0 && !tab.busy
                                                onTriggered: tab.parts.move(part.modelData.uid, true)
                                            }
                                            MenuItem {
                                                text: qsTr("Move down")
                                                iconName: "arrow-down"
                                                enabled: part.modelData.canMove && part.index < tab.parts.all.length - 1 && !tab.busy
                                                onTriggered: tab.parts.move(part.modelData.uid, false)
                                            }
                                            MenuItem {
                                                text: part.modelData.enabled ? qsTr("Turn off") : qsTr("Turn on")
                                                iconName: part.modelData.enabled ? "eye-off" : "eye"
                                                enabled: part.modelData.canDisable && !tab.busy
                                                onTriggered: tab.parts.setEnabled(part.modelData.uid, !part.modelData.enabled)
                                            }
                                            MenuSeparator {}
                                            MenuItem {
                                                objectName: "partCustomize-" + part.index
                                                text: qsTr("Customize")
                                                iconName: "braces"
                                                enabled: part.modelData.canCustomize && !tab.busy
                                                onTriggered: tab.parts.customize(part.modelData.uid)
                                            }
                                            MenuItem {
                                                text: qsTr("Edit its file")
                                                iconName: "pencil"
                                                enabled: part.modelData.custom
                                                onTriggered: tab.parts.edit(part.modelData.uid)
                                            }
                                            MenuItem {
                                                objectName: "partRevert-" + part.index
                                                text: qsTr("Revert to the original")
                                                iconName: "undo-2"
                                                enabled: part.modelData.canRevert && !tab.busy
                                                onTriggered: {
                                                    const one = part.modelData
                                                    tab.host.confirm(qsTr("Revert \"%1\"?").arg(one.name), qsTr("Your changes to its file are deleted and replaced with the original. This can't be undone."),
                                                                     qsTr("Revert"), () => tab.parts.revert(one.uid))
                                                }
                                            }
                                            MenuSeparator {}
                                            MenuItem {
                                                text: qsTr("Remove")
                                                iconName: "trash-2"
                                                destructive: true
                                                enabled: part.modelData.canRemove && !tab.busy
                                                onTriggered: {
                                                    const one = part.modelData
                                                    if (one.custom)
                                                        tab.host.confirm(qsTr("Remove \"%1\"?").arg(one.name), qsTr("It is a customized component: its file is deleted with it and cannot be brought back."),
                                                                         qsTr("Remove"), () => tab.parts.remove(one.uid))
                                                    else
                                                        tab.parts.remove(one.uid)
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        Label {
                            visible: partsRow.shown && tab.parts.all.length === 0
                            width: parent.width
                            text: qsTr("This instance has no component list the launcher can read.")
                            role: "small"
                            color: Theme.textDim
                        }

                        Item {
                            width: parent.width
                            height: 36

                            Button {
                                id: addPart
                                objectName: "addComponent"
                                y: 4
                                iconName: "plus"
                                trailingIconName: "chevron-down"
                                text: qsTr("Add")
                                enabled: !tab.busy
                                tip: tab.busy ? qsTr("Close the game first") : ""
                                onClicked: addMenu.popup(addPart, 0, addPart.height + 4)

                                Menu {
                                    id: addMenu

                                    MenuItem {
                                        text: qsTr("A Java agent")
                                        iconName: "plug"
                                        onTriggered: tab.parts.add("agent")
                                    }
                                    MenuItem {
                                        text: qsTr("A jar mod")
                                        iconName: "package"
                                        onTriggered: tab.parts.add("jarMod")
                                    }
                                    MenuItem {
                                        text: qsTr("A replacement for minecraft.jar")
                                        iconName: "box"
                                        onTriggered: tab.parts.add("customJar")
                                    }
                                    MenuItem {
                                        text: qsTr("Component files")
                                        iconName: "file-json"
                                        onTriggered: tab.parts.add("component")
                                    }
                                    MenuItem {
                                        objectName: "addEmptyComponent"
                                        text: qsTr("An empty component")
                                        iconName: "braces"
                                        onTriggered: emptyDialog.open()
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Group {
                title: qsTr("Playing")

                InstanceSettingRow {
                    id: joinRow
                    objectName: "joinRow"
                    present: tab.prefs.has("join")
                    stacked: tab.prefs.joinKind.length > 0
                    title: qsTr("When the game starts")
                    detail: tab.prefs.joinKind === "world" ? qsTr("Minecraft skips the title screen and opens this world.")
                          : tab.prefs.joinKind === "server" ? qsTr("Minecraft skips the title screen and joins this server.")
                          : qsTr("Minecraft opens on its title screen. It can also go straight into a world or onto a server.")

                    readonly property var worlds: tab.host.detail.worlds.all
                    readonly property bool canWorld: tab.prefs.has("joinWorld") && worlds.length > 0

                    Segmented {
                        id: joinChoice
                        objectName: "joinKind"
                        anchors.verticalCenter: parent.verticalCenter
                        options: joinRow.canWorld || tab.prefs.joinKind === "world" ? [
                            { value: "", label: qsTr("Title screen") },
                            { value: "world", label: qsTr("A world") },
                            { value: "server", label: qsTr("A server") }
                        ] : [
                            { value: "", label: qsTr("Title screen") },
                            { value: "server", label: qsTr("A server") }
                        ]
                        value: tab.prefs.joinKind
                        onPicked: v => {
                            tab.prefs.joinKind = v
                            if (v === "world" && String(tab.prefs.values.joinWorld ?? "").length === 0 && joinRow.worlds.length > 0)
                                tab.prefs.set("joinWorld", joinRow.worlds[0].folder)
                            value = Qt.binding(() => tab.prefs.joinKind)
                        }
                    }
                    Select {
                        visible: tab.prefs.joinKind === "world"
                        anchors.verticalCenter: parent.verticalCenter
                        width: 240
                        // The world that is set shows also when it is not there (any more).
                        readonly property string chosen: tab.prefs.values.joinWorld ?? ""
                        readonly property bool missing: chosen.length > 0 && !joinRow.worlds.some(w => w.folder === chosen)
                        readonly property var folders: joinRow.worlds.map(w => w.folder).concat(missing ? [chosen] : [])
                        model: joinRow.worlds.map(w => w.name).concat(missing ? [chosen] : [])
                        currentIndex: {
                            const m = model
                            return folders.indexOf(chosen)
                        }
                        onActivated: index => tab.prefs.set("joinWorld", folders[index])
                        Accessible.name: qsTr("World to open")
                    }
                    TextField {
                        objectName: "joinAddress"
                        visible: tab.prefs.joinKind === "server"
                        anchors.verticalCenter: parent.verticalCenter
                        width: 240
                        text: tab.prefs.values.joinServerAddress ?? ""
                        placeholderText: qsTr("Server address")
                        invalid: visible && text.trim().length === 0 && !activeFocus
                        onEditingFinished: tab.prefs.set("joinServerAddress", text)
                        Accessible.name: qsTr("Server address")
                    }
                }
                InstanceSettingRow {
                    id: accountRow
                    present: tab.prefs.has("account") && Accounts.count > 0
                    title: qsTr("Account")
                    detail: tab.prefs.values.ownAccount === true ? qsTr("This instance always starts with this account, whichever one is the default.")
                                                                : qsTr("Starts with your default account.")

                    readonly property var choices: [{ profileId: "", name: Accounts.active ? qsTr("Default (%1)").arg(Accounts.active.name) : qsTr("Default") }].concat(Accounts.all)
                    readonly property int chosen: tab.prefs.values.ownAccount === true ? Math.max(0, choices.findIndex(a => a.profileId === tab.prefs.values.accountId)) : 0

                    Select {
                        objectName: "instanceAccount"
                        width: 220
                        model: accountRow.choices.map(a => a.name)
                        currentIndex: accountRow.chosen
                        onActivated: index => {
                            if (index === 0) {
                                tab.prefs.set("ownAccount", false)
                            } else {
                                tab.prefs.set("accountId", accountRow.choices[index].profileId)
                                tab.prefs.set("ownAccount", true)
                            }
                            currentIndex = Qt.binding(() => accountRow.chosen)
                        }
                        Accessible.name: qsTr("Account to play with")
                    }
                }
                InstanceSettingRow {
                    objectName: "gameOptionsRow"
                    title: qsTr("Game options")
                    detail: tab.options.state === "missing" ? qsTr("Video, sound and controls can be changed from here once the game has run.")
                                                            : qsTr("Video, sound, controls and key bindings, changed here without starting the game.")

                    Button {
                        objectName: "openGameOptions"
                        text: qsTr("Edit")
                        enabled: tab.options.state === "ready"
                        onClicked: {
                            optionsDialog.active = true
                            optionsDialog.item.show(tab.inst.name)
                        }
                        Accessible.name: qsTr("Edit the game options")
                    }
                }
                InstanceSettingRow {
                    objectName: "modSettingsRow"
                    visible: tab.inst !== null && tab.inst.loader.length > 0 && tab.inst.loader !== "Vanilla"
                    title: qsTr("Mod settings")
                    detail: qsTr("The settings of every mod in one place, changed here without starting the game.")

                    Button {
                        objectName: "openModSettings"
                        text: qsTr("Edit")
                        onClicked: {
                            modSettingsDialog.active = true
                            modSettingsDialog.item.show(tab.inst.name)
                        }
                        Accessible.name: qsTr("Edit the settings of the mods")
                    }
                }
                InstanceSettingRow {
                    key: "closeWhenGameStarts"
                    kind: "toggle"
                    title: qsTr("Close Portal when this game starts")
                    detail: qsTr("Portal quits once Minecraft is up.")
                }
                InstanceSettingRow {
                    key: "quitWhenGameEnds"
                    kind: "toggle"
                    title: qsTr("Close Portal when this game ends")
                    detail: qsTr("Portal quits by itself once you leave Minecraft.")
                }
                InstanceSettingRow {
                    key: "recordPlayTime"
                    kind: "toggle"
                    present: tab.prefs.has("playTime")
                    title: qsTr("Keep track of play time")
                    detail: qsTr("When this is off, time played in this instance isn't counted.")
                }
                InstanceSettingRow {
                    key: "countPlayTime"
                    kind: "toggle"
                    present: tab.prefs.has("playTime")
                    title: qsTr("Count toward your total play time")
                    detail: qsTr("Includes this instance in the total under Settings, General. Turn it off for a test or a server instance you leave running.")
                }
                InstanceSettingRow {
                    key: "discordHidden"
                    kind: "toggle"
                    title: qsTr("Hide from Discord")
                    detail: qsTr("Friends on Discord won't see that you're playing this instance or that Portal is open.")
                }
                InstanceSettingRow {
                    key: "noPortalAgent"
                    kind: "toggle"
                    title: qsTr("Start without the Portal agent")
                    detail: qsTr("Your statistics on servers aren't recorded. Worlds on this PC still are.")
                }
            }

            Group {
                title: qsTr("Java and memory")

                InstanceSettingRow {
                    id: memoryRow
                    objectName: "memoryRow"
                    stacked: true
                    keys: ["memoryMb"]
                    defaultText: tab.gigabytes(tab.prefs.memoryDefaultMb)
                    describe: values => tab.gigabytes(values[0])
                    title: qsTr("Memory")
                    detail: qsTr("How much RAM Minecraft can use. Giving it more than the pack needs can make the game slower.")

                    Item {
                        width: memoryRow.slotWidth
                        height: 62

                        readonly property real recommendedX: memory.leftPadding + 8 + (tab.prefs.memoryRecommendedMb - memory.from) / (memory.to - memory.from) * (memory.availableWidth - 16)

                        Slider {
                            id: memory
                            objectName: "memorySlider"
                            width: parent.width - 96
                            from: tab.prefs.memoryFloorMb
                            to: tab.prefs.memoryCeilingMb
                            stepSize: 512
                            snapMode: T.Slider.SnapAlways
                            value: tab.prefs.memoryMb

                            // Written once the handle is let go: each step on the way there would write the instance's settings again.
                            property bool dragged: false
                            readonly property int shownMb: dragged ? value : tab.prefs.memoryMb

                            function take() {
                                const mb = value
                                dragged = false
                                value = Qt.binding(() => tab.prefs.memoryMb)
                                tab.prefs.memoryMb = mb
                            }

                            onMoved: {
                                if (pressed)
                                    dragged = true
                                else
                                    take()
                            }
                            onPressedChanged: {
                                if (!pressed && dragged)
                                    take()
                            }
                            Accessible.name: qsTr("Memory")
                            Accessible.description: tab.gigabytes(shownMb)
                        }
                        Label {
                            anchors.right: parent.right
                            anchors.verticalCenter: memory.verticalCenter
                            text: tab.gigabytes(memory.shownMb)
                            role: "heading"
                            tabular: true
                        }
                        Rectangle {
                            x: parent.recommendedX - 1
                            y: 22
                            width: 2
                            height: 7
                            radius: 1
                            color: Theme.textDim
                        }
                        Button {
                            objectName: "memoryRecommended"
                            x: Math.max(0, Math.min(memory.width - width, parent.recommendedX - width / 2))
                            y: 32
                            size: "sm"
                            variant: "ghost"
                            text: qsTr("Recommended %1").arg(tab.gigabytes(tab.prefs.memoryRecommendedMb))
                            tip: tab.inst ? qsTr("About right for %1 mods on a PC with %2").arg(InstanceWords.count(tab.inst.modCount)).arg(tab.gigabytes(tab.prefs.systemMemoryMb)) : ""
                            onClicked: tab.prefs.memoryMb = tab.prefs.memoryRecommendedMb
                        }
                        Label {
                            visible: memory.shownMb > tab.prefs.systemMemoryMb * 0.75
                            anchors.right: parent.right
                            y: 38
                            text: qsTr("Leaves only %1 for everything else").arg(tab.gigabytes(tab.prefs.systemMemoryMb - memory.shownMb))
                            role: "small"
                            color: Theme.warning
                        }
                    }
                }
                InstanceSettingRow {
                    key: "minMemoryMb"
                    kind: "number"
                    unit: qsTr("MB")
                    from: 128
                    to: Math.max(128, tab.prefs.memoryMb)
                    title: qsTr("Starting memory")
                    detail: qsTr("How much memory Java takes at launch. It can grow to the amount set under Memory.")
                }
                InstanceSettingRow {
                    key: "lowMemoryWarning"
                    kind: "toggle"
                    title: qsTr("Warn when the PC is short on memory")
                    detail: qsTr("Checked before each launch of this instance.")
                }
                InstanceSettingRow {
                    id: javaRow
                    objectName: "javaRow"
                    landsFor: ["javaAutomatic", "javaOverride"]
                    inherits: true
                    own: tab.prefs.own.java === true
                    defaultText: tab.prefs.javaDefaultText
                    title: qsTr("Java")
                    detail: own && tab.prefs.javaMissing ? qsTr("The Java chosen here is missing, so the game can't start. Choose another, or use the arrow to go back to the one in Settings.")
                          : own && javaRow.listed.length === 0 && !tab.prefs.javaScanning ? qsTr("No Java was found on this PC. Browse for one, or use the arrow to go back to the one in Settings.")
                          : own ? qsTr("This instance always starts with the Java picked here. Portal will not update or replace it.")
                                : tab.prefs.javaManaged && tab.prefs.javaDefaultText === qsTr("managed by Portal") ? qsTr("Portal picks the right Java for this version of Minecraft and keeps it up to date.")
                                : qsTr("Uses the Java chosen in Settings.")
                    onResetRequested: tab.prefs.resetOwn(["java"])

                    readonly property var installs: tab.prefs.javaInstalls
                    // The one in use stays in the list even when the search did not find it; one that is gone says so.
                    readonly property var listed: installs.some(j => j.path === tab.prefs.javaPath) || tab.prefs.javaPath.length === 0
                        ? installs : [{ path: tab.prefs.javaPath, label: tab.prefs.javaMissing ? qsTr("Not found: %1").arg(tab.prefs.javaPath) : tab.prefs.javaPath }].concat(installs)
                    // While the PC is searched, and when the search found nothing, the box says which.
                    readonly property string waitingWord: javaRow.listed.length > 0 ? "" : tab.prefs.javaScanning ? qsTr("Looking for Java on this PC") : qsTr("No Java found")

                    Select {
                        objectName: "javaChoice"
                        visible: javaRow.own
                        width: 230
                        enabled: javaRow.waitingWord.length === 0
                        model: javaRow.waitingWord.length > 0 ? [javaRow.waitingWord] : javaRow.listed.map(j => j.label)
                        currentIndex: {
                            const m = model
                            return javaRow.waitingWord.length > 0 ? 0 : javaRow.listed.findIndex(j => j.path === tab.prefs.javaPath)
                        }
                        displayText: currentIndex < 0 ? qsTr("Pick a Java") : currentText
                        onActivated: index => tab.prefs.javaPath = javaRow.listed[index].path
                        Accessible.name: qsTr("Java installation")
                    }
                    Button {
                        visible: javaRow.own
                        text: qsTr("Browse")
                        tip: qsTr("Point to a Java that is not in the list")
                        onClicked: tab.prefs.browseJava()
                    }
                    Button {
                        objectName: "javaOverride"
                        visible: !javaRow.own
                        text: qsTr("Use another")
                        tip: qsTr("Pick a Java for this instance only")
                        onClicked: {
                            tab.prefs.javaManaged = false
                            if (tab.prefs.javaPath.length === 0 && tab.prefs.javaInstalls.length > 0)
                                tab.prefs.javaPath = tab.prefs.javaInstalls[0].path
                        }
                    }
                }
                InstanceSettingRow {
                    objectName: "argsRow"
                    key: "javaArguments"
                    kind: "text"
                    stacked: true
                    mono: true
                    title: qsTr("Java arguments")
                    detail: qsTr("Added to the command that starts the game. Memory is set above, so leave -Xmx and -Xms out.")
                }
                InstanceSettingRow {
                    key: "skipJavaCheck"
                    kind: "toggle"
                    title: qsTr("Skip the Java version check")
                    detail: qsTr("Lets the game start on a Java that Minecraft says it does not support.")
                }
            }

            Group {
                title: qsTr("Game window")

                InstanceSettingRow {
                    key: "maximized"
                    landsFor: ["windowMode"]
                    kind: "toggle"
                    title: qsTr("Open the game maximized")
                    detail: qsTr("The window fills the screen. Minecraft's own fullscreen is set in the game.")
                }
                InstanceSettingRow {
                    keys: ["windowWidth", "windowHeight"]
                    defaultText: tab.prefs.inherited.windowWidth + " x " + tab.prefs.inherited.windowHeight
                    title: qsTr("Window size")
                    detail: tab.prefs.fullscreen ? qsTr("Only used when the game is not opened maximized.") : qsTr("Width and height in pixels when the game opens.")
                    dimmed: tab.prefs.fullscreen

                    TextField {
                        objectName: "settingsWidth"
                        width: 76
                        horizontalAlignment: TextInput.AlignHCenter
                        text: tab.prefs.windowWidth
                        validator: IntValidator { bottom: 320; top: 7680 }
                        invalid: !acceptableInput
                        onEditingFinished: {
                            if (acceptableInput)
                                tab.prefs.windowWidth = Number.fromLocaleString(Qt.locale(validator.locale), text)
                            text = Qt.binding(() => tab.prefs.windowWidth)
                        }
                        // Text that is no such number never counts as finished: the old one comes back.
                        onActiveFocusChanged: {
                            if (!activeFocus && !acceptableInput)
                                text = Qt.binding(() => tab.prefs.windowWidth)
                        }
                        Accessible.name: qsTr("Window width")
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "x"
                        color: Theme.textDim
                    }
                    TextField {
                        width: 76
                        horizontalAlignment: TextInput.AlignHCenter
                        text: tab.prefs.windowHeight
                        validator: IntValidator { bottom: 240; top: 4320 }
                        invalid: !acceptableInput
                        onEditingFinished: {
                            if (acceptableInput)
                                tab.prefs.windowHeight = Number.fromLocaleString(Qt.locale(validator.locale), text)
                            text = Qt.binding(() => tab.prefs.windowHeight)
                        }
                        onActiveFocusChanged: {
                            if (!activeFocus && !acceptableInput)
                                text = Qt.binding(() => tab.prefs.windowHeight)
                        }
                        Accessible.name: qsTr("Window height")
                    }
                }
            }

            Group {
                title: qsTr("Game log")

                InstanceSettingRow {
                    objectName: "consoleRow"
                    present: tab.prefs.has("console")
                    // The last one is for games started from a shortcut and has no row, so it goes back to the usual with this one.
                    keys: ["showConsole", "showConsoleOnError", "consoleAutoClose"]
                    landsFor: ["consoleMode"]
                    describe: values => values[0] === true ? qsTr("always") : values[1] === true ? qsTr("if it crashes") : qsTr("never")
                    defaultText: tab.consoleWords[tab.prefs.consoleModeDefault] ?? ""
                    title: qsTr("Show the game log")
                    detail: qsTr("Opens the Logs tab, with everything the game prints while it runs.")

                    Segmented {
                        objectName: "consoleMode"
                        options: [
                            { value: "never", label: qsTr("Never") },
                            { value: "crash", label: qsTr("If it crashes") },
                            { value: "always", label: qsTr("Always") }
                        ]
                        value: tab.prefs.consoleMode
                        onPicked: v => {
                            tab.prefs.consoleMode = v
                            value = Qt.binding(() => tab.prefs.consoleMode)
                        }
                    }
                }
            }

            Group {
                title: qsTr("Performance")

                // Minecraft has this choice since 26.2 and keeps it in its own settings file.
                InstanceSettingRow {
                    id: graphicsRow
                    objectName: "graphicsRow"
                    present: tab.options.graphicsOffered
                    title: qsTr("Graphics API")
                    // Written into the game's own options, the same file the Game options editor changes.
                    keptIn: qsTr("In game options")
                    detail: tab.options.graphics.length === 0 ? qsTr("Start the game once, then you can choose between OpenGL and Vulkan here.")
                          : tab.options.locked ? qsTr("Close the game to change this.")
                          : qsTr("What Minecraft uses to draw the game. Vulkan is newer. Try OpenGL if the picture looks wrong or a mod needs it.")
                    dimmed: tab.options.graphics.length === 0 || tab.options.locked

                    Segmented {
                        objectName: "graphicsChoice"
                        visible: tab.options.graphics.length > 0
                        options: tab.options.graphicsChoices
                        value: tab.options.graphics
                        onPicked: v => {
                            tab.options.setGraphics(v)
                            value = Qt.binding(() => tab.options.graphics)
                        }
                    }
                }

                InstanceSettingRow {
                    present: tab.host.detail.has("boost")
                    inherits: true
                    own: tab.prefs.boostOwn
                    defaultText: tab.prefs.boostDefault ? qsTr("on") : qsTr("off")
                    title: qsTr("Runtime boost")
                    detail: qsTr("Portal Runtime tunes how Java runs this instance and times each launch. Turn it off to check if it's causing a problem with a mod.")
                    toggle: boostSwitch
                    onResetRequested: tab.prefs.resetOwn(["boost"])

                    Switch {
                        id: boostSwitch
                        quiet: true
                        objectName: "settingsBoost"
                        checked: tab.prefs.boost
                        onToggled: {
                            tab.prefs.boost = checked
                            checked = Qt.binding(() => tab.prefs.boost)
                        }
                        Accessible.name: qsTr("Runtime boost")
                    }
                }
                InstanceSettingRow {
                    id: framesRow
                    present: tab.host.detail.has("gc")
                    key: "gcTuning"
                    kind: "toggle"
                    title: qsTr("Steadier frames")
                    detail: dimmed ? qsTr("Runtime boost chooses the garbage collector while it's on.")
                                   : qsTr("A garbage collector set up for short pauses instead of raw throughput.")
                    // Portal Runtime's Java arguments take the place of this preset.
                    dimmed: tab.host.detail.has("boost") && tab.prefs.boost
                }
                InstanceSettingRow {
                    present: tab.host.detail.has("gc")
                    key: "gcPreset"
                    kind: "choice"
                    title: qsTr("Garbage collector")
                    detail: value === "shenandoah" ? qsTr("Shenandoah keeps pauses shortest and needs Java 11 or newer.") : qsTr("G1 with settings tuned for Minecraft.")
                    dimmed: framesRow.dimmed || framesRow.value !== true
                    options: [
                        { value: "g1", label: "G1" },
                        { value: "shenandoah", label: "Shenandoah" }
                    ]
                }
            }

            Group {
                title: qsTr("Sandbox")

                InstanceSettingRow {
                    id: sandboxRow
                    objectName: "sandboxRow"
                    present: GameSandbox.offered
                    key: "sandbox"
                    kind: "toggle"
                    title: qsTr("Play in a sandbox")
                    detail: qsTr("Mods only get the game's folder, the internet and your microphone.")
                }
                InstanceSettingRow {
                    id: sandboxStoppedRow
                    objectName: "sandboxStoppedRow"
                    readonly property var entries: {
                        GameSandbox.revision
                        return tab.inst ? GameSandbox.stopped(tab.inst.instanceId) : []
                    }
                    present: GameSandbox.offered && sandboxRow.value === true && entries.length > 0
                    stacked: true
                    title: qsTr("Stopped last time")

                    InstanceSandboxStopped {
                        width: sandboxStoppedRow.slotWidth
                        instanceId: tab.inst ? tab.inst.instanceId : ""
                        entries: sandboxStoppedRow.entries
                    }
                }
                InstanceSettingRow {
                    id: sandboxFoldersRow
                    objectName: "sandboxFoldersRow"
                    present: GameSandbox.offered && sandboxRow.value === true
                    stacked: true
                    title: qsTr("Folders it may use")
                    detail: qsTr("For music, schematics and the like. Counts from the next start.")

                    InstanceSandboxFolders {
                        width: sandboxFoldersRow.slotWidth
                        instanceId: tab.inst ? tab.inst.instanceId : ""
                    }
                }
                InstanceSettingRow {
                    present: GameSandbox.offered
                    key: "sandboxHelpers"
                    kind: "toggle"
                    title: qsTr("Mods may start programs")
                    detail: qsTr("They run in the sandbox too.")
                    dimmed: sandboxRow.value !== true
                }
            }

            Group {
                title: qsTr("World backups")

                InstanceSettingRow {
                    title: qsTr("Back up worlds before each launch")
                    detail: qsTr("Only worlds that changed since the last backup are copied. Restore one from the Worlds tab.")
                    toggle: backupSwitch

                    Switch {
                        id: backupSwitch
                        quiet: true
                        objectName: "settingsBackup"
                        checked: tab.prefs.backupOnLaunch
                        onToggled: {
                            tab.prefs.backupOnLaunch = checked
                            checked = Qt.binding(() => tab.prefs.backupOnLaunch)
                        }
                        Accessible.name: qsTr("Back up worlds before each launch")
                    }
                }
                InstanceSettingRow {
                    title: qsTr("Backups to keep")
                    detail: tab.prefs.backupOnLaunch ? qsTr("Per world. Older ones are deleted, except those you made yourself.") : qsTr("Only used while worlds are backed up before a launch.")
                    dimmed: !tab.prefs.backupOnLaunch

                    Select {
                        // Another number can be set in the instance's file; it is what is kept, so it shows.
                        readonly property var choices: [3, 5, 10, 20].concat([3, 5, 10, 20].includes(tab.prefs.backupKeep) ? [] : [tab.prefs.backupKeep]).sort((a, b) => a - b)
                        width: 110
                        model: choices.map(n => String(n))
                        currentIndex: {
                            const m = model
                            return choices.indexOf(tab.prefs.backupKeep)
                        }
                        onActivated: index => tab.prefs.backupKeep = choices[index]
                        Accessible.name: qsTr("Backups to keep")
                    }
                }
            }

            Loader {
                width: parent.width
                active: tab.host.detail.has("sync")
                visible: active
                sourceComponent: syncGroup
            }

            Component {
                id: syncGroup

                Group {
                    title: qsTr("Sync")
                    note: qsTr("Settings sync keeps Minecraft's settings the same across your instances. Choose what to sync in Settings.")

                    InstanceSettingRow {
                        title: qsTr("Sync game settings")
                        detail: !SettingsSync.enabled ? qsTr("Settings sync is switched off.")
                              : tab.syncMember ? qsTr("Settings you change in the game sync with your other instances.")
                              : qsTr("This instance keeps its own settings.")

                        Button {
                            objectName: "openSyncSettings"
                            visible: !SettingsSync.enabled
                            text: qsTr("Open Settings")
                            onClicked: tab.host.navigate("settings", { section: "sync" })
                        }
                        Switch {
                            objectName: "syncMember"
                            quiet: true
                            visible: SettingsSync.enabled
                            checked: tab.syncMember
                            onToggled: {
                                tab.setSyncMember(checked)
                                checked = Qt.binding(() => tab.syncMember)
                            }
                            Accessible.name: qsTr("Sync game settings")
                        }
                    }

                    Repeater {
                        model: SettingsSync.categories

                        InstanceSettingRow {
                            id: kind

                            required property var modelData

                            readonly property bool shared: SettingsSync.isOn(modelData.key)

                            advanced: true
                            title: qsTr("Share %1").arg(modelData.title.charAt(0).toLowerCase() + modelData.title.slice(1))
                            detail: !shared ? qsTr("Off for every instance. Turn it on in Settings to use it here.")
                                  : !tab.syncMember ? qsTr("Settings sync is off for this instance.")
                                  : modelData.detail
                            dimmed: !tab.syncMember || !shared
                            toggle: kindSwitch

                            Switch {
                                id: kindSwitch
                                objectName: "syncKind-" + kind.modelData.key
                                quiet: true
                                checked: kind.shared && tab.prefs.syncOptOut[kind.modelData.key] !== true
                                onToggled: {
                                    tab.prefs.setSyncOptOut(kind.modelData.key, !checked)
                                    checked = Qt.binding(() => kind.shared && tab.prefs.syncOptOut[kind.modelData.key] !== true)
                                }
                                Accessible.name: kind.title
                            }
                        }
                    }
                }
            }

            Group {
                title: qsTr("Commands and environment")
                note: qsTr("Commands run in the instance folder. $INST_NAME, $INST_ID, $INST_DIR, $INST_MC_DIR, $INST_JAVA and $INST_JAVA_ARGS are filled in for you.")

                InstanceSettingRow {
                    key: "preLoadCommand"
                    kind: "text"
                    mono: true
                    fieldWidth: 340
                    title: qsTr("Before the instance is read")
                    detail: qsTr("Runs first, before Portal reads the instance's files.")
                }
                InstanceSettingRow {
                    objectName: "preLaunchRow"
                    key: "preLaunchCommand"
                    kind: "text"
                    mono: true
                    fieldWidth: 340
                    title: qsTr("Before the game starts")
                    detail: qsTr("Runs just before Java. The launch stops if the command fails.")
                }
                InstanceSettingRow {
                    key: "wrapperCommand"
                    kind: "text"
                    mono: true
                    fieldWidth: 340
                    title: qsTr("Wrapper")
                    detail: qsTr("A program that starts Java instead of Portal, such as a profiler.")
                }
                InstanceSettingRow {
                    key: "postExitCommand"
                    kind: "text"
                    mono: true
                    fieldWidth: 340
                    title: qsTr("After the game closes")
                    detail: qsTr("Runs when Minecraft has exited, cleanly or not.")
                }
                InstanceSettingRow {
                    id: envRow
                    objectName: "envRow"
                    stacked: true
                    keys: ["environment"]
                    advanced: true
                    defaultText: tab.prefs.environmentDefault.length === 0 ? qsTr("none")
                               : qsTr("%1 from Settings").arg(InstanceWords.count(tab.prefs.environmentDefault.length))
                    title: qsTr("Environment variables")
                    detail: (Qt.platform.os === "windows" ? qsTr("Set for the game and for the commands above, on top of the ones Windows already has. Adding one gives this instance a list of its own.") : qsTr("Set for the game and for the commands above, on top of the ones your system already has. Adding one gives this instance a list of its own."))

                    SettingsPairs {
                        width: envRow.slotWidth
                        entries: tab.prefs.environment
                        save: (name, value) => tab.prefs.setEnvironment(name, value)
                        drop: name => tab.prefs.removeEnvironment(name)
                    }
                }
            }

            Group {
                title: qsTr("Compatibility")

                InstanceSettingRow {
                    present: tab.prefs.has("compatibility")
                    key: "onlineFixes"
                    kind: "toggle"
                    title: qsTr("Fix skins and sounds in very old versions")
                    detail: qsTr("For Minecraft versions before 1.6, which use servers that no longer exist.")
                }
                InstanceSettingRow {
                    id: packsRow
                    present: tab.prefs.has("dataPacks")
                    advanced: true
                    title: qsTr("Data packs for every world")
                    detail: qsTr("A folder of data packs that mods such as Global Packs load into each world. Portal lists and manages the packs in it.")
                    toggle: packsSwitch

                    TextField {
                        visible: packsSwitch.checked
                        width: 200
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                        text: tab.prefs.values.dataPacksPath ?? ""
                        placeholderText: qsTr("Folder inside the game folder")
                        onEditingFinished: tab.prefs.set("dataPacksPath", text)
                        Accessible.name: qsTr("Data packs folder")
                    }
                    Button {
                        visible: packsSwitch.checked
                        text: qsTr("Browse")
                        onClicked: tab.prefs.browseDataPacks()
                    }
                    Switch {
                        id: packsSwitch
                        quiet: true
                        anchors.verticalCenter: parent.verticalCenter
                        checked: tab.prefs.values.dataPacksFolder === true
                        onToggled: {
                            tab.prefs.set("dataPacksFolder", checked)
                            checked = Qt.binding(() => tab.prefs.values.dataPacksFolder === true)
                        }
                        Accessible.name: packsRow.title
                    }
                }
                InstanceSettingRow {
                    key: "nativeGlfw"
                    kind: "toggle"
                    title: qsTr("Use the system's GLFW")
                    detail: qsTr("Swaps the windowing library the game ships for one installed on this PC.")
                }
                InstanceSettingRow {
                    key: "glfwPath"
                    kind: "text"
                    mono: true
                    placeholder: qsTr("Found by the system")
                    title: qsTr("Path to GLFW")
                    dimmed: tab.prefs.values.nativeGlfw !== true
                }
                InstanceSettingRow {
                    key: "nativeOpenAl"
                    kind: "toggle"
                    title: qsTr("Use the system's OpenAL")
                    detail: qsTr("The same for the sound library.")
                }
                InstanceSettingRow {
                    key: "openAlPath"
                    kind: "text"
                    mono: true
                    placeholder: qsTr("Found by the system")
                    title: qsTr("Path to OpenAL")
                    dimmed: tab.prefs.values.nativeOpenAl !== true
                }
                InstanceSettingRow {
                    key: "nativeSdl"
                    kind: "toggle"
                    title: qsTr("Use the system's SDL")
                    detail: qsTr("The same for the input library of the newest Minecraft versions.")
                }
                InstanceSettingRow {
                    key: "sdlPath"
                    kind: "text"
                    mono: true
                    placeholder: qsTr("Found by the system")
                    title: qsTr("Path to SDL")
                    dimmed: tab.prefs.values.nativeSdl !== true
                }
                // Linux only; the keys are not there anywhere else, and neither are the rows.
                InstanceSettingRow {
                    present: tab.prefs.values.gameMode !== undefined
                    key: "gameMode"
                    kind: "toggle"
                    title: qsTr("Feral GameMode")
                    detail: Settings.has.gameMode === false ? qsTr("GameMode is not on this system, or Portal cannot reach it from here, so this does nothing yet.")
                          : qsTr("Asks the system to favour the game while it runs.")
                    dimmed: Settings.has.gameMode === false
                }
                InstanceSettingRow {
                    present: tab.prefs.values.mangoHud !== undefined
                    key: "mangoHud"
                    kind: "toggle"
                    title: qsTr("MangoHud")
                    detail: Settings.has.mangoHud === false ? qsTr("MangoHud is not installed, so this does nothing yet. Install it with your system's package manager and open Portal again.")
                          : qsTr("Draws frame rate and temperatures over the game.")
                    dimmed: Settings.has.mangoHud === false
                }
                InstanceSettingRow {
                    present: tab.prefs.values.discreteGpu !== undefined
                    key: "discreteGpu"
                    kind: "toggle"
                    title: qsTr("Run on the dedicated graphics card")
                    detail: qsTr("For laptops with two graphics chips.")
                }
                InstanceSettingRow {
                    present: tab.prefs.values.zink !== undefined
                    key: "zink"
                    kind: "toggle"
                    title: qsTr("Zink")
                    detail: qsTr("Runs the game's OpenGL on top of Vulkan.")
                }
            }
        }
    }

    }

    // One version of one component, picked from the list its maker publishes.
    Dialog {
        id: versionDialog

        property var part: null
        property string picked: ""
        readonly property var list: tab.parts.versionsFor === (part ? part.uid : "") ? tab.parts.versions : []

        function show(one) {
            if (!one)
                return
            part = one
            picked = one.version
            tab.parts.wantVersions(one.uid)
            open()
        }

        objectName: "componentVersionDialog"
        width: Math.min(460, (parent ? parent.width : 460) - 48)
        title: part ? qsTr("Version of %1").arg(part.name) : ""
        subtitle: part && part.uid === "net.minecraft" ? qsTr("Sets the game version and nothing else. To move an instance to another Minecraft with its loader, use Change under Minecraft and loader.")
                                                        : qsTr("Only versions that go with this instance's Minecraft are listed.")

        Item {
            width: parent.width
            height: Theme.controlHeight

            Row {
                visible: tab.parts.versionsLoading
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10

                Spinner {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 16
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Loading versions")
                    color: Theme.textMuted
                }
            }
            Label {
                visible: !tab.parts.versionsLoading && versionDialog.list.length === 0
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                text: qsTr("No versions could be listed. Check the connection and open this again.")
                color: Theme.warning
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Select {
                objectName: "componentVersion"
                visible: versionDialog.list.length > 0
                width: parent.width
                searchable: true
                searchPlaceholder: qsTr("Find a version")
                model: versionDialog.list.map(v => v.recommended ? qsTr("%1 (recommended)").arg(v.version) : v.version)
                currentIndex: versionDialog.list.findIndex(v => v.version === versionDialog.picked)
                onActivated: index => {
                    versionDialog.picked = versionDialog.list[index].version
                    currentIndex = Qt.binding(() => versionDialog.list.findIndex(v => v.version === versionDialog.picked))
                }
                Accessible.name: qsTr("Version")
            }
        }

        actions: [
            Button {
                variant: "ghost"
                text: qsTr("Cancel")
                onClicked: versionDialog.close()
            },
            Button {
                objectName: "componentVersionApply"
                variant: "primary"
                text: qsTr("Use this version")
                enabled: versionDialog.part !== null && versionDialog.picked.length > 0 && versionDialog.picked !== versionDialog.part.version
                         && versionDialog.list.some(v => v.version === versionDialog.picked)
                onClicked: {
                    tab.parts.setVersion(versionDialog.part.uid, versionDialog.picked)
                    versionDialog.close()
                }
            }
        ]
    }

    Loader {
        id: optionsDialog
        active: false
        sourceComponent: InstanceOptionsDialog {
            options: tab.options
        }
    }

    Loader {
        id: modSettingsDialog
        active: false
        sourceComponent: InstanceModSettingsDialog {
            settings: tab.host.detail.modSettings
        }
    }

    // A component with nothing in it yet, to be filled in by hand.
    Dialog {
        id: emptyDialog

        property string problem: ""

        function submit() {
            problem = tab.parts.addEmpty(uidField.text, partName.text)
            if (problem.length === 0)
                close()
        }

        objectName: "emptyComponentDialog"
        width: Math.min(460, (parent ? parent.width : 460) - 48)
        title: qsTr("An empty component")
        subtitle: qsTr("It starts as a customized component with nothing in it. Use Edit its file to say what it adds.")
        onAboutToShow: {
            problem = ""
            partName.clear()
            uidField.clear()
            partName.forceActiveFocus()
        }

        Column {
            width: parent.width
            spacing: 6

            Label {
                text: qsTr("Name")
                role: "caption"
                color: Theme.textMuted
            }
            TextField {
                id: partName
                objectName: "emptyComponentName"
                width: parent.width
                placeholderText: qsTr("My patch")
                onAccepted: uidField.forceActiveFocus()
                Accessible.name: qsTr("Name")
            }
            Item {
                width: 1
                height: 4
            }
            Label {
                text: qsTr("Id")
                role: "caption"
                color: Theme.textMuted
            }
            TextField {
                id: uidField
                objectName: "emptyComponentUid"
                width: parent.width
                font.family: Theme.fontMono
                font.pixelSize: 12
                placeholderText: "org.example.patch"
                invalid: emptyDialog.problem.length > 0
                onTextEdited: emptyDialog.problem = ""
                onAccepted: emptyDialog.submit()
                Accessible.name: qsTr("Id")
            }
            Label {
                visible: emptyDialog.problem.length > 0
                width: parent.width
                text: emptyDialog.problem
                role: "small"
                color: Theme.danger
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
        }

        actions: [
            Button {
                variant: "ghost"
                text: qsTr("Cancel")
                onClicked: emptyDialog.close()
            },
            Button {
                objectName: "emptyComponentAdd"
                variant: "primary"
                text: qsTr("Add component")
                enabled: partName.text.trim().length > 0 && uidField.text.trim().length > 0
                onClicked: emptyDialog.submit()
            }
        ]
    }
}
