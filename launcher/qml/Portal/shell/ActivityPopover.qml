import QtQuick
import Portal
import Portal.Backend

// What the launcher is doing right now: its long jobs (installs, copies, exports,
// downloads, backups) with a way to stop or retry each, and the games that are running.
Popover {
    id: pop

    signal openInstance(var instance)
    signal navigate(string page, var args)

    readonly property bool hasJobs: Activity.count > 0
    readonly property bool hasGames: Library.running.length > 0

    title: qsTr("Activity")

    // Why it is slow or why it failed, when that is known: said once, not on every job.
    readonly property bool lineDown: Connection.offline || Connection.troubled
    readonly property bool lineNote: hasJobs && (lineDown ? Activity.failed + Activity.busy > 0 : (making || Connection.limit.length > 0) && Activity.busy > 0)
    // Nobody set a speed: they go slower for the game, and can be let go until it closes.
    readonly property bool making: Connection.makingWay && (Connection.fullSpeed || Connection.limit.length > 0)

    // One under the other: jobs and games are often there at the same time.
    Column {
        width: parent.width

        Item {
            id: line
            objectName: "activityLine"
            visible: pop.lineNote
            width: parent.width
            height: visible ? 40 : 0

            Icon {
                x: 16
                anchors.verticalCenter: parent.verticalCenter
                name: pop.lineDown ? "wifi-off" : "gauge"
                size: 14
                color: pop.lineDown ? Theme.warning : Theme.textDim
            }
            Label {
                x: 38
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - lineAct.width - 26
                text: Connection.offline ? qsTr("No internet connection") : pop.lineDown ? qsTr("The servers aren't responding") 
                    : !pop.making ? qsTr("Limited to %1").arg(Connection.limit) : Connection.fullSpeed ? qsTr("Full speed this time") : qsTr("Slower while you play")
                role: "small"
                color: pop.lineDown ? Theme.text : Theme.textMuted
                elide: Text.ElideRight
            }
            Button {
                id: lineAct
                objectName: "activityLineAction"
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                size: "sm"
                variant: pop.lineDown ? "secondary" : "ghost"
                text: pop.lineDown ? qsTr("Find out why") : !pop.making ? qsTr("Change") : Connection.fullSpeed ? qsTr("Slow down again") : qsTr("Full speed this time")
                onClicked: {
                    if (!pop.lineDown && pop.making) {
                        Connection.fullSpeed = !Connection.fullSpeed
                        return
                    }
                    pop.close()
                    if (pop.lineDown)
                        Connection.check()
                    pop.navigate("settings", { section: "network" })
                }
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
            }
        }

        ListView {
            id: jobs
            objectName: "activityJobs"
            visible: pop.hasJobs
            width: parent.width
            height: Math.min(contentHeight + topMargin + bottomMargin, 300)
            topMargin: 4
            bottomMargin: 4
            clip: true
            interactive: contentHeight + topMargin + bottomMargin > height
            // Only read while the popover is open.
            model: pop.visible ? Activity : null

            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: job

                required property string jobId
                required property string title
                required property string detail
                required property real progress
                required property string jobState
                required property bool canCancel
                required property bool canRetry
                required property bool canOpen
                required property string instanceId

                readonly property bool failed: jobState === "failed"
                readonly property bool working: jobState === "running" || jobState === "queued"
                readonly property string said: jobState === "queued" ? qsTr("Queued")
                                              : jobState === "done" ? (detail.length > 0 ? detail : qsTr("Done"))
                                              : detail.length > 0 ? detail
                                              : qsTr("Working")

                width: jobs.width
                height: 64

                activeFocusOnTab: true
                Accessible.role: Accessible.ListItem
                Accessible.name: qsTr("%1, %2").arg(title).arg(said)

                FocusRing {
                    visible: job.activeFocus
                    ringRadius: Theme.radius
                }

                Column {
                    x: 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - actions.width - 20
                    spacing: 4

                    Label {
                        width: parent.width
                        text: job.title
                        role: "strong"
                        elide: Text.ElideRight
                    }
                    Row {
                        width: parent.width
                        spacing: 6
                        Label {
                            width: parent.width
                            text: job.said
                            role: "small"
                            color: job.failed ? Theme.danger : Theme.textMuted
                            elide: Text.ElideRight
                        }
                    }
                    ProgressBar {
                        visible: job.working
                        width: parent.width
                        implicitHeight: 3
                        height: 3
                        indeterminate: job.jobState === "queued" || job.progress < 0
                        value: Math.max(0, job.progress)
                    }
                }
                Row {
                    id: actions
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    IconButton {
                        visible: job.canRetry
                        objectName: "activityRetry"
                        extent: 30
                        iconName: "rotate-ccw"
                        iconSize: 14
                        tip: qsTr("Try again")
                        onClicked: Activity.retry(job.jobId)
                    }
                    IconButton {
                        visible: job.canOpen
                        extent: 30
                        iconName: "external-link"
                        iconSize: 14
                        tip: qsTr("Open")
                        onClicked: {
                            const instance = Library.byId(job.instanceId)
                            if (instance !== null) {
                                pop.close()
                                pop.openInstance(instance)
                            }
                        }
                    }
                    IconButton {
                        visible: job.canCancel
                        objectName: "activityStop"
                        extent: 30
                        iconName: "stop"
                        iconSize: 14
                        tip: qsTr("Stop")
                        onClicked: Activity.cancel(job.jobId)
                    }
                    IconButton {
                        visible: !job.working
                        extent: 30
                        iconName: "x"
                        iconSize: 14
                        tip: qsTr("Dismiss")
                        onClicked: Activity.dismiss(job.jobId)
                    }
                }
            }
        }

        Rectangle {
            visible: pop.hasJobs && pop.hasGames
            x: 16
            width: parent.width - 32
            height: 1
            color: Theme.line
        }

        ListView {
            id: games
            visible: pop.hasGames
            width: parent.width
            height: Math.min(contentHeight + topMargin + bottomMargin, 220)
            topMargin: 4
            bottomMargin: 4
            clip: true
            interactive: contentHeight + topMargin + bottomMargin > height
            model: pop.visible ? Library.running : []

            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: row

                required property var modelData

                readonly property bool starting: modelData.launching && !modelData.running
                readonly property bool aside: modelData.asideState === "aside"

                width: games.width
                height: 60

                activeFocusOnTab: true

                Accessible.role: Accessible.ListItem
                Accessible.name: qsTr("%1, %2").arg(modelData.name).arg(starting ? modelData.stage : aside ? qsTr("Set aside") : qsTr("Playing"))
                Accessible.onPressAction: row.open()

                function open() {
                    pop.close()
                    pop.openInstance(row.modelData)
                }
                Keys.onReturnPressed: row.open()
                Keys.onEnterPressed: row.open()
                Keys.onSpacePressed: row.open()

                HoverHandler {
                    id: hover
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    onTapped: row.open()
                }
                FocusRing {
                    visible: row.activeFocus
                    ringRadius: Theme.radius
                }

                Rectangle {
                    x: 6
                    width: parent.width - 12
                    height: parent.height
                    radius: Theme.radius
                    color: hover.hovered ? Theme.hover : "transparent"
                }
                Rectangle {
                    x: 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: 32
                    height: 32
                    radius: 8
                    color: Theme.sunken

                    Image {
                        anchors.fill: parent
                        anchors.margins: 4
                        source: row.modelData.icon
                        sourceSize: Qt.size(64, 64)
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                    }
                }
                Column {
                    x: 60
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 60
                    spacing: 3

                    Label {
                        width: parent.width
                        text: row.modelData.name
                        role: "strong"
                    }
                    Row {
                        spacing: 6
                        Label {
                            text: row.starting ? row.modelData.stage : row.aside ? qsTr("Set aside") : qsTr("Playing")
                            role: "small"
                            color: Theme.textMuted
                        }
                    }
                    ProgressBar {
                        visible: row.starting
                        width: parent.width
                        implicitHeight: 3
                        height: 3
                        value: row.modelData.progress
                    }
                }
                IconButton {
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    extent: 30
                    iconName: row.aside ? "play" : "stop"
                    iconSize: 14
                    tip: row.aside ? qsTr("Continue") : qsTr("Stop")
                    onClicked: row.aside ? Library.press(row.modelData) : Library.stop(row.modelData)
                }
            }
        }

        // Only when there is truly nothing: no job queued, running or failed, and no game.
        Item {
            visible: !pop.hasJobs && !pop.hasGames
            width: parent.width
            height: 92

            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 28
                text: qsTr("Nothing running")
                role: "strong"
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 50
                text: qsTr("Installs, copies, exports and games show up here.")
                role: "small"
                color: Theme.textDim
            }
        }
    }
}
