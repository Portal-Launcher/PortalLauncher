import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social
import "../Format.js" as Format

// Step two: the upload, as it happens. Overall and per file, how fast, how
// long is left, and a way out. A failure keeps what is already up.
Item {
    id: step

    readonly property var job: Sharing.job
    readonly property bool failed: job.phase === "failed"
    readonly property real rowHeight: 38

    signal cancelled()

    // Scrolls so that this file is the last whole row in view. Rows stay on
    // the grid, so the list never rests with a row cut in half.
    function reveal(index, animate) {
        const rows = Math.max(1, Math.floor((files.height - files.topMargin - files.bottomMargin) / rowHeight))
        const first = Math.max(0, Math.min(files.count - rows, index - (rows - 1)))
        const target = first * rowHeight - files.topMargin
        scrollTo.stop()
        if (animate && !Theme.reduceMotion) {
            scrollTo.to = target
            scrollTo.restart()
        } else {
            files.contentY = target
        }
    }

    // Overall
    Item {
        id: overall
        width: parent.width
        height: 78

        Label {
            id: headline
            anchors.left: parent.left
            anchors.right: percent.left
            anchors.rightMargin: 12
            text: step.job.phase === "packing" ? qsTr("Getting files ready")
                : step.job.phase === "linking" || step.job.phase === "done" ? qsTr("Creating the invite link")
                : step.failed ? qsTr("Upload stopped")
                : step.job.phase === "cancelled" ? qsTr("Upload cancelled")
                : Format.count(step.job.fileCount, qsTr("Uploading 1 file"), qsTr("Uploading %1 files"))
            role: "heading"
            color: step.failed ? Theme.danger : Theme.text
        }
        Label {
            id: percent
            anchors.right: parent.right
            anchors.baseline: headline.baseline
            text: Math.round(step.job.progress * 100) + "%"
            role: "heading"
            tabular: true
            color: step.failed ? Theme.textMuted : Theme.text
        }

        ProgressBar {
            id: bar
            objectName: "shareUploadBar"
            y: 38
            width: parent.width
            height: 6
            value: step.job.progress
            indeterminate: step.job.phase === "packing"
            tone: step.failed ? Theme.danger : Theme.accent
        }

        Label {
            y: 54
            text: qsTr("%1 of %2").arg(Social.bytes(step.job.sent)).arg(Social.bytes(step.job.total)) + "  /  " + qsTr("%1 of %2 files").arg(step.job.doneCount).arg(step.job.fileCount)
            role: "small"
            tabular: true
            color: Theme.textMuted
        }
        Label {
            visible: step.job.phase === "uploading"
            anchors.right: parent.right
            y: 54
            text: Social.speed(step.job.speed) + "  /  " + Social.timeLeft(step.job.secondsLeft)
            role: "small"
            tabular: true
            color: Theme.textMuted
        }
    }

    // What went wrong, and that nothing is lost
    Rectangle {
        id: trouble
        visible: step.failed
        anchors.top: overall.bottom
        anchors.topMargin: 8
        width: parent.width
        height: visible ? troubleText.height + 28 : 0
        radius: Theme.radiusLg
        color: Theme.alpha(Theme.danger, 0.1)
        border.width: 1
        border.color: Theme.alpha(Theme.danger, 0.4)

        Icon {
            x: 14
            y: 15
            name: "circle-alert"
            size: 17
            color: Theme.danger
        }
        Column {
            id: troubleText
            x: 42
            y: 14
            width: parent.width - 42 - retry.width - 28
            spacing: 3

            Label {
                width: parent.width
                text: step.job.error
                role: "strong"
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Label {
                width: parent.width
                text: step.job.doneCount === 0 ? qsTr("Nothing was lost. Retry starts this file again.")
                    : Format.count(step.job.doneCount, qsTr("1 file is already up and stays there. Retry carries on from where it stopped."), qsTr("%1 files are already up and stay there. Retry carries on from where it stopped."))
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.25
            }
        }
        Button {
            id: retry
            objectName: "shareRetry"
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            variant: "primary"
            iconName: "rotate-cw"
            text: qsTr("Retry")
            onClicked: Sharing.retry()
        }
    }

    // Files. The frame is as tall as a whole number of rows fits, so the last
    // row is never cut off; the scrollbar shows when there are more.
    Rectangle {
        id: frame

        readonly property real edge: (trouble.visible ? trouble.y + trouble.height : overall.height) + 14
        readonly property real room: footer.y - 16 - edge
        readonly property real chrome: files.topMargin + files.bottomMargin + 2

        y: edge
        width: parent.width
        height: Math.max(step.rowHeight * 3 + chrome, Math.floor((room - chrome) / step.rowHeight) * step.rowHeight + chrome)
        radius: Theme.radiusLg
        color: Theme.window
        border.width: 1
        border.color: Theme.line

        ListView {
            id: files
            objectName: "shareUploadList"
            anchors.fill: parent
            anchors.margins: 1
            clip: true
            topMargin: 4
            bottomMargin: 4
            model: step.job.files
            boundsBehavior: Flickable.StopAtBounds
            reuseItems: true

            SmoothWheel {
                flickable: files
            }

            ScrollBar.vertical: ScrollBar {
                persistent: true
            }

            NumberAnimation {
                id: scrollTo
                target: files
                property: "contentY"
                duration: Theme.normal
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.emphasized
            }

            // Keep the file that is being sent in view, and the one that failed.
            Connections {
                target: step.job
                function onFileIndexChanged() {
                    if (!files.moving && step.job.phase === "uploading")
                        step.reveal(step.job.fileIndex + 1, true)
                }
                function onPhaseChanged() {
                    const phase = step.job.phase
                    if (phase === "failed")
                        Qt.callLater(() => step.reveal(step.job.fileIndex, false))
                    else if (phase === "uploading")
                        Qt.callLater(() => step.reveal(step.job.fileIndex + 1, false))
                }
            }

            delegate: Item {
                id: file

                required property int index
                required property string name
                required property double size
                required property double sent
                required property string status

                width: files.width
                height: step.rowHeight

                Accessible.role: Accessible.ListItem
                Accessible.name: name

                Item {
                    x: 12
                    width: 18
                    height: parent.height

                    Icon {
                        anchors.centerIn: parent
                        visible: file.status === "done" || file.status === "failed"
                        name: file.status === "done" ? "check" : "circle-alert"
                        size: 15
                        color: file.status === "done" ? Theme.positive : Theme.danger
                    }
                    Loader {
                        anchors.centerIn: parent
                        active: file.status === "sending"
                        sourceComponent: Spinner {
                            size: 14
                        }
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        visible: file.status === "waiting"
                        width: 5
                        height: 5
                        radius: 2.5
                        color: Theme.textDisabled
                    }
                }
                Label {
                    x: 40
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 40 - 190
                    text: file.name
                    font.family: Theme.fontMono
                    font.pixelSize: 12
                    color: file.status === "waiting" ? Theme.textDim : file.status === "failed" ? Theme.danger : Theme.text
                }
                Label {
                    anchors.right: parent.right
                    anchors.rightMargin: 22
                    anchors.verticalCenter: parent.verticalCenter
                    text: file.status === "sending" ? qsTr("%1 of %2").arg(Social.bytes(file.sent)).arg(Social.bytes(file.size))
                        : file.status === "failed" ? qsTr("Stopped") : Social.bytes(file.size)
                    role: "small"
                    tabular: true
                    color: file.status === "sending" ? Theme.text : file.status === "failed" ? Theme.danger : Theme.textDim
                }
                Rectangle {
                    visible: file.status === "sending"
                    x: 40
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 3
                    width: (parent.width - 62) * (file.size > 0 ? file.sent / file.size : 0)
                    height: 2
                    radius: 1
                    color: Theme.accent
                }
            }
        }
    }

    Item {
        id: footer
        anchors.bottom: parent.bottom
        width: parent.width
        height: Theme.controlHeight

        Label {
            anchors.left: parent.left
            anchors.right: cancel.left
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            text: step.failed ? qsTr("Nothing is shared until the upload finishes.") : qsTr("You can close this window. The upload carries on.")
            role: "small"
            color: Theme.textMuted
        }
        Button {
            id: cancel
            objectName: "shareCancelUpload"
            anchors.right: parent.right
            text: qsTr("Cancel upload")
            enabled: step.job.phase !== "linking" && step.job.phase !== "done"
            onClicked: step.cancelled()
        }
    }
}
