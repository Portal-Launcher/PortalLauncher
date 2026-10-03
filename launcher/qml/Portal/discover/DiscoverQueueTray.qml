import QtQuick
import QtQuick.Effects
import Portal
import Portal.Backend

// The install queue, docked at the bottom of Discover. Collapsed it is one
// line that says what is happening; opened it lists every job. Installs keep
// running while you browse, and you can keep adding to it.
Item {
    id: tray
    objectName: "discoverQueue"

    required property Item host
    property bool expanded: false

    signal projectRequested(string projectId)
    signal instanceRequested(string instanceId)
    signal manualRequested(var job)

    readonly property var jobs: Discover.queue
    readonly property var working: Discover.workingJob
    readonly property int waiting: Math.max(0, Discover.activeCount - (working ? 1 : 0))
    readonly property real listHeight: Math.min(jobs.length, 5) * 52
    readonly property var stuck: jobs.find(j => j.phase === "blocked") || null
    readonly property string headline: {
        if (working)
            return working.kind === "update" ? qsTr("Updating %1").arg(working.title) : working.kind === "rollback" ? qsTr("Rolling back %1").arg(working.title) : qsTr("Installing %1").arg(working.title)
        if (Discover.activeCount > 0)
            return qsTr("Waiting to install")
        if (stuck)
            return qsTr("%1 needs files").arg(stuck.title)
        if (Discover.failedCount > 0)
            return Discover.failedCount === 1 ? qsTr("1 install failed") : qsTr("%1 installs failed").arg(Discover.failedCount)
        return Discover.doneCount === 1 ? qsTr("1 install finished") : qsTr("%1 installs finished").arg(Discover.doneCount)
    }
    readonly property string detail: {
        if (working) {
            const bits = [working.stage, qsTr("%1%").arg(Math.round(working.progress * 100))]
            if (waiting > 0)
                bits.push(waiting === 1 ? qsTr("1 more waiting") : qsTr("%1 more waiting").arg(waiting))
            return bits.join("  /  ")
        }
        if (stuck && Discover.activeCount === 0)
            return qsTr("Download them in your browser to carry on")
        if (Discover.failedCount > 0 && Discover.doneCount > 0)
            return Discover.doneCount === 1 ? qsTr("1 other finished") : qsTr("%1 others finished").arg(Discover.doneCount)
        return ""
    }

    visible: jobs.length > 0
    width: Math.min(440, host.width - 56)
    height: 52 + (expanded ? listHeight + 9 : 0)

    onVisibleChanged: if (!visible) expanded = false

    Behavior on height {
        NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }

    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Install queue")

    RectangularShadow {
        anchors.fill: panel
        offset.y: 12
        radius: panel.radius
        blur: 34
        color: Qt.rgba(0, 0, 0, Theme.dark ? 0.55 : 0.22)
    }
    Rectangle {
        id: panel
        anchors.fill: parent
        radius: 14
        color: Theme.raised
        border.width: 1
        border.color: Theme.lineStrong
        clip: true

        // Blocks clicks from reaching the results underneath.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onWheel: wheel => wheel.accepted = true
        }

        ListView {
            id: list
            x: 6
            y: 6
            width: parent.width - 12
            height: tray.listHeight
            visible: tray.height > 60
            clip: true
            model: tray.jobs
            boundsBehavior: Flickable.StopAtBounds

            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: entry

                required property var modelData

                readonly property var job: modelData
                readonly property bool failed: job.phase === "failed"
                readonly property bool done: job.phase === "done"
                readonly property bool blocked: job.phase === "blocked"

                width: list.width
                height: 52

                Accessible.role: Accessible.ListItem
                Accessible.name: job.title + ", " + job.stage

                HoverHandler {
                    id: entryHover
                }
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 1
                    radius: Theme.radius
                    color: entryHover.hovered ? Theme.hover : "transparent"
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: entry.blocked ? tray.manualRequested(entry.job) : entry.done && entry.job.type === "modpack" && entry.job.kind === "install" ? tray.instanceRequested(entry.job.instanceId) : tray.projectRequested(entry.job.projectId)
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
                        if (j.kind === "update")
                            return entry.done ? qsTr("Now on %1").arg(j.versionNumber) : qsTr("%1 to %2").arg(j.fromVersion).arg(j.versionNumber)
                        if (j.kind === "rollback")
                            return entry.done ? qsTr("Back on %1").arg(j.versionNumber) : qsTr("Back to %1").arg(j.versionNumber)
                        if (entry.blocked) {
                            const left = j.manual.filter(f => !f.optional && f.state === "needed").length
                            return left === 1 ? qsTr("1 file to download by hand") : qsTr("%1 files to download by hand").arg(left)
                        }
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
                        name: "circle-check"
                        size: 16
                        color: Theme.positive
                    }
                    Button {
                        visible: entry.failed
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        iconName: "rotate-ccw"
                        text: qsTr("Retry")
                        onClicked: Discover.retry(entry.job)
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
                        onClicked: entry.done || entry.failed ? Discover.dismiss(entry.job) : Discover.cancel(entry.job)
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

        Rectangle {
            visible: list.visible
            y: parent.height - 53
            width: parent.width
            height: 1
            color: Theme.line
        }

        // The one-line summary. Click it to open or close the list.
        Item {
            id: bar
            objectName: "discoverQueueBar"
            anchors.bottom: parent.bottom
            width: parent.width
            height: 52
            activeFocusOnTab: true

            Accessible.role: Accessible.Button
            Accessible.name: tray.headline
            Keys.onReturnPressed: tray.expanded = !tray.expanded
            Keys.onEnterPressed: tray.expanded = !tray.expanded
            Keys.onSpacePressed: tray.expanded = !tray.expanded

            HoverHandler {
                id: barHover
                cursorShape: Qt.PointingHandCursor
            }
            MouseArea {
                anchors.fill: parent
                onClicked: tray.expanded = !tray.expanded
            }
            FocusRing {
                anchors.margins: -1
                visible: bar.activeFocus
                ringRadius: 12
            }

            Item {
                x: 16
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
                x: 48
                y: tray.detail.length > 0 ? 9 : 17
                width: parent.width - x - tools.width - 20
                text: tray.headline
                role: "strong"
            }
            Label {
                visible: tray.detail.length > 0
                x: 48
                y: 28
                width: parent.width - x - tools.width - 20
                text: tray.detail
                role: "small"
                tabular: true
                color: Theme.textDim
            }

            Row {
                id: tools
                anchors.right: parent.right
                anchors.rightMargin: 10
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
                x: 14
                width: (parent.width - 28) * (tray.working ? tray.working.progress : 0)
                height: 2
                radius: 1
                color: Theme.accent
            }
        }
    }
}
