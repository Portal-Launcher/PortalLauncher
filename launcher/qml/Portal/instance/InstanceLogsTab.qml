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
                label: a.key === "goBack" && lastGood && !a.inVain ? qsTr("Go back to %1").arg(InstanceWords.workingSetName(lastGood.when)) : a.label,
                detail: a.detail || "",
                enabled: true
            })
        }
        if (log.crashLine >= 0 || reportId.length > 0)
            out.push({ key: "log", icon: "scroll-text", label: out.length === 0 ? qsTr("Show in the log") : qsTr("Show it in the log"), detail: "", enabled: true })
        out.push({ key: "post", icon: "message-square", label: qsTr("Write a post about it"), detail: "", enabled: true })
        // Something was changed since: only a game can say more, so the next way out waits under the others.
        if (crash.waiting === true && (log.crashLine >= 0 || reportId.length > 0))
            out.unshift(out.splice(out.findIndex(w => w.key === "log"), 1)[0])
        if (out[0].key === "post")
            out.unshift({ key: "folder", icon: "folder-open", label: qsTr("Open the logs folder"), detail: "", enabled: true })
        return out
    }
    // The crash report in the list of logs, when that is where the reason stands and not in the console.
    readonly property string reportId: {
        if (crash === null || crash.inReport !== true)
            return ""
        const file = String(crash.file || "")
        const there = log.logs.find(l => l.id.length > 0 && file.endsWith("/" + l.id))
        return there ? there.id : ""
    }
    // Asked to show the reason in a file that is still being read.
    property string causeWanted: ""

    // Why the game in the log on screen stopped, line by line. The banner says the first of them already.
    readonly property var causes: log.causes
    readonly property bool explains: causes.length > (crash === null ? 0 : 1)
    readonly property int causeAt: causes.findIndex(c => c.line === levelCursor)

    function stepCause(delta) {
        const n = causes.length
        if (n === 0)
            return
        const next = causeAt < 0 ? 0 : (causeAt + delta + n) % n
        levelCursor = causes[next].line
        reveal(levelCursor)
        causeText.Accessible.announce(causes[next].title)
    }

    // What the last good game did not say, asked for with the button beside the list of logs.
    readonly property var news: log.news && log.news.lines ? log.news : null
    readonly property bool compared: news !== null
    readonly property int newsAt: compared ? news.lines.indexOf(levelCursor) : -1

    function stepNews(delta) {
        const n = compared ? news.lines.length : 0
        if (n === 0)
            return
        levelCursor = news.lines[newsAt < 0 ? 0 : (newsAt + delta + n) % n]
        reveal(levelCursor)
        newsText.Accessible.announce(newsText.text)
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
        else if (key === "post")
            showPost()
        else
            host.runCrashAction(key)
    }

    // The crash written up for others, shown before it is copied.
    function showPost() {
        if (crash === null)
            return
        postDialog.active = true
        postDialog.item.open()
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
    // Bumped whenever the hits change, so the rows on screen ask again whether they are one.
    property int hitRound: 0
    property bool keepPlace: false
    // An answer is on its way: "No matches" is not said before it is known.
    property bool searching: false
    property int matchCursor: -1
    property var levelHits: []
    property int levelCursor: -1

    // Chosen lines, for copying: dragged over, or from a click to a click with Shift. Both -1 for none.
    property int pickFrom: -1
    property int pickTo: -1
    readonly property int pickFirst: Math.min(pickFrom, pickTo)
    readonly property int pickLast: Math.max(pickFrom, pickTo)
    readonly property int pickCount: pickFrom < 0 ? 0 : pickLast - pickFirst + 1

    // Lines keep their number from the start of the log, also when older ones are gone.
    readonly property int firstNumber: Math.max(0, log.droppedLines) + 1
    readonly property int lastNumber: firstNumber + log.lines.count - 1
    readonly property real numberWidth: Math.ceil(Math.max(3, String(lastNumber).length) * Math.max(7.3, digit.advanceWidth)) + 16

    // The font picked in Settings. One that was never picked leaves the log in Portal's own.
    readonly property var more: Settings.more
    readonly property string logFamily: more && more.consoleFont !== more.defaults.consoleFont ? more.consoleFont : Theme.fontMono
    // Points there, pixels here.
    readonly property int logPixels: more && more.consoleFontSize !== more.defaults.consoleFontSize ? Math.round(more.consoleFontSize * 4 / 3) : 12

    TextMetrics {
        id: digit
        text: "0"
        font.family: tab.logFamily
        font.pixelSize: tab.logPixels
    }

    readonly property int toolHeight: 108
    readonly property int barHeight: toolHeight + (crash ? banner.height + 14 : 0) + (explains ? causeRow.height : 0) + (compared ? newsRow.height : 0)
    readonly property int lineHeight: logPixels === 12 ? 18 : Math.max(Math.round(logPixels * 1.5), Math.ceil(digit.height) + 2)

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

    function pick(from, to) {
        pickFrom = from
        pickTo = to
    }

    function copyPicked() {
        if (pickCount > 0)
            log.copyLines(pickFirst, pickLast)
    }

    function showFirstError() {
        const first = log.firstAt(2)
        if (first >= 0) {
            levelCursor = first
            reveal(first)
        }
    }

    function goToLine(number) {
        const index = Math.max(0, Math.min(log.lines.count - 1, number - firstNumber))
        levelCursor = index
        reveal(index)
        list.forceActiveFocus()
    }

    function askLine() {
        if (log.lines.count > 0)
            lineAsk.open()
    }

    function runSearch(keepPlace) {
        tab.keepPlace = keepPlace
        tab.searching = search.text.length > 0
        log.search(search.text)
    }

    // The answer to a search is in.
    function placeMatch() {
        searching = false
        const n = log.hitCount
        if (n === 0)
            matchCursor = -1
        else if (!keepPlace || matchCursor < 0 || matchCursor >= n)
            matchCursor = n - 1
        if (!keepPlace && matchCursor >= 0)
            reveal(log.hitAt(matchCursor))
    }

    function stepMatch(delta) {
        const n = log.hitCount
        if (n === 0)
            return
        matchCursor = (matchCursor + delta + n) % n
        reveal(log.hitAt(matchCursor))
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
        // The console does not have the reason; the report does. It is opened, and said.
        if (reportId.length > 0) {
            causeWanted = reportId
            log.selectedLog = reportId
            App.toast("info", qsTr("The reason is in the crash report"), qsTr("It is open now. The console is the first in the list above the log."))
            return
        }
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
        function onModelReset() {
            tab.pick(-1, -1)
            tab.levelCursor = -1
        }
        function onCountChanged() {
            if (tab.follow)
                tab.toEnd()
        }
    }
    Connections {
        target: tab.log
        function onCausesChanged() {
            if (tab.causeWanted.length > 0 && tab.causeWanted === tab.log.selectedLog && tab.causes.length > 0) {
                tab.causeWanted = ""
                tab.levelCursor = -1
                tab.stepCause(1)
            }
        }
        function onTrimmed(removed) {
            tab.levelCursor = -1
            if (tab.pickLast >= removed)
                tab.pick(Math.max(0, tab.pickFrom - removed), Math.max(0, tab.pickTo - removed))
            else
                tab.pick(-1, -1)
        }
        function onHitsChanged() {
            tab.hitRound++
            if (tab.matchCursor >= tab.log.hitCount)
                tab.matchCursor = tab.log.hitCount - 1
        }
        // The match being looked at keeps its place in the count when older lines leave.
        function onHitsShifted(removed) {
            if (tab.matchCursor >= 0)
                tab.matchCursor = tab.matchCursor >= removed ? tab.matchCursor - removed : (tab.log.hitCount > 0 ? 0 : -1)
        }
        function onSearched() {
            tab.placeMatch()
        }
        // The dump is chosen as a whole, ready to be copied.
        function onDumped(first, last) {
            tab.pick(first, last)
            tab.reveal(first)
            list.forceActiveFocus()
        }
    }
    Timer {
        id: typed
        interval: 110
        onTriggered: tab.runSearch(false)
    }

    Keys.onShortcutOverride: event => event.accepted = ((event.key === Qt.Key_F || event.key === Qt.Key_G) && (event.modifiers & Qt.ControlModifier))
                                                       || (event.key === Qt.Key_Escape && pickCount > 0)
    Keys.onPressed: event => {
        if (event.key === Qt.Key_F && (event.modifiers & Qt.ControlModifier)) {
            focusSearch()
            event.accepted = true
        } else if (event.key === Qt.Key_G && (event.modifiers & Qt.ControlModifier)) {
            askLine()
            event.accepted = true
        } else if (event.key === Qt.Key_Escape && pickCount > 0) {
            pick(-1, -1)
            event.accepted = true
        } else if (event.matches(StandardKey.Copy) && pickCount > 0) {
            copyPicked()
            event.accepted = true
        } else if (event.matches(StandardKey.SelectAll) && log.lines.count > 0) {
            pick(0, log.lines.count - 1)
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
        // Says so when the log does not begin here.
        header: Item {
            width: 1
            height: olderNote.visible ? 30 : 0

            Text {
                id: olderNote
                objectName: "logOlderNote"
                visible: tab.log.droppedLines !== 0
                x: tab.host.gutter
                y: 1
                width: list.width - tab.host.gutter * 2
                text: tab.log.droppedLines < 0 ? qsTr("This log is very long. Only its end is shown; the file has the rest.")
                    : qsTr("%Ln older lines are not shown here. The log file has the rest.", "", tab.log.droppedLines)
                textFormat: Text.PlainText
                font.family: Theme.fontMono
                font.pixelSize: 12
                color: Theme.textDim
                elide: Text.ElideRight

                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
        }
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
            // At the top Up goes on to the toolbar, and at the end Down to what is below.
            else if (event.key === Qt.Key_Up && list.contentY > top + 0.5)
                list.contentY = Math.max(top, list.contentY - tab.lineHeight * 3)
            else if (event.key === Qt.Key_Down && list.contentY < bottom - 0.5)
                list.contentY = Math.min(bottom, list.contentY + tab.lineHeight * 3)
            else if (event.key === Qt.Key_Home)
                list.contentY = top
            else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
                // The line in the middle of what shows, with the ways to choose lines that a
                // drag gives the mouse.
                const middle = Math.round((tab.host.inset + tab.barHeight + list.height) / 2)
                const index = list.indexAt(1, list.contentY + middle)
                if (index < 0)
                    return
                lineMenu.index = index
                lineMenu.byKeys = true
                lineMenu.popup(list, tab.host.gutter + tab.numberWidth, middle)
            } else
                return
            event.accepted = true
        }

        delegate: Item {
            id: line

            required property string text
            required property int level
            required property int index

            readonly property bool matched: tab.hitRound >= 0 && tab.log.hitCount > 0 && tab.log.isHit(index)
            readonly property bool cause: tab.causes.length > 0 && tab.causes.some(c => c.line === index)
            readonly property bool picked: tab.pickFrom >= 0 && index >= tab.pickFirst && index <= tab.pickLast
            readonly property bool focusLine: (tab.matchCursor >= 0 && tab.hitRound >= 0 && tab.log.hitAt(tab.matchCursor) === index) || tab.levelCursor === index

            width: list.width
            height: tab.wrap ? Math.max(tab.lineHeight, words.implicitHeight + 3) : tab.lineHeight

            Rectangle {
                visible: line.picked
                anchors.fill: parent
                color: Theme.alpha(Theme.accent, 0.18)
            }
            Rectangle {
                visible: line.cause && !line.matched && !line.focusLine
                anchors.fill: parent
                color: Theme.alpha(Theme.danger, 0.14)
            }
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
                x: tab.host.gutter
                y: 1
                width: tab.numberWidth - 16
                text: tab.firstNumber + line.index
                textFormat: Text.PlainText
                horizontalAlignment: Text.AlignRight
                font.family: tab.logFamily
                font.pixelSize: tab.logPixels
                color: Theme.textDim
                opacity: 0.7
            }
            Text {
                id: words
                x: tab.host.gutter + tab.numberWidth
                y: 1
                width: line.width - x - tab.host.gutter
                text: line.text
                textFormat: Text.PlainText
                font.family: tab.logFamily
                font.pixelSize: tab.logPixels
                color: line.level === 2 ? Theme.danger : line.level === 1 ? Theme.warning : Theme.textMuted
                wrapMode: tab.wrap ? Text.WrapAnywhere : Text.NoWrap
                elide: tab.wrap ? Text.ElideNone : Text.ElideRight
            }
        }
    }

    // Dragging chooses whole lines, as a console does; past the edge the log moves along.
    MouseArea {
        id: picker
        anchors.fill: list
        // The scroll bar keeps its place.
        anchors.rightMargin: 16
        visible: list.visible
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        preventStealing: true

        property bool dragging: false
        property real pressY: 0
        property int pressed0: -1

        function rowAt(y) {
            const inside = Math.max(list.topMargin - 8, Math.min(list.height - 1, y))
            const index = list.indexAt(1, inside + list.contentY)
            if (index >= 0)
                return index
            // Under the last line, or above the first one.
            return inside + list.contentY > list.originY + 40 ? list.count - 1 : 0
        }

        onPressed: mouse => {
            list.forceActiveFocus()
            if (mouse.button !== Qt.LeftButton)
                return
            pressY = mouse.y
            dragging = false
            pressed0 = list.indexAt(1, mouse.y + list.contentY)
            if ((mouse.modifiers & Qt.ShiftModifier) && tab.pickFrom >= 0 && pressed0 >= 0)
                tab.pickTo = pressed0
        }
        onPositionChanged: mouse => {
            if (!(pressedButtons & Qt.LeftButton) || pressed0 < 0)
                return
            if (!dragging && Math.abs(mouse.y - pressY) < 5)
                return
            if (!dragging) {
                dragging = true
                tab.follow = false
                if (!(mouse.modifiers & Qt.ShiftModifier))
                    tab.pickFrom = pressed0
            }
            tab.pickTo = rowAt(mouse.y)
        }
        onReleased: dragging = false
        onCanceled: dragging = false
        onClicked: mouse => {
            const index = list.indexAt(1, mouse.y + list.contentY)
            if (mouse.button === Qt.RightButton) {
                if (index >= 0) {
                    lineMenu.index = index
                    lineMenu.popup(list, mouse.x, mouse.y)
                }
            } else if (Math.abs(mouse.y - pressY) < 5 && !(mouse.modifiers & Qt.ShiftModifier)) {
                // A click chooses its line; on the only chosen one, or beside the lines, it lets go.
                const only = tab.pickCount === 1 && tab.pickFrom === index
                tab.pick(only ? -1 : index, only ? -1 : index)
            }
        }

        Timer {
            interval: 40
            repeat: true
            running: picker.dragging && (picker.mouseY < list.topMargin || picker.mouseY > list.height - 12)
            onTriggered: {
                const up = picker.mouseY < list.topMargin
                const top = list.originY - list.topMargin
                const bottom = Math.max(top, list.originY + list.contentHeight - list.height)
                list.contentY = Math.max(top, Math.min(bottom, list.contentY + (up ? -3 : 3) * tab.lineHeight))
                tab.follow = false
                tab.pickTo = picker.rowAt(picker.mouseY)
            }
        }
    }

    // No lines: what is true, and what will put some here. An old file that is empty is not told to start the game.
    Column {
        id: quiet
        objectName: "noLog"
        readonly property bool waits: !tab.log.live && !tab.log.reading && tab.log.selectedLog.length === 0
        visible: tab.log.lines.count === 0
        x: tab.host.gutter
        y: tab.host.fullInset + tab.barHeight + 28
        width: tab.host.usable
        spacing: 6

        Label {
            width: parent.width
            text: tab.log.reading ? qsTr("Reading the log")
                : tab.log.selectedLog.length > 0 ? qsTr("This file is empty, or could not be read")
                : tab.log.live ? qsTr("Waiting for the game to write to the log")
                : qsTr("Nothing logged yet")
            role: "heading"
        }
        Label {
            visible: quiet.waits
            width: parent.width
            text: qsTr("The log shows up here when the game starts.")
            color: Theme.textMuted
        }
        Item {
            visible: quiet.waits
            width: 1
            height: 8
        }
        Button {
            visible: quiet.waits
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
                    text: tab.crash ? (tab.crash.afterSeconds >= 0 ? qsTr("Crashed %1, after %2").arg(Format.agoInside(tab.crash.when)).arg(InstanceWords.span(tab.crash.afterSeconds))
                                                                    : qsTr("Crashed %1").arg(Format.agoInside(tab.crash.when))) : ""
                    role: "title"
                }
                Label {
                    width: parent.width
                    // The advice is the main button when there is one; written out only when nothing here can do it.
                    text: tab.crash ? [tab.crash.cause, tab.crash.suspectNote || "", tab.crash.story || "", tab.health.crashActions.length > 0 ? "" : tab.crash.trigger].filter(t => t.length > 0).join(" ") : ""
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.3
                }
                // What else the log says, when it leads to another mod: the first cause is the likely one, not the only one.
                Label {
                    objectName: "crashOthers"
                    visible: text.length > 0
                    width: parent.width
                    text: tab.crash && (tab.crash.others || []).length > 0 ? qsTr("Also in the log: %1").arg(tab.crash.others.map(o => o.title).join(". ")) : ""
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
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
                            text: tab.crash ? (tab.crash.namedCause === false ? qsTr("Happened in %1 %2") : qsTr("Suspect: %1 %2")).arg(tab.crash.suspect).arg(tab.crash.suspectVersion).trim() : ""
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
            y: bar.height - tab.toolHeight - (tab.explains ? causeRow.height : 0) - (tab.compared ? newsRow.height : 0) + 8
            spacing: 8
            Select {
                objectName: "instanceLogPicker"
                width: Math.min(440, tab.width - tab.host.gutter * 2 - 50 - (compareButton.visible ? compareButton.width + 8 : 0))
                searchable: true
                model: tab.log.logs.map(l => l.name)
                // A new list puts the control on its first row, so this is asked again after one.
                currentIndex: {
                    const m = model
                    return tab.log.logs.findIndex(l => l.id === tab.log.selectedLog)
                }
                onActivated: index => {
                    tab.causeWanted = ""
                    tab.matchCursor = -1
                    tab.levelCursor = -1
                    tab.pick(-1, -1)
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
            Button {
                id: compareButton
                objectName: "logCompare"
                anchors.verticalCenter: parent.verticalCenter
                visible: tab.log.comparable && !tab.compared && !tab.log.reading
                variant: "ghost"
                size: "sm"
                busy: tab.log.comparing
                text: qsTr("Compare with the last good game")
                tip: qsTr("Shows the warnings and errors that one did not have")
                onClicked: tab.log.compare()
            }
        }

        Item {
            id: newsRow
            objectName: "logNews"
            visible: tab.compared
            x: tab.host.gutter
            y: bar.height - tools.height - (tab.explains ? causeRow.height : 0) - height
            width: parent.width - tab.host.gutter * 2
            height: 36

            Label {
                id: newsText
                objectName: "logNewsText"
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - newsSteps.width - 12
                text: {
                    if (!tab.compared)
                        return ""
                    const n = tab.news.lines.length
                    if (n === 0)
                        return qsTr("Nothing here that the good game from %1 did not say too.").arg(tab.news.than)
                    const all = qsTr("%Ln warnings and errors that the good game from %1 did not have", "", n).arg(tab.news.than)
                    return tab.newsAt < 0 ? all : qsTr("%1 of %2: %3").arg(tab.newsAt + 1).arg(n).arg(all)
                }
                color: Theme.text
                onTextChanged: if (tab.compared && tab.newsAt < 0) Accessible.announce(text)
            }
            Row {
                id: newsSteps
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                IconButton {
                    objectName: "logPreviousNew"
                    visible: tab.compared && tab.news.lines.length > 0
                    iconName: "chevron-up"
                    tip: qsTr("Previous new line")
                    onClicked: tab.stepNews(-1)
                }
                IconButton {
                    objectName: "logNextNew"
                    visible: tab.compared && tab.news.lines.length > 0
                    iconName: "chevron-down"
                    tip: qsTr("Next new line")
                    onClicked: tab.stepNews(1)
                }
            }
        }

        // The reason, beside the lines it is read from.
        Item {
            id: causeRow
            objectName: "logCauses"
            visible: tab.explains
            x: tab.host.gutter
            y: bar.height - tools.height - height
            width: parent.width - tab.host.gutter * 2
            height: 36

            Icon {
                id: causeIcon
                anchors.verticalCenter: parent.verticalCenter
                name: "circle-alert"
                size: 16
                color: Theme.danger
            }
            Label {
                id: causeText
                objectName: "logCauseText"
                x: 26
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - causeSteps.width - 12
                text: {
                    if (tab.causes.length === 0)
                        return ""
                    const at = Math.max(0, tab.causeAt)
                    const title = tab.causes[at].title
                    return tab.causes.length > 1 ? qsTr("%1 of %2: %3").arg(at + 1).arg(tab.causes.length).arg(title) : title
                }
                color: Theme.text
            }
            Row {
                id: causeSteps
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                Button {
                    objectName: "logShowCause"
                    anchors.verticalCenter: parent.verticalCenter
                    visible: tab.causes.length === 1 || tab.causeAt < 0
                    variant: "ghost"
                    size: "sm"
                    text: qsTr("Show the line")
                    onClicked: {
                        tab.levelCursor = -1
                        tab.stepCause(1)
                    }
                }
                IconButton {
                    objectName: "logPreviousCause"
                    visible: tab.causes.length > 1 && tab.causeAt >= 0
                    iconName: "chevron-up"
                    tip: qsTr("Previous reason")
                    onClicked: tab.stepCause(-1)
                }
                IconButton {
                    objectName: "logNextCause"
                    visible: tab.causes.length > 1 && tab.causeAt >= 0
                    iconName: "chevron-down"
                    tip: qsTr("Next reason")
                    onClicked: tab.stepCause(1)
                }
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
                    onTextChanged: typed.restart()
                    Keys.onReturnPressed: event => tab.stepMatch((event.modifiers & Qt.ShiftModifier) ? -1 : 1)
                    Keys.onEnterPressed: event => tab.stepMatch((event.modifiers & Qt.ShiftModifier) ? -1 : 1)
                }
                Label {
                    visible: search.text.length > 0 && !(tab.searching && tab.log.hitCount === 0)
                    anchors.verticalCenter: parent.verticalCenter
                    leftPadding: 6
                    rightPadding: 2
                    text: tab.log.hitCount > 0 ? qsTr("%1 of %2").arg(InstanceWords.count(tab.matchCursor + 1)).arg(InstanceWords.count(tab.log.hitCount)) : qsTr("No matches")
                    role: "small"
                    tabular: true
                    color: tab.log.hitCount > 0 ? Theme.textMuted : Theme.danger
                }
                IconButton {
                    visible: search.text.length > 0
                    enabled: tab.log.hitCount > 0
                    iconName: "chevron-up"
                    tip: qsTr("Previous match")
                    shortcut: "Shift Enter"
                    onClicked: tab.stepMatch(-1)
                }
                IconButton {
                    visible: search.text.length > 0
                    enabled: tab.log.hitCount > 0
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
                    text: qsTr("%Ln errors", "", tab.log.errorCount)
                    tip: qsTr("Jump to the previous error")
                    onClicked: tab.stepLevel(2)
                }
                IconButton {
                    objectName: "logFirstError"
                    visible: tab.log.errorCount > 1
                    iconName: "arrow-up-to-line"
                    tip: qsTr("Jump to the first error")
                    onClicked: tab.showFirstError()
                }
                Button {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: tab.log.warningCount > 0 && tab.width > 820
                    variant: "ghost"
                    size: "sm"
                    iconName: "triangle-alert"
                    text: qsTr("%Ln warnings", "", tab.log.warningCount)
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
                    text: qsTr("%Ln lines", "", tab.log.lines.count) + (tab.log.live ? ", " + qsTr("live") : "")
                    role: "small"
                    tabular: true
                    color: Theme.textDim
                }
                // For a game that hangs: what every thread of it is doing right now.
                Button {
                    objectName: "logThreadDump"
                    visible: tab.log.live && tab.inst !== null && tab.inst.running
                    variant: "ghost"
                    iconName: "activity"
                    text: tab.width > 1100 ? qsTr("Thread dump") : ""
                    tip: qsTr("Write what each thread of the game is doing into the log. Helps when the game hangs.")
                    busy: tab.log.dumping
                    onClicked: tab.log.dumpThreads()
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
                // Once uploaded, the link stays here for this log: the toast it came with goes away. A log that goes on
                // after that can be uploaded again.
                Button {
                    objectName: "logCopyLink"
                    visible: tab.log.uploadLink.length > 0
                    variant: "ghost"
                    iconName: "link"
                    text: tab.width > 880 && !tab.log.uploadBehind ? qsTr("Copy link") : ""
                    tip: tab.log.uploadLink
                    onClicked: tab.log.copyLink()
                }
                Button {
                    objectName: "logUpload"
                    visible: tab.host.detail.has("logUpload") && (tab.log.uploadLink.length === 0 || tab.log.uploadBehind)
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
                            objectName: "logGoToLine"
                            text: qsTr("Go to line")
                            iconName: "hash"
                            shortcut: "Ctrl G"
                            enabled: tab.log.lines.count > 0
                            onTriggered: tab.askLine()
                        }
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
    Loader {
        id: postDialog
        active: false
        sourceComponent: InstancePostDialog {
            health: tab.health
            log: tab.log
            onUploadRequested: tab.upload()
        }
    }

    Dialog {
        id: uploadAsk
        objectName: "uploadAsk"
        width: Math.min(500, roomWide - 48)
        title: qsTr("Upload this log to %1?").arg(tab.log.uploadHost)

        Label {
            width: parent.width
            text: (Qt.platform.os === "windows" ? qsTr("Anyone with the link can read it. Portal first removes sign-in tokens, your Windows user name and your account names, including in folder paths.") : qsTr("Anyone with the link can read it. Portal first removes sign-in tokens, your user name on this computer and your account names, including in folder paths."))
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
        Label {
            width: parent.width
            text: {
                const picked = tab.log.logs.find(l => l.id === tab.log.selectedLog)
                const lines = qsTr("%Ln lines", "", tab.log.lines.count)
                return picked && tab.log.selectedLog.length > 0 ? qsTr("What is sent: %1 of %2.").arg(lines).arg(picked.id) : qsTr("What is sent: %1, the log on screen.").arg(lines)
            }
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
        }
        Label {
            width: parent.width
            text: qsTr("Uploads to %1, the service chosen in Settings under Network. You won't be asked again for this service.").arg(tab.log.uploadHost)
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

    Dialog {
        id: lineAsk
        objectName: "lineAsk"
        width: Math.min(360, roomWide - 48)
        title: qsTr("Go to line")

        readonly property int number: lineField.text.length > 0 ? parseInt(lineField.text) : 0
        readonly property bool here: number >= tab.firstNumber && number <= tab.lastNumber

        // What the log holds and, for a number that is not in it, why. `typed` is empty for none yet.
        function note(typed, number) {
            const first = InstanceWords.count(tab.firstNumber)
            const last = InstanceWords.count(tab.lastNumber)
            const whole = tab.log.droppedLines === 0
            if (typed.length === 0 || (number >= tab.firstNumber && number <= tab.lastNumber))
                return whole ? qsTr("This log has lines %1 to %2.").arg(first).arg(last)
                             : qsTr("Lines %1 to %2 are shown here. The log file has the older ones.").arg(first).arg(last)
            if (whole)
                return qsTr("There is no line %1. This log has lines %2 to %3.").arg(typed).arg(first).arg(last)
            if (number > 0 && number < tab.firstNumber)
                return qsTr("Line %1 is not shown here, only lines %2 to %3. The log file has it.").arg(typed).arg(first).arg(last)
            return qsTr("There is no line %1. Lines %2 to %3 are shown here.").arg(typed).arg(first).arg(last)
        }

        function go() {
            if (!here)
                return
            const target = number
            close()
            tab.goToLine(target)
        }

        onOpened: {
            lineField.text = ""
            lineField.forceActiveFocus()
        }

        TextField {
            id: lineField
            objectName: "lineField"
            width: parent.width
            placeholderText: qsTr("Line number")
            invalid: text.length > 0 && !lineAsk.here
            maximumLength: 9
            inputMethodHints: Qt.ImhDigitsOnly
            validator: RegularExpressionValidator { regularExpression: /[0-9]*/ }
            Accessible.description: lineNote.text
            Keys.onReturnPressed: lineAsk.go()
            Keys.onEnterPressed: lineAsk.go()
        }
        // Holds the room of the longest thing it can say from the start, so the dialog does not grow
        // under the pointer when a number turns out not to be in the log.
        Item {
            width: parent.width
            height: Math.max(lineNote.implicitHeight, lineNoteRoom.implicitHeight)

            Label {
                id: lineNoteRoom
                width: parent.width
                opacity: 0
                text: [lineAsk.note("", 0), lineAsk.note("999999999", tab.lastNumber + 1), tab.log.droppedLines > 0 ? lineAsk.note("999999999", 1) : ""]
                      .reduce((a, b) => b.length > a.length ? b : a)
                role: "small"
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                Accessible.ignored: true
            }
            Label {
                id: lineNote
                objectName: "lineNote"
                width: parent.width
                text: lineAsk.note(lineField.text.length > 0 ? String(lineAsk.number) : "", lineAsk.number)
                role: "small"
                color: lineField.invalid ? Theme.danger : Theme.textDim
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
        }

        actions: [
            Button {
                variant: "ghost"
                text: qsTr("Cancel")
                onClicked: lineAsk.close()
            },
            Button {
                variant: "primary"
                text: qsTr("Go")
                enabled: lineAsk.here
                onClicked: lineAsk.go()
            }
        ]
    }

    Menu {
        id: lineMenu
        property int index: -1
        // Opened from the keyboard or a controller, which have no drag to choose lines with.
        property bool byKeys: false
        onClosed: byKeys = false

        MenuItem {
            objectName: "logPickLine"
            visible: lineMenu.byKeys && (tab.pickCount === 0 || (tab.pickCount === 1 && tab.pickFrom === lineMenu.index))
            height: visible ? implicitHeight : 0
            text: tab.pickCount === 1 && tab.pickFrom === lineMenu.index ? qsTr("Deselect this line") : qsTr("Select this line")
            iconName: "text-select"
            onTriggered: {
                const only = tab.pickCount === 1 && tab.pickFrom === lineMenu.index
                tab.pick(only ? -1 : lineMenu.index, only ? -1 : lineMenu.index)
            }
        }
        MenuItem {
            objectName: "logPickTo"
            visible: lineMenu.byKeys && tab.pickCount > 0 && !(tab.pickCount === 1 && tab.pickFrom === lineMenu.index)
            height: visible ? implicitHeight : 0
            text: qsTr("Select up to this line")
            iconName: "text-select"
            onTriggered: {
                tab.follow = false
                tab.pickTo = lineMenu.index
            }
        }
        MenuItem {
            objectName: "logCopyPicked"
            text: qsTr("Copy the %Ln selected lines", "", tab.pickCount)
            iconName: "copy"
            visible: tab.pickCount > 1
            onTriggered: tab.copyPicked()
        }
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
