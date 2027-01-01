import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// The files of one run of updates in the queue: how far each one is, what went
// wrong with it in a few words, and the one thing that puts it right. Each file
// can be paused, resumed, let go or tried again on its own, and the whole run at once.
Item {
    id: files

    property var job: null
    // Rows shown before the list scrolls.
    property int visibleRows: 7

    // What needs a hand comes first, then what is on its way, then what is in: a file waiting for the
    // browser is never the hundredth row of a long run.
    readonly property var rows: {
        if (!job)
            return []
        const rank = s => s === "failed" || s === "browser" ? 0 : s === "fetching" || s === "paused" || s === "queued" ? 1 : s === "staged" ? 2 : 3
        return job.files.map((f, i) => ({ f: f, i: i })).sort((a, b) => rank(a.f.state) - rank(b.f.state) || a.i - b.i).map(x => x.f)
    }
    // The list holds the files by name only, and each row looks its file up. A run tells of itself twice a second, and
    // rows made anew each time would throw the list back to its top and take a press away under the mouse.
    readonly property var byKey: {
        const out = {}
        for (const f of rows)
            out[f.key] = f
        return out
    }
    readonly property var nothing: ({ key: "", title: "", state: "", from: "", to: "", size: 0, received: 0, isNew: false, fromPool: false, problem: "", problemText: "", fix: "", fixLabel: "", url: "", retryIn: 0 })
    onRowsChanged: arrange()
    Component.onCompleted: arrange()

    // Moves, adds and takes out only what changed its place.
    function arrange() {
        for (let i = 0; i < rows.length; i++) {
            let at = i
            while (at < order.count && order.get(at).key !== rows[i].key)
                at++
            if (at === order.count)
                order.insert(i, { key: rows[i].key })
            else if (at !== i)
                order.move(at, i, 1)
        }
        if (order.count > rows.length)
            order.remove(rows.length, order.count - rows.length)
    }

    ListModel {
        id: order
    }

    readonly property int rowHeight: 50
    readonly property bool live: job !== null && (job.phase === "working" || job.phase === "queued" || job.phase === "blocked")

    implicitHeight: head.height + 8 + list.height

    function sizeText(bytes) {
        if (!bytes || bytes <= 0)
            return qsTr("%1 KB").arg(0)
        if (bytes < 1024 * 1024)
            return qsTr("%1 KB").arg(Math.max(1, Math.round(bytes / 1024)))
        return qsTr("%1 MB").arg(Format.number(bytes / 1024 / 1024, 1))
    }

    function timeText(seconds) {
        if (seconds < 0)
            return ""
        if (seconds < 60)
            return qsTr("about %1 s left").arg(Math.max(1, seconds))
        return qsTr("about %1 min left").arg(Math.ceil(seconds / 60))
    }

    // The run as a whole: how much is in, how fast, how long still.
    Item {
        id: head
        width: parent.width
        height: 34

        Label {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - controls.width - 12
            role: "small"
            tabular: true
            color: Theme.textMuted
            text: {
                const j = files.job
                if (!j)
                    return ""
                const total = files.rows.length
                const bits = [qsTr("%1 of %2 installed").arg(j.doneFiles).arg(total)]
                if (j.total > 0 && j.received < j.total && files.live)
                    bits.push(qsTr("%1 of %2").arg(files.sizeText(j.received)).arg(files.sizeText(j.total)))
                if (j.speed > 1 && files.live && !j.paused)
                    bits.push(qsTr("%1/s").arg(files.sizeText(j.speed)))
                const left = files.timeText(j.secondsLeft)
                if (left.length > 0 && files.live && !j.paused)
                    bits.push(left)
                if (j.note.length > 0)
                    bits.push(j.note)
                return bits.join("  /  ")
            }
        }
        Row {
            id: controls
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6

            Button {
                objectName: "runPause"
                visible: files.job !== null && files.job.phase === "working" && files.job.waitingFor.length === 0
                size: "sm"
                variant: "ghost"
                iconName: files.job && files.job.paused ? "play" : "pause"
                text: files.job && files.job.paused ? qsTr("Resume all") : qsTr("Pause all")
                onClicked: files.job.paused ? Updates.resume(files.job) : Updates.pause(files.job)
            }
            Button {
                objectName: "runCancel"
                visible: files.live
                size: "sm"
                variant: "ghost"
                iconName: "x"
                text: qsTr("Cancel")
                tip: qsTr("Mods that are already installed stay. The rest aren't changed.")
                onClicked: Discover.cancel(files.job)
            }
            Button {
                objectName: "runRetryAll"
                visible: files.job !== null && files.job.failedFiles > 1 && !files.live
                size: "sm"
                iconName: "rotate-ccw"
                text: qsTr("Try the failed ones again")
                onClicked: Updates.retryFailed(files.job)
            }
        }
    }

    ListView {
        id: list
        y: head.height + 8
        width: parent.width
        // A row that has to say what went wrong can be taller than the others.
        height: Math.min(files.visibleRows * files.rowHeight, Math.max(files.rows.length * files.rowHeight, contentHeight))
        clip: true
        model: order
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        interactive: contentHeight > height

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Files")

        ScrollBar.vertical: ScrollBar {}

        delegate: Item {
            id: file

            required property string key
            readonly property var f: files.byKey[key] || files.nothing
            readonly property bool bad: f.state === "failed"

            width: list.width
            height: files.rowHeight + Math.max(0, told.lineCount - 1) * 16

            Item {
                x: 4
                width: 20
                height: 20
                anchors.verticalCenter: parent.verticalCenter

                Spinner {
                    anchors.centerIn: parent
                    visible: file.f.state === "fetching" || file.f.state === "placing"
                    running: visible
                    size: 14
                }
                Icon {
                    anchors.centerIn: parent
                    visible: file.f.state !== "fetching" && file.f.state !== "placing"
                    size: 15
                    name: file.f.state === "done" ? "circle-check" : file.f.state === "paused" ? "circle-pause" : file.f.state === "cancelled" ? "ban"
                        : file.bad ? "circle-alert" : file.f.state === "browser" ? "globe" : file.f.state === "staged" ? "check" : "clock"
                    color: file.f.state === "done" ? Theme.positive : file.bad ? Theme.danger : file.f.state === "browser" ? Theme.warning : Theme.textDim
                }
            }
            Label {
                x: 34
                y: 7
                width: parent.width - x - actions.width - 12
                text: file.f.isNew ? qsTr("%1, now required").arg(file.f.title) : file.f.title
                role: "strong"
                color: file.f.state === "cancelled" ? Theme.textDim : Theme.text
            }
            Label {
                id: told
                x: 34
                y: 26
                wrapMode: file.bad ? Text.WordWrap : Text.NoWrap
                maximumLineCount: file.bad ? 3 : 1
                width: parent.width - x - actions.width - 12
                role: "small"
                tabular: true
                color: file.bad ? Theme.danger : Theme.textDim
                text: {
                    const f = file.f
                    const versions = f.isNew ? f.to : qsTr("%1 to %2").arg(f.from).arg(f.to)
                    switch (f.state) {
                    case "fetching": return qsTr("%1 of %2").arg(files.sizeText(f.received)).arg(files.sizeText(f.size))
                    case "queued": return versions + "  /  " + qsTr("Queued")
                    case "paused": return versions + "  /  " + qsTr("Paused")
                    case "staged": return versions + "  /  " + (f.fromPool ? qsTr("Already on this PC, copied over") : qsTr("Downloaded and checked"))
                    case "placing": return qsTr("Installing")
                    case "done": return versions + "  /  " + (f.fromPool ? qsTr("Installed, copied from this PC") : qsTr("Installed"))
                    case "cancelled": return versions + "  /  " + qsTr("Skipped, not changed")
                    case "browser":
                    case "failed": return f.problem === "offline" && f.retryIn > 0 ? versions + "  /  " + qsTr("Waiting for internet") : f.problemText + ". " + f.fix + (f.retryIn > 0 ? " " + qsTr("(in %1 s)").arg(f.retryIn) : "")
                    }
                    return versions
                }
            }
            Rectangle {
                visible: file.f.state === "fetching"
                x: 34
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 5
                width: parent.width - 34 - actions.width - 12
                height: 3
                radius: 1.5
                color: Theme.line

                Rectangle {
                    width: file.f.size > 0 ? parent.width * Math.min(1, file.f.received / file.f.size) : 0
                    height: parent.height
                    radius: 1.5
                    color: Theme.accent
                }
            }

            Row {
                id: actions
                anchors.right: parent.right
                anchors.rightMargin: 4
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2

                Button {
                    visible: file.bad || file.f.state === "browser" || file.f.state === "cancelled"
                    size: "sm"
                    iconName: file.f.state === "browser" ? "external-link" : file.f.problem === "withdrawn" ? "refresh-cw" : "rotate-ccw"
                    text: file.f.state === "cancelled" ? qsTr("Download anyway") : file.f.fixLabel
                    onClicked: {
                        if (file.f.state === "browser")
                            App.openExternal(file.f.url)
                        else
                            Updates.retryFile(files.job, file.f.key)
                    }
                }
                IconButton {
                    visible: file.f.state === "fetching" || file.f.state === "queued"
                    extent: 28
                    iconSize: 14
                    iconName: "pause"
                    tip: qsTr("Pause this one")
                    onClicked: Updates.pauseFile(files.job, file.f.key)
                }
                IconButton {
                    visible: file.f.state === "paused"
                    extent: 28
                    iconSize: 14
                    iconName: "play"
                    tip: qsTr("Resume this one")
                    onClicked: Updates.resumeFile(files.job, file.f.key)
                }
                IconButton {
                    visible: file.f.state === "fetching" || file.f.state === "queued" || file.f.state === "paused" || file.f.state === "browser" || file.bad
                    extent: 28
                    iconSize: 14
                    iconName: "x"
                    tip: qsTr("Skip this one")
                    onClicked: Updates.cancelFile(files.job, file.f.key)
                }
            }
        }
    }
}
