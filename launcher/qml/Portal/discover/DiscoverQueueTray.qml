import QtQuick
import Portal
import Portal.Backend
import "DiscoverUtil.js" as Util

// The install queue, docked along the bottom of Discover. The page makes room
// for it, so it never sits on top of a result or a button. Collapsed it is one
// line that says what is happening; opened it lists every job. Installs keep
// running while you browse, and you can keep adding to it.
Item {
    id: tray
    objectName: "discoverQueue"

    required property Item host
    property bool expanded: false
    // Tab goes through the queue whole, after the page above it (see the shell's focusables).
    readonly property bool keysAfterPage: true

    signal projectRequested(string projectId)
    signal instanceRequested(string instanceId)
    signal manualRequested(var job)

    readonly property int barHeight: 56
    readonly property int rowHeight: 52
    readonly property int maxRows: Math.max(1, Math.min(5, Math.floor(host.height * 0.3 / rowHeight)))

    readonly property var jobs: Discover.queue
    readonly property var working: Discover.workingJob
    readonly property int waiting: Math.max(0, Discover.activeCount - (working ? 1 : 0))
    readonly property real listHeight: Math.min(jobs.length, maxRows) * rowHeight
    readonly property var stuck: jobs.find(j => j.phase === "blocked") || null
    readonly property string headline: {
        if (working)
            return working.kind === "modUpdate" ? qsTr("Updating %1 in %2").arg(working.title).arg(working.instanceName)
                 : working.kind === "update" ? qsTr("Updating %1").arg(working.title) : working.kind === "rollback" ? qsTr("Rolling back %1").arg(working.title) : qsTr("Installing %1").arg(working.title)
        if (Discover.activeCount > 0)
            return qsTr("Waiting to install")
        if (stuck)
            return qsTr("%1 needs files").arg(stuck.title)
        if (Discover.failedCount > 0)
            return qsTr("%Ln jobs in the queue did not go through", "", Discover.failedCount)
        return qsTr("%Ln installs finished", "", Discover.doneCount)
    }
    readonly property string detail: {
        if (working) {
            const bits = [Util.stageTitle(working.stage), qsTr("%1%").arg(Math.round(working.progress * 100))]
            // A run of updates says how fast and how long, as its files come in.
            if (working.kind === "modUpdate" && working.speed > 1 && !working.paused)
                bits.push(qsTr("%1/s").arg(Util.fileSize(working.speed)))
            if (working.kind === "modUpdate" && working.secondsLeft >= 0 && !working.paused)
                bits.push(working.secondsLeft < 60 ? qsTr("about %1 s left").arg(Math.max(1, working.secondsLeft)) : qsTr("about %1 min left").arg(Math.ceil(working.secondsLeft / 60)))
            if (waiting > 0)
                bits.push(qsTr("%Ln more waiting", "", waiting))
            return bits.join("  /  ")
        }
        if (stuck && Discover.activeCount === 0)
            return qsTr("Download them in your browser to carry on")
        if (Discover.failedCount > 0 && Discover.doneCount > 0)
            return qsTr("%Ln others finished", "", Discover.doneCount)
        return ""
    }

    visible: jobs.length > 0
    width: host.width
    height: barHeight + (expanded ? listHeight + 8 : 0)

    onVisibleChanged: if (!visible) expanded = false

    // Puts keys on the summary line, opening the list when asked to.
    function takeFocus(open) {
        if (open)
            expanded = true
        bar.forceActiveFocus(Qt.TabFocusReason)
    }

    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Install queue")

    Rectangle {
        anchors.fill: parent
        color: Theme.raised
    }
    Rectangle {
        width: parent.width
        height: 1
        color: Theme.lineStrong
    }

    // Keeps wheel and clicks on the strip from reaching anything behind it.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onWheel: wheel => wheel.accepted = true
    }

    // Escape folds an open list and puts focus back on the summary line.
    Keys.onEscapePressed: event => {
        if (tray.expanded) {
            tray.expanded = false
            bar.forceActiveFocus()
            event.accepted = true
        } else {
            event.accepted = false
        }
    }

    // The Menu key on a row, and a controller's X: what the row's buttons do, which the
    // keyboard does not stop on.
    LazyMenu {
        id: entryMenu
        prebuild: false
        menu: Menu {
            id: entryActions
            property var job: null
            property Item entry: null
            readonly property string phase: job ? job.phase : ""

            MenuItem {
                visible: entryActions.entry !== null && entryActions.entry.pausable
                text: entryActions.job && entryActions.job.paused ? qsTr("Resume") : qsTr("Pause")
                iconName: entryActions.job && entryActions.job.paused ? "play" : "pause"
                onTriggered: entryActions.entry.pauseOrResume()
            }
            MenuItem {
                visible: entryActions.job !== null && entryActions.job.kind === "modUpdate"
                text: qsTr("Files")
                iconName: "list-checks"
                onTriggered: filesView.show(entryActions.job)
            }
            MenuItem {
                visible: entryActions.phase === "failed"
                text: qsTr("Try again")
                iconName: "rotate-ccw"
                onTriggered: entryActions.job.kind === "modUpdate" ? Updates.retryFailed(entryActions.job) : Discover.retry(entryActions.job)
            }
            MenuItem {
                visible: entryActions.phase === "blocked"
                text: qsTr("Get files")
                iconName: "external-link"
                onTriggered: tray.manualRequested(entryActions.job)
            }
            MenuItem {
                text: entryActions.phase === "done" || entryActions.phase === "failed" ? qsTr("Dismiss") : qsTr("Cancel")
                iconName: "x"
                onTriggered: entryActions.entry.stop()
            }
        }

        function offer(entry) {
            const m = build()
            if (!m)
                return
            m.job = entry.job
            m.entry = entry
            m.popup(entry, Math.max(12, entry.width - 220), 8)
        }
    }

    ListView {
        id: list
        x: tray.host.gutter - 8
        y: 8
        width: parent.width - (tray.host.gutter - 8) * 2
        height: tray.listHeight
        visible: tray.expanded
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        // A job that comes or goes makes the rows anew; the list stays where it was.
        readonly property var jobs: tray.jobs
        onJobsChanged: take()
        Component.onCompleted: take()
        function take() {
            const from = contentY - originY
            model = jobs
            const most = (jobs.length - Math.min(jobs.length, tray.maxRows)) * tray.rowHeight
            contentY = originY + Math.max(0, Math.min(from, most))
        }

        ScrollBar.vertical: ScrollBar {}

        DiscoverFocusScroll {
            view: list
            margin: 2
        }

        delegate: Item {
            id: entry

            required property var modelData
            required property int index

            readonly property var job: modelData
            readonly property bool failed: job.phase === "failed"
            readonly property bool done: job.phase === "done"
            readonly property bool blocked: job.phase === "blocked"
            readonly property bool pausable: job.kind === "modUpdate" && (job.phase === "working" || job.phase === "queued")

            function pauseOrResume() {
                if (pausable)
                    job.paused ? Updates.resume(job) : Updates.pause(job)
            }
            function stop() {
                done || failed ? Discover.dismiss(job) : Discover.cancel(job)
            }
            function step(by) {
                const to = Math.max(0, Math.min(list.count - 1, index + by))
                list.positionViewAtIndex(to, ListView.Contain)
                const next = list.itemAtIndex(to)
                if (next)
                    next.forceActiveFocus(Qt.TabFocusReason)
            }

            function open() {
                if (job.kind === "modUpdate")
                    filesView.show(job)
                else if (blocked)
                    tray.manualRequested(job)
                else if (done && job.type === "modpack" && job.kind === "install")
                    tray.instanceRequested(job.instanceId)
                else
                    tray.projectRequested(job.projectId)
            }

            objectName: "queueEntry" + index
            width: list.width
            height: tray.rowHeight
            activeFocusOnTab: true

            Accessible.role: Accessible.Button
            Accessible.name: job.title + ", " + job.stage
            Accessible.description: job.kind === "modUpdate" ? qsTr("Enter shows the files, P pauses or resumes, Delete cancels") : qsTr("Delete cancels")
            Accessible.onPressAction: entry.open()

            // The row has keys of its own, for what its buttons do.
            Keys.onPressed: event => {
                switch (event.key) {
                case Qt.Key_Return:
                case Qt.Key_Enter:
                case Qt.Key_Space: entry.open(); break
                case Qt.Key_F: if (entry.job.kind !== "modUpdate") return; filesView.show(entry.job); break
                case Qt.Key_P: if (!entry.pausable) return; entry.pauseOrResume(); break
                case Qt.Key_Delete: entry.stop(); break
                case Qt.Key_Menu: entryMenu.offer(entry); break
                case Qt.Key_Down:
                    // Past the last row it lets go, for whatever is below.
                    if (entry.index >= list.count - 1)
                        return
                    entry.step(1)
                    break
                case Qt.Key_Up:
                    if (entry.index === 0)
                        bar.forceActiveFocus(Qt.TabFocusReason)
                    else
                        entry.step(-1)
                    break
                default: return
                }
                event.accepted = true
            }

            HoverHandler {
                id: entryHover
                cursorShape: Qt.PointingHandCursor
            }
            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                radius: Theme.radius
                color: entryHover.hovered ? Theme.hover : "transparent"
            }
            TapHandler {
                onTapped: entry.open()
            }
            FocusRing {
                visible: entry.activeFocus
                anchors.margins: 0
                ringRadius: Theme.radius
            }

            DiscoverIcon {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                size: 32
                source: entry.job.icon
                name: entry.job.title
            }
            Label {
                x: 52
                y: 8
                width: parent.width - x - side.width - 18
                text: entry.job.title
                role: "strong"
            }
            Label {
                x: 52
                y: 28
                width: parent.width - x - side.width - 18
                text: {
                    const j = entry.job
                    const where = j.type === "modpack" && j.kind === "install" ? qsTr("New instance") : j.instanceName
                    if (entry.failed)
                        return j.error
                    if (j.waitingFor === "internet" && !entry.done)
                        return qsTr("Waits for the internet, then goes on by itself")
                    if (j.kind === "modUpdate") {
                        if (entry.done && j.missing.length > 0)
                            return qsTr("Updated in %1. Still needs %2").arg(j.instanceName).arg(Util.names(j.missing))
                        if (entry.done)
                            return qsTr("In %1. Undo is in its History.").arg(j.instanceName)
                        if (j.waitingFor === "game")
                            return qsTr("Waits for %1 to close").arg(j.instanceName)
                        const ready = j.files.filter(f => f.state === "staged" || f.state === "done").length
                        return qsTr("%1 of %2 ready, in %3").arg(ready).arg(j.files.length).arg(j.instanceName) + (j.note.length > 0 ? ". " + j.note : "")
                    }
                    if (j.kind === "update")
                        return entry.done ? qsTr("Now on %1").arg(j.versionNumber) : qsTr("%1 to %2").arg(j.fromVersion).arg(j.versionNumber)
                    if (j.kind === "rollback")
                        return entry.done ? qsTr("Back on %1").arg(j.versionNumber) : qsTr("Back to %1").arg(j.versionNumber)
                    if (entry.blocked) {
                        const left = j.manual.filter(f => !f.optional && f.state === "needed").length
                        return qsTr("%Ln files to download by hand", "", left)
                    }
                    if (entry.done && j.missing.length > 0)
                        return qsTr("Added to %1. Still needs %2").arg(where).arg(Util.names(j.missing))
                    if (entry.done)
                        return j.type === "modpack" ? qsTr("Ready to play") : qsTr("Added to %1").arg(where)
                    return where + (j.alsoInstalls.length > 0 ? qsTr(", with %1 more").arg(j.alsoInstalls.length) : "")
                }
                role: "small"
                color: entry.failed ? Theme.danger : Theme.textDim
            }

            Row {
                id: side
                anchors.right: parent.right
                anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                Label {
                    visible: entry.job.phase === "working" || entry.job.phase === "queued"
                    anchors.verticalCenter: parent.verticalCenter
                    text: entry.job.phase === "working" ? qsTr("%1%").arg(Math.round(entry.job.progress * 100)) : qsTr("Queued")
                    role: "small"
                    tabular: true
                    color: Theme.textMuted
                }
                Icon {
                    visible: entry.done
                    anchors.verticalCenter: parent.verticalCenter
                    name: entry.job.missing.length > 0 ? "triangle-alert" : "circle-check"
                    size: 16
                    color: entry.job.missing.length > 0 ? Theme.warning : Theme.positive
                }
                IconButton {
                    objectName: "queuePause"
                    visible: entry.pausable
                    anchors.verticalCenter: parent.verticalCenter
                    extent: 28
                    iconName: entry.job.paused ? "play" : "pause"
                    iconSize: 14
                    tip: entry.job.paused ? qsTr("Resume") : qsTr("Pause")
                    onClicked: entry.pauseOrResume()
                }
                Button {
                    visible: entry.job.kind === "modUpdate"
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    variant: "ghost"
                    iconName: "list-checks"
                    text: qsTr("Files")
                    onClicked: filesView.show(entry.job)
                }
                Button {
                    visible: entry.failed
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    iconName: "rotate-ccw"
                    text: qsTr("Try again")
                    onClicked: entry.job.kind === "modUpdate" ? Updates.retryFailed(entry.job) : Discover.retry(entry.job)
                }
                Button {
                    visible: entry.blocked
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    iconName: "external-link"
                    text: qsTr("Get files")
                    onClicked: tray.manualRequested(entry.job)
                }
                IconButton {
                    anchors.verticalCenter: parent.verticalCenter
                    extent: 28
                    iconName: "x"
                    iconSize: 14
                    tip: entry.done || entry.failed ? qsTr("Dismiss") : qsTr("Cancel")
                    onClicked: entry.stop()
                }
            }

            Rectangle {
                visible: entry.job.phase === "working"
                x: 52
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 3
                width: (parent.width - 62) * entry.job.progress
                height: 2
                radius: 1
                color: Theme.accent
            }
        }
    }

    // A run of updates, file by file.
    Dialog {
        id: filesView

        property var job: null

        function show(j) {
            job = j
            open()
        }

        objectName: "queueFiles"
        width: Math.min(720, parent ? parent.width - 48 : 720)
        title: job ? (job.kind === "modUpdate" ? qsTr("%1 in %2").arg(job.title).arg(job.instanceName) : job.title) : ""
        subtitle: qsTr("Each file is fetched and checked first; a mod's old file is only set aside once its new one is ready.")

        DiscoverQueueFiles {
            width: parent.width
            job: filesView.job
        }

        actions: [
            Button {
                text: qsTr("Open the instance")
                visible: filesView.job !== null && filesView.job.instanceId.length > 0
                onClicked: {
                    const id = filesView.job.instanceId
                    filesView.close()
                    tray.instanceRequested(id)
                }
            },
            Button {
                variant: "primary"
                text: qsTr("Done")
                onClicked: filesView.close()
            }
        ]
    }

    // The one-line summary. Click it to open or close the list.
    Item {
        id: bar
        objectName: "discoverQueueBar"
        anchors.bottom: parent.bottom
        width: parent.width
        height: tray.barHeight
        activeFocusOnTab: true

        Accessible.role: Accessible.Button
        Accessible.name: tray.headline
        Accessible.description: tray.expanded ? qsTr("Hide the queue") : qsTr("Show the queue")
        Accessible.onPressAction: tray.expanded = !tray.expanded
        Keys.onReturnPressed: tray.expanded = !tray.expanded
        Keys.onEnterPressed: tray.expanded = !tray.expanded
        Keys.onSpacePressed: tray.expanded = !tray.expanded
        // Up goes into the list, opening it first, onto the first job.
        Keys.onUpPressed: {
            tray.expanded = true
            Qt.callLater(() => {
                list.positionViewAtBeginning()
                const first = list.itemAtIndex(0)
                if (first)
                    first.forceActiveFocus(Qt.TabFocusReason)
            })
        }

        HoverHandler {
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler {
            onTapped: tray.expanded = !tray.expanded
        }
        FocusRing {
            anchors.margins: -2
            anchors.leftMargin: tray.host.gutter - 10
            anchors.rightMargin: tray.host.gutter - 10
            visible: bar.activeFocus
            ringRadius: Theme.radius
        }

        Item {
            x: tray.host.gutter
            anchors.verticalCenter: parent.verticalCenter
            width: 20
            height: 20

            Spinner {
                anchors.centerIn: parent
                visible: Discover.activeCount > 0
                running: visible && tray.visible
                size: 18
            }
            Icon {
                anchors.centerIn: parent
                visible: Discover.activeCount === 0
                name: Discover.failedCount > 0 ? "circle-alert" : tray.stuck ? "external-link" : "circle-check"
                size: 18
                color: Discover.failedCount > 0 ? Theme.danger : tray.stuck ? Theme.warning : Theme.positive
            }
        }
        Label {
            x: tray.host.gutter + 32
            y: tray.detail.length > 0 ? 11 : 19
            width: parent.width - x - tools.width - tray.host.gutter - 16
            text: tray.headline
            role: "strong"
        }
        Label {
            visible: tray.detail.length > 0
            x: tray.host.gutter + 32
            y: 30
            width: parent.width - x - tools.width - tray.host.gutter - 16
            text: tray.detail
            role: "small"
            tabular: true
            color: Theme.textDim
        }

        Row {
            id: tools
            anchors.right: parent.right
            anchors.rightMargin: tray.host.gutter - 6
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            Button {
                visible: Discover.doneCount > 0 && Discover.activeCount === 0
                anchors.verticalCenter: parent.verticalCenter
                size: "sm"
                variant: "ghost"
                text: qsTr("Clear")
                onClicked: Discover.clearFinished()
            }
            IconButton {
                objectName: "discoverQueueToggle"
                anchors.verticalCenter: parent.verticalCenter
                extent: 30
                iconName: "chevron-up"
                rotation: tray.expanded ? 180 : 0
                tip: tray.expanded ? qsTr("Hide the queue") : qsTr("Show the queue")
                onClicked: tray.expanded = !tray.expanded

                Behavior on rotation {
                    NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                }
            }
        }

        Rectangle {
            visible: tray.working !== null
            anchors.bottom: parent.bottom
            x: tray.host.gutter
            width: (parent.width - tray.host.gutter * 2) * (tray.working ? tray.working.progress : 0)
            height: 2
            radius: 1
            color: Theme.accent
        }
    }
}
