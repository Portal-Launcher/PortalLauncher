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
    // The last set that closed the game cleanly, and what going back to it would change.
    readonly property var lastGood: health.lastGood
    readonly property var goodDiff: health.lastGoodDiff
    // Every way out of the crash, best first, as the health checks rank them (CrashLadder): the fix
    // the log points at, the update, the working set, turning the suspect off, the search, a note for
    // a pack's owner. Reading the log is the last, and the only one when nothing else fits.
    readonly property var ways: {
        const out = []
        if (crash === null)
            return out
        for (const a of health.crashActions) {
            out.push({
                key: a.key,
                icon: a.icon,
                label: a.key === "goBack" && lastGood ? qsTr("Go back to %1").arg(InstanceWords.workingSetName(lastGood.when)) : a.label,
                detail: a.detail || "",
                enabled: true
            })
        }
        if (log.crashLine >= 0)
            out.push({ key: "log", icon: "scroll-text", label: out.length === 0 ? qsTr("Show in the log") : qsTr("Show it in the log"), detail: "", enabled: true })
        else if (out.length === 0)
            out.push({ key: "folder", icon: "folder-open", label: qsTr("Open the logs folder"), detail: "", enabled: true })
        return out
    }
    // The one the banner offers as its main action; the rest sit under "Other ways".
    readonly property var recommended: ways.length > 0 ? ways[0] : { key: "", icon: "", label: "", detail: "", enabled: false }
    readonly property var otherWays: ways.slice(1)
    // Get Java runs from the banner itself; it says how far along it is and can be stopped there.
    readonly property var java: recommended.key === "getJava" ? health.javaFetch : ({})
    readonly property bool fetchingJava: InstanceWords.javaFetching(java)
    readonly property bool javaFailed: java.state === "failed"
    readonly property bool gameOpen: inst !== null && (inst.running || inst.launching)

    function take(key) {
        if (key === "log")
            showCrash()
        else if (key === "folder")
            log.openFolder()
        else
            host.runCrashAction(key)
    }

    // The first upload to a service asks; after a yes, Upload just sends.
    function upload() {
        if (log.uploadAgreed)
            log.upload(false)
        else
            uploadAsk.open()
    }

    function probe() {
        return { recommended: recommended.key, recommendedLabel: recommended.label, others: otherWays.map(w => w.key), crash: crash !== null,
                 uploadLink: log.uploadLink, uploadAgreed: log.uploadAgreed, uploading: log.uploading, uploadError: log.uploadError }
    }

    function lab(c) {
        if (c.what === "upload")
            upload()
        else if (c.what === "otherWays")
            otherMenu.popup(otherButton, 0, otherButton.height + 6)
    }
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
    // Set by the page once the tab is finished: it is built in the background, and lines that
    // leave while a row is half made would be torn out from under it.
    property bool built: false
    onBuiltChanged: if (built) toEnd()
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
    }

    ListView {
        id: list
        objectName: "logList"
        anchors.fill: parent
        visible: tab.log.lines.count > 0
        topMargin: tab.host.fullInset + tab.barHeight + 8
        model: tab.built ? tab.log.lines : null
        reuseItems: true
        cacheBuffer: 0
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

    // With no lines the console says so itself, in its own type, on the line the first one
    // would take. An old file that is empty is not told to start the game.
    Item {
        objectName: "noLog"
        visible: tab.log.lines.count === 0
        anchors.fill: parent
        anchors.topMargin: tab.host.fullInset + tab.barHeight + 8

        Text {
            id: quietLine
            x: tab.host.gutter
            y: 1
            width: Math.max(0, parent.width - tab.host.gutter * 2)
            text: tab.log.selectedLog.length > 0 ? qsTr("This file is empty, or could not be read.")
                : tab.log.live ? qsTr("Waiting for the game's first line.")
                : qsTr("Nothing logged yet. The game writes here once it starts.")
            textFormat: Text.PlainText
            font.family: Theme.fontMono
            font.pixelSize: 12
            color: Theme.textDim
            wrapMode: Text.WordWrap

            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
        Button {
            x: tab.host.gutter
            y: quietLine.y + quietLine.height + 14
            visible: !tab.log.live && tab.log.selectedLog.length === 0
            size: "sm"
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
                    // The advice is the main button when there is one; written out only when nothing here can do it.
                    text: tab.crash ? [tab.crash.cause, tab.crash.suspectNote || "", tab.health.crashActions.length > 0 ? "" : tab.crash.trigger].filter(t => t.length > 0).join(" ") : ""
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
                        variant: tab.fetchingJava ? "ghost" : "primary"
                        iconName: tab.fetchingJava ? "" : tab.recommended.icon
                        text: tab.fetchingJava ? qsTr("Cancel") : tab.javaFailed ? qsTr("Try again") : tab.recommended.label
                        busy: tab.health.fixing === "crash"
                        // Files and settings stay as they are while the game has them open.
                        enabled: tab.recommended.key === "log" || tab.recommended.key === "folder" || tab.recommended.key === "note" || tab.recommended.key === "getDependency"
                                 || tab.recommended.key === "getJava" || !tab.gameOpen
                        tip: enabled ? "" : qsTr("Close the game first")
                        onClicked: tab.fetchingJava ? tab.health.cancelJava() : tab.take(tab.recommended.key)
                    }
                    Button {
                        id: otherButton
                        objectName: "crashOther"
                        visible: tab.otherWays.length > 0
                        size: "sm"
                        variant: "ghost"
                        text: qsTr("Other ways")
                        trailingIconName: "chevron-down"
                        onClicked: otherMenu.popup(otherButton, 0, otherButton.height + 6)

                        Menu {
                            id: otherMenu
                            width: 300

                            Instantiator {
                                model: tab.otherWays
                                delegate: MenuItem {
                                    required property var modelData
                                    objectName: "crashWay-" + modelData.key
                                    text: modelData.label
                                    iconName: modelData.icon
                                    enabled: modelData.enabled
                                    onTriggered: tab.take(modelData.key)
                                }
                                onObjectAdded: (index, object) => otherMenu.insertItem(index, object)
                                onObjectRemoved: (index, object) => otherMenu.removeItem(object)
                            }
                        }
                    }
                }
                ProgressBar {
                    objectName: "crashJavaBar"
                    visible: tab.fetchingJava
                    width: Math.min(360, parent.width)
                    indeterminate: !(tab.java.progress >= 0)
                    value: tab.fetchingJava ? Math.max(0, tab.java.progress) : 0
                }
                // What the main way does, said next to it: what going back would change, what is kept.
                Label {
                    objectName: "crashGoBackDetail"
                    visible: text.length > 0
                    width: parent.width
                    text: tab.fetchingJava || tab.javaFailed ? InstanceWords.javaFetchLine(tab.java)
                          : tab.recommended.key === "goBack" && tab.goodDiff.length > 0 ? qsTr("That changes %1.").arg(InstanceWords.diffSummary(tab.goodDiff, 3)) : tab.recommended.detail
                    color: tab.javaFailed ? Theme.danger : Theme.textMuted
                    role: "small"
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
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
                // Once uploaded, the link stays here for this log: the toast it came with goes away.
                Button {
                    objectName: "logCopyLink"
                    visible: tab.log.uploadLink.length > 0
                    variant: "ghost"
                    iconName: "link"
                    text: tab.width > 880 ? qsTr("Copy link") : ""
                    tip: tab.log.uploadLink
                    onClicked: tab.log.copyLink()
                }
                Button {
                    objectName: "logUpload"
                    visible: tab.host.detail.has("logUpload") && tab.log.uploadLink.length === 0
                    enabled: tab.log.lines.count > 0
                    variant: "ghost"
                    iconName: tab.log.uploadError.length > 0 ? "refresh-cw" : "upload"
                    text: tab.width > 880 ? (tab.log.uploadError.length > 0 ? qsTr("Try again") : qsTr("Upload")) : ""
                    tip: tab.log.uploadError.length > 0 ? tab.log.uploadError : qsTr("Upload to %1 and copy the link").arg(tab.log.uploadHost)
                    busy: tab.log.uploading
                    onClicked: tab.upload()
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

    // Asked once per service: what leaves the PC, where it goes, and who can read it there.
    Dialog {
        id: uploadAsk
        objectName: "uploadAsk"
        width: Math.min(500, parent.width - 48)
        title: qsTr("Upload this log to %1?").arg(tab.log.uploadHost)

        Label {
            width: parent.width
            text: qsTr("Anyone with the link can read it. Portal takes out what names you first: sign-in tokens, your Windows user name and your account names, also where they appear in folder paths.")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
        Label {
            width: parent.width
            text: {
                const picked = tab.log.logs.find(l => l.id === tab.log.selectedLog)
                const lines = Format.count(tab.log.lines.count, qsTr("1 line"), qsTr("%1 lines"))
                return picked && tab.log.selectedLog.length > 0 ? qsTr("What is sent: %1 of %2.").arg(lines).arg(picked.name) : qsTr("What is sent: %1, the log on screen.").arg(lines)
            }
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
        }
        Label {
            width: parent.width
            text: qsTr("Where: %1, the service chosen in Settings under Network. This question is not asked again for it.").arg(tab.log.uploadHost)
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
        }

        actions: [
            Button {
                variant: "ghost"
                text: qsTr("Cancel")
                onClicked: uploadAsk.close()
            },
            Button {
                objectName: "uploadConfirm"
                variant: "primary"
                iconName: "upload"
                text: qsTr("Upload")
                onClicked: {
                    uploadAsk.close()
                    tab.log.upload(true)
                }
            }
        ]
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
