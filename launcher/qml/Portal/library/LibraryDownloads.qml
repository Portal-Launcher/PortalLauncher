import QtQuick
import Portal
import Portal.Backend
import "../discover/DiscoverUtil.js" as Util

// Discover owns the jobs. Once an install finishes, the instance takes its place.
ListView {
    id: packs
    objectName: "libraryPackDownloads"
    required property real availableHeight
    signal filesNeeded(var job)

    model: Discover.queue.filter(j => j && j.kind === "install" && j.type === "modpack" && j.phase !== "done")
    height: count ? Math.min(count * 72, Math.max(72, Math.floor(availableHeight / 288) * 72)) : 0
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    delegate: Item {
        id: row
        required property var modelData
        required property int index
        readonly property var job: modelData
        readonly property bool failed: !!job && job.phase === "failed"
        readonly property bool blocked: !!job && job.phase === "blocked"
        readonly property bool working: !!job && job.phase === "working" && job.waitingFor !== "internet"
        readonly property string status: {
            if (!job) return ""
            if (failed) return job.error || qsTr("Install failed")
            if (blocked) return qsTr("Some files need to be downloaded in your browser")
            if (job.waitingFor === "internet") return qsTr("Waiting for an internet connection")
            if (!working) return qsTr("Queued")
            return Util.stageTitle(job.stage) || qsTr("Downloading")
        }

        width: packs.width
        height: 72
        Accessible.role: Accessible.ListItem
        Accessible.name: job ? job.title + ", " + status + " " + percent.text : ""

        DiscoverIcon {
            x: 0
            y: 16
            size: 40
            source: row.job ? row.job.icon : ""
            name: row.job ? row.job.title : ""
        }
        Label {
            x: 52
            y: 12
            width: Math.max(0, percent.x - x - 8)
            role: "strong"
            text: row.job ? row.job.title : ""
        }
        Label {
            id: percent
            anchors.right: actions.left
            anchors.rightMargin: 14
            y: 13
            role: "small"
            tabular: true
            color: Theme.textMuted
            text: row.working && row.job.progress > 0 ? qsTr("%1%").arg(Math.round(row.job.progress * 100)) : ""
        }
        Label {
            id: detail
            x: 52
            y: 33
            width: Math.max(0, actions.x - x - 14)
            text: row.status
            role: "small"
            color: row.failed ? Theme.danger : Theme.textMuted
        }
        ProgressBar {
            x: detail.x
            y: 56
            width: detail.width
            visible: row.working
            value: row.job ? row.job.progress : 0
            indeterminate: visible && value <= 0
        }
        Row {
            id: actions
            anchors.right: parent.right
            anchors.rightMargin: packs.count * 72 > packs.height ? 12 : 0
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

            Button {
                visible: row.failed || row.blocked
                size: "sm"
                iconName: row.failed ? "rotate-ccw" : "external-link"
                text: row.failed ? qsTr("Try again") : qsTr("Get files")
                onClicked: row.failed ? Discover.retry(row.job) : packs.filesNeeded(row.job)
            }
            IconButton {
                objectName: "libraryDownloadStop" + row.index
                anchors.verticalCenter: parent.verticalCenter
                extent: 28
                iconName: "x"
                iconSize: 14
                tip: row.failed ? qsTr("Dismiss") : qsTr("Cancel download")
                onClicked: row.failed ? Discover.dismiss(row.job) : Discover.cancel(row.job)
            }
        }
    }
}
