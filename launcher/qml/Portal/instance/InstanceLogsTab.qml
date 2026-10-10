import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords

// The game's console. Follows new output until you scroll away, and says in
// plain words what went wrong when the last run crashed.
FocusScope {
    id: tab

    property var host: null
    readonly property var inst: host.instance
    readonly property var log: host.detail.log
    readonly property var health: host.detail.health
    readonly property var crash: log.selectedLog.length === 0 ? health.crash : null
    readonly property var content: host.detail.content
    readonly property var sharing: host.detail.sharing
    readonly property bool member: inst !== null && inst.shareRole === "member"
    // The mod whose update the crash began after, when the history can undo it.
    readonly property var culprit: crash !== null && crash.culprit.length > 0 ? content.find(crash.culprit) : null
    readonly property bool canUndoUpdate: culprit !== null && !member && culprit.previousVersion.length > 0 && culprit.lastUpdated > 0 && culprit.lastUpdated < crash.when
    // The last set that closed the game cleanly, and what going back to it would change.
    readonly property var lastGood: crash !== null && content.items.length > 0 ? content.lastGoodBefore(crash.when) : null
    readonly property var goodDiff: lastGood ? content.snapshotDiff(lastGood) : []
    // The one action most likely to help: undo the update the crash began after, else turn the suspect off, else look at the log.
    readonly property var recommended: {
        if (canUndoUpdate)
            return { key: "undo", icon: "undo-2", label: qsTr("Undo the %1 update").arg(culprit.name), run: () => tab.host.undoModUpdate(tab.culprit) }
        if (crash !== null && crash.fixLabel.length > 0)
            return { key: "fix", icon: "wrench", label: crash.fixLabel, run: () => tab.health.fix("crash") }
        return { key: "log", icon: "scroll-text", label: qsTr("Show in the log"), run: () => tab.showCrash() }
    }
    readonly property int otherWays: (recommended.key === "undo" && crash !== null && crash.fixLabel.length > 0 ? 1 : 0)
                                     + (recommended.key !== "log" && log.crashLine >= 0 ? 1 : 0)
                                     + (member && host.detail.has("tellOwner") ? 1 : 0)
                                     + (host.detail.has("hunt") ? 1 : 0)
    readonly property real scrollY: list.visible ? list.contentY - list.originY + list.topMargin : 0

    property bool follow: true
    property bool wrap: false
    property bool positioning: false
    property real lastY: 0

    // Search
    property var matches: []
    property var matchSet: ({})
    property int matchCursor: -1
    property var levelHits: []
    property int levelCursor: -1

    readonly property int toolHeight: 108
    readonly property int barHeight: toolHeight + (crash ? banner.height + 14 : 0)
    readonly property int lineHeight: 18

    function toEnd() {
        positioning = true
        list.positionViewAtEnd()
        positioning = false
        lastY = list.contentY
    }

    function reveal(index) {
        follow = false
        positioning = true
        list.positionViewAtIndex(index, ListView.Center)
        positioning = false
        lastY = list.contentY
    }

    function runSearch(keepPlace) {
        const found = search.text.length > 0 ? log.find(search.text) : []
        const set = {}
        for (const i of found)
            set[i] = true
        matches = found
        matchSet = set
        if (found.length === 0)
            matchCursor = -1
        else if (!keepPlace || matchCursor < 0 || matchCursor >= found.length)
            matchCursor = found.length - 1
        if (!keepPlace && matchCursor >= 0)
            reveal(found[matchCursor])
    }

    function stepMatch(delta) {
        if (matches.length === 0)
            return
        matchCursor = (matchCursor + delta + matches.length) % matches.length
        reveal(matches[matchCursor])
    }

    function stepLevel(level) {
        const hits = log.atLevel(level)
        if (hits.length === 0)
            return
        // The next one above where we are now, wrapping to the last.
        const here = levelCursor >= 0 ? levelCursor : hits[hits.length - 1] + 1
        let pick = hits[hits.length - 1]
        for (let i = hits.length - 1; i >= 0; i--) {
            if (hits[i] < here) {
                pick = hits[i]
                break
            }
        }
        levelCursor = pick
        reveal(pick)
    }

    function showCrash() {
        if (log.crashLine >= 0) {
            levelCursor = log.crashLine
            reveal(log.crashLine)
        }
    }

    function focusSearch() {
        search.forceActiveFocus()
        search.selectAll()
    }

    // The log is only read while this tab exists and the page is on screen.
    readonly property bool reading: host.active
    onReadingChanged: log.active = reading
    Component.onCompleted: {
        log.active = reading
        toEnd()
    }
    Component.onDestruction: log.active = false
    onWrapChanged: if (follow) Qt.callLater(toEnd)
    onBarHeightChanged: if (follow) Qt.callLater(toEnd)

    Connections {
        target: tab.log.lines
        function onCountChanged() {
            if (tab.follow)
                tab.toEnd()
            if (search.text.length > 0)
                refresh.start()
        }
    }
    Connections {
        target: tab.log
        function onTrimmed(removed) {
            tab.levelCursor = -1
            if (search.text.length > 0)
                tab.runSearch(true)
        }
    }
    Timer {
        id: refresh
        interval: 700
        onTriggered: tab.runSearch(true)
    }
    Timer {
        id: typed
        interval: 110
        onTriggered: tab.runSearch(false)
    }

    Keys.onShortcutOverride: event => event.accepted = (event.key === Qt.Key_F && (event.modifiers & Qt.ControlModifier))
    Keys.onPressed: event => {
        if (event.key === Qt.Key_F && (event.modifiers & Qt.ControlModifier)) {
            focusSearch()
            event.accepted = true
        } else if (event.key === Qt.Key_End) {
            follow = true
            toEnd()
            event.accepted = true
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.sunken
        visible: list.visible
    }

    ListView {
        id: list
        objectName: "logList"
        anchors.fill: parent
        visible: tab.log.lines.count > 0
        topMargin: tab.host.fullInset + tab.barHeight + 8
        model: tab.log.lines
        reuseItems: true
        cacheBuffer: 200
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        keyNavigationEnabled: false
        focus: true
        footer: Item {
            width: 1
            height: 14
        }

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Game log")

        // Scrolling up lets go of the tail; coming back to the end takes it again.
        onContentYChanged: {
            if (tab.positioning)
                return
            if (contentY < tab.lastY - 1)
                tab.follow = false
            else if (atYEnd && contentY > tab.lastY)
                tab.follow = true
            tab.lastY = contentY
        }
        onHeightChanged: if (tab.follow) Qt.callLater(tab.toEnd)

        SmoothWheel {
            flickable: list
        }
        ScrollBar.vertical: ScrollBar {
            topPadding: tab.host.inset + tab.barHeight + 3
        }

        Keys.onPressed: event => {
            const page = Math.max(1, list.height - tab.host.inset - tab.barHeight - 40)
            const top = list.originY - list.topMargin
            const bottom = Math.max(top, list.originY + list.contentHeight - list.height)
            if (event.key === Qt.Key_PageUp)
                list.contentY = Math.max(top, list.contentY - page)
            else if (event.key === Qt.Key_PageDown)
                list.contentY = Math.min(bottom, list.contentY + page)
            else if (event.key === Qt.Key_Up)
                list.contentY = Math.max(top, list.contentY - tab.lineHeight * 3)
            else if (event.key === Qt.Key_Down)
                list.contentY = Math.min(bottom, list.contentY + tab.lineHeight * 3)
            else if (event.key === Qt.Key_Home)
                list.contentY = top
            else
                return
            event.accepted = true
        }

        delegate: Item {
            id: line

            required property string text
            required property int level
            required property int index

            readonly property bool matched: tab.matchSet[index] === true
            readonly property bool focusLine: (tab.matchCursor >= 0 && tab.matches[tab.matchCursor] === index) || tab.levelCursor === index

            width: list.width
            height: tab.wrap ? Math.max(tab.lineHeight, words.implicitHeight + 3) : tab.lineHeight

            Rectangle {
                visible: line.matched || line.focusLine
                anchors.fill: parent
                color: line.focusLine ? Theme.alpha(Theme.accent, 0.3) : Theme.accentWash
            }
            Rectangle {
                visible: line.level > 0
                x: tab.host.gutter - 12
                y: 1
                width: 3
                height: parent.height - 2
                radius: 1
                color: line.level === 2 ? Theme.danger : Theme.warning
            }
            Text {
                id: words
                x: tab.host.gutter
                y: 1
                width: line.width - tab.host.gutter * 2
                text: line.text
                textFormat: Text.PlainText
                font.family: Theme.fontMono
                font.pixelSize: 12
                color: line.level === 2 ? Theme.danger : line.level === 1 ? Theme.warning : Theme.textMuted
                wrapMode: tab.wrap ? Text.WrapAnywhere : Text.NoWrap
                elide: tab.wrap ? Text.ElideNone : Text.ElideRight
            }
        }
    }

    MouseArea {
        anchors.fill: list
        visible: list.visible
        acceptedButtons: Qt.RightButton
        onClicked: mouse => {
            const index = list.indexAt(mouse.x, mouse.y + list.contentY)
            if (index >= 0) {
                lineMenu.index = index
                lineMenu.popup(list, mouse.x, mouse.y)
            }
        }
    }

    EmptyState {
        anchors.fill: parent
        anchors.topMargin: tab.host.fullInset + tab.barHeight
        visible: tab.log.lines.count === 0
        iconName: "scroll-text"
        title: tab.log.selectedLog.length > 0 ? qsTr("This log is empty or could not be read") : tab.log.live ? qsTr("Waiting for the game to say something") : qsTr("Nothing logged yet")
        detail: qsTr("Launch the game and its output shows up here as it happens. If it crashes, this is where you find out why.")

        Button {
            visible: !tab.log.live && tab.log.selectedLog.length === 0
            variant: "primary"
            iconName: "play"
            text: qsTr("Play")
            onClicked: Library.launch(tab.inst)
        }
    }

    // Pinned: crash explanation, then the toolbar.
    Rectangle {
        id: bar
        y: tab.host.inset
        width: parent.width
        height: tab.barHeight
        color: Theme.window

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
        }

        Rectangle {
            id: banner
            objectName: "crashBanner"
            visible: tab.crash !== null
            x: tab.host.gutter
            y: 14
            width: parent.width - tab.host.gutter * 2
            height: Math.max(story.height, sideActions.height) + 28
            radius: Theme.radiusLg
            color: Theme.mix(Theme.surface, Theme.danger, 0.09)
            border.width: 1
            border.color: Theme.alpha(Theme.danger, 0.4)

            Accessible.role: Accessible.AlertMessage
            Accessible.name: tab.crash ? qsTr("The last run crashed. %1").arg(tab.crash.cause) : ""

            Icon {
                x: 16
                y: 15
                name: "circle-alert"
                size: 18
                color: Theme.danger
            }
            Column {
                id: story
                x: 46
                y: 14
                width: parent.width - x - sideActions.width - 30
                spacing: 4

                Label {
                    width: parent.width
                    text: tab.crash ? (tab.crash.afterSeconds >= 0 ? qsTr("Crashed %1, %2 seconds after launch").arg(Format.ago(tab.crash.when).toLowerCase()).arg(tab.crash.afterSeconds)
                                                                    : qsTr("Crashed %1").arg(Format.ago(tab.crash.when).toLowerCase())) : ""
                    role: "title"
                }
                Label {
                    width: parent.width
                    text: tab.crash ? tab.crash.cause + " " + tab.crash.trigger : ""
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.3
                }
                Flow {
                    width: parent.width
                    topPadding: 4
                    spacing: 8

                    Rectangle {
                        visible: tab.crash !== null && tab.crash.suspect.length > 0
                        width: suspectLabel.implicitWidth + 16
                        height: Theme.controlHeightSm
                        radius: 6
                        color: Theme.alpha(Theme.danger, 0.14)

                        Label {
                            id: suspectLabel
                            anchors.centerIn: parent
                            text: tab.crash ? qsTr("Suspect: %1 %2").arg(tab.crash.suspect).arg(tab.crash.suspectVersion) : ""
                            role: "caption"
                            color: Theme.danger
                        }
                    }
                    // The one thing most likely to help, as the main action.
                    Button {
                        objectName: "crashFix"
                        size: "sm"
                        variant: "primary"
                        iconName: tab.recommended.icon
                        text: tab.recommended.label
                        busy: tab.health.fixing === "crash"
                        onClicked: tab.recommended.run()
                    }
                    Button {
                        id: otherButton
                        objectName: "crashOther"
                        visible: tab.otherWays > 0
                        size: "sm"
                        variant: "ghost"
                        text: qsTr("Other ways")
                        trailingIconName: "chevron-down"
                        onClicked: otherMenu.popup(otherButton, 0, otherButton.height + 6)

                        Menu {
                            id: otherMenu
                            width: 280
                            MenuItem {
                                objectName: "crashTurnOff"
                                visible: tab.recommended.key === "undo" && tab.crash !== null && tab.crash.fixLabel.length > 0
                                height: visible ? implicitHeight : 0
                                text: tab.crash ? tab.crash.fixLabel : ""
                                iconName: "wrench"
                                onTriggered: tab.health.fix("crash")
                            }
                            MenuItem {
                                visible: tab.recommended.key !== "log" && tab.log.crashLine >= 0
                                height: visible ? implicitHeight : 0
                                text: qsTr("Show it in the log")
                                iconName: "scroll-text"
                                onTriggered: tab.showCrash()
                            }
                            MenuItem {
                                objectName: "crashTellOwner"
                                visible: tab.member && tab.host.detail.has("tellOwner")
                                height: visible ? implicitHeight : 0
                                enabled: !tab.sharing.ownerTold
                                text: tab.sharing.ownerTold ? qsTr("Told %1").arg(tab.sharing.ownerName) : qsTr("Tell the owner")
                                iconName: tab.sharing.ownerTold ? "check" : "send"
                                onTriggered: tab.sharing.tellOwner()
                            }
                            MenuItem {
                                objectName: "startHunt"
                                visible: tab.host.detail.has("hunt")
                                height: visible ? implicitHeight : 0
                                text: qsTr("Find the mod by elimination")
                                iconName: "search"
                                onTriggered: tab.host.startHunt()
                            }
                        }
                    }
                }
                Row {
                    visible: tab.goodDiff.length > 0
                    topPadding: 4
                    width: parent.width
                    spacing: 10

                    Button {
                        id: goBackButton
                        objectName: "crashGoBack"
                        size: "sm"
                        iconName: "history"
                        text: tab.lastGood ? qsTr("Go back to %1").arg(InstanceWords.workingSetName(tab.lastGood.when)) : ""
                        onClicked: tab.host.goBackToGood(tab.lastGood)
                    }
                    Label {
                        anchors.verticalCenter: goBackButton.verticalCenter
                        width: Math.max(0, parent.width - goBackButton.width - parent.spacing)
                        text: InstanceWords.diffSummary(tab.goodDiff, 3)
                        role: "small"
                        color: Theme.textMuted
                    }
                }
            }
            Row {
                id: sideActions
                anchors.right: parent.right
                anchors.rightMargin: 8
                y: 8

                IconButton {
                    iconName: "x"
                    tip: qsTr("Dismiss")
                    onClicked: tab.health.dismissCrash()
                }
            }
        }

        Row {
            x: tab.host.gutter
            y: bar.height - tab.toolHeight + 8
            spacing: 8
            Select {
                objectName: "instanceLogPicker"
                width: Math.min(440, tab.width - tab.host.gutter * 2 - 50)
                searchable: true
                model: tab.log.logs.map(l => l.name)
                currentIndex: tab.log.logs.findIndex(l => l.id === tab.log.selectedLog)
                onActivated: index => {
                    tab.matches = []
                    tab.matchSet = ({})
                    tab.matchCursor = -1
                    tab.levelCursor = -1
                    tab.log.selectedLog = tab.log.logs[index].id
                }
                Accessible.name: qsTr("Choose log")
            }
            IconButton {
                objectName: "refreshInstanceLogs"
                iconName: "refresh-cw"
                tip: qsTr("Refresh available logs")
                onClicked: tab.log.refreshLogs()
            }
        }

        Item {
            id: tools
            anchors.bottom: parent.bottom
            width: parent.width
            height: 58

            Row {
                x: tab.host.gutter
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                SearchField {
                    id: search
                    objectName: "logSearch"
                    width: tab.width > 900 ? 260 : 190
                    placeholderText: qsTr("Search the log")
                    hint: "Ctrl F"
                    onTextChanged: typed.restart()
                    Keys.onReturnPressed: event => tab.stepMatch((event.modifiers & Qt.ShiftModifier) ? -1 : 1)
                    Keys.onEnterPressed: event => tab.stepMatch((event.modifiers & Qt.ShiftModifier) ? -1 : 1)
                }
                Label {
                    visible: search.text.length > 0
                    anchors.verticalCenter: parent.verticalCenter
                    leftPadding: 6
                    rightPadding: 2
                    text: tab.matches.length > 0 ? qsTr("%1 of %2").arg(InstanceWords.count(tab.matchCursor + 1)).arg(InstanceWords.count(tab.matches.length)) : qsTr("No matches")
                    role: "small"
                    tabular: true
                    color: tab.matches.length > 0 ? Theme.textMuted : Theme.danger
                }
                IconButton {
                    visible: search.text.length > 0
                    enabled: tab.matches.length > 0
                    iconName: "chevron-up"
                    tip: qsTr("Previous match")
                    shortcut: "Shift Enter"
                    onClicked: tab.stepMatch(-1)
                }
                IconButton {
                    visible: search.text.length > 0
                    enabled: tab.matches.length > 0
                    iconName: "chevron-down"
                    tip: qsTr("Next match")
                    shortcut: "Enter"
                    onClicked: tab.stepMatch(1)
                }
                Item {
                    width: 6
                    height: 1
                }
                Button {
                    objectName: "logErrors"
                    anchors.verticalCenter: parent.verticalCenter
                    visible: tab.log.errorCount > 0
                    variant: "ghost"
                    size: "sm"
                    iconName: "circle-alert"
                    text: Format.count(tab.log.errorCount, qsTr("1 error"), qsTr("%1 errors"))
                    tip: qsTr("Jump to the previous error")
                    onClicked: tab.stepLevel(2)
                }
                Button {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: tab.log.warningCount > 0 && tab.width > 820
                    variant: "ghost"
                    size: "sm"
                    iconName: "triangle-alert"
                    text: Format.count(tab.log.warningCount, qsTr("1 warning"), qsTr("%1 warnings"))
                    tip: qsTr("Jump to the previous warning")
                    onClicked: tab.stepLevel(1)
                }
            }

            Row {
                anchors.right: parent.right
                anchors.rightMargin: tab.host.gutter
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: tab.width > 1000
                    rightPadding: 8
                    text: Format.count(tab.log.lines.count, qsTr("1 line"), qsTr("%1 lines")) + (tab.log.live ? "  /  " + qsTr("live") : "")
                    role: "small"
                    tabular: true
                    color: Theme.textDim
                }
                IconButton {
                    objectName: "logFollow"
                    iconName: "arrow-down-to-line"
                    active: tab.follow
                    tip: tab.follow ? qsTr("Following new output") : qsTr("Jump to the end and follow")
                    shortcut: "End"
                    onClicked: {
                        tab.follow = !tab.follow
                        if (tab.follow)
                            tab.toEnd()
                    }
                }
                IconButton {
                    objectName: "logWrap"
                    iconName: "wrap-text"
                    active: tab.wrap
                    tip: tab.wrap ? qsTr("Stop wrapping long lines") : qsTr("Wrap long lines")
                    onClicked: tab.wrap = !tab.wrap
                }
                IconButton {
                    iconName: "copy"
                    tip: qsTr("Copy the whole log")
                    onClicked: tab.log.copyAll()
                }
                Button {
                    objectName: "logUpload"
                    visible: tab.host.detail.has("logUpload")
                    variant: "ghost"
                    iconName: "upload"
                    text: tab.width > 880 ? qsTr("Upload") : ""
                    tip: qsTr("Upload to mclo.gs and copy the link")
                    busy: tab.log.uploading
                    onClicked: tab.log.upload()
                }
                IconButton {
                    id: moreButton
                    iconName: "ellipsis"
                    tip: qsTr("More")
                    onClicked: moreMenu.popup(moreButton, moreButton.width - moreMenu.width, moreButton.height + 6)

                    Menu {
                        id: moreMenu
                        MenuItem {
                            text: qsTr("Open the logs folder")
                            iconName: "folder-open"
                            onTriggered: tab.log.openFolder()
                        }
                        MenuItem {
                            text: qsTr("Clear")
                            iconName: "eraser"
                            onTriggered: tab.log.clear()
                        }
                    }
                }
            }
        }
    }

    // New output arrived while you were reading further up.
    Button {
        objectName: "logJump"
        visible: list.visible && !tab.follow && tab.log.live
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 18
        iconName: "arrow-down"
        text: qsTr("New output below")
        onClicked: {
            tab.follow = true
            tab.toEnd()
        }
    }

    Menu {
        id: lineMenu
        property int index: -1
        MenuItem {
            text: qsTr("Copy line")
            iconName: "copy"
            onTriggered: tab.log.copyLine(lineMenu.index)
        }
        MenuItem {
            text: qsTr("Copy the whole log")
            iconName: "clipboard-copy"
            onTriggered: tab.log.copyAll()
        }
    }
}
