import QtQuick
import Portal
import Portal.Backend
import "DiscoverUtil.js" as Util

// An install that stopped because some files cannot be downloaded by other
// launchers. Says which files, opens each download page, watches the downloads
// folder, and lets the install carry on by itself when the required ones are
// there.
Dialog {
    id: dialog

    property var job: null
    // File ids whose download page has been opened from this dialog.
    property var visited: ({})

    readonly property var files: job ? job.manual : []
    readonly property int mustHave: files.filter(f => !f.optional && f.state !== "skipped").length
    readonly property int have: files.filter(f => !f.optional && f.state === "found").length
    // The file to deal with next gets the one violet button.
    readonly property int nextIndex: files.findIndex(f => !f.optional && f.state === "needed")
    readonly property bool resumed: job !== null && job.phase !== "blocked"
    readonly property string source: job && job.source === "curseforge" ? "CurseForge" : "the site"

    function openFor(target) {
        job = target
        visited = ({})
        open()
    }

    function visit(file) {
        const next = Object.assign({}, visited)
        next[file.id] = true
        visited = next
        App.openExternal(file.url)
    }

    // Once the install has carried on there is nothing left to do here.
    onResumedChanged: if (resumed && visible) closeTimer.restart()
    Timer {
        id: closeTimer
        interval: 1400
        onTriggered: dialog.close()
    }

    width: Math.min(680, parent ? parent.width - 48 : 680)
    title: resumed ? qsTr("Carrying on") : qsTr("Download %1 by hand").arg(job && qsTr("%Ln files", "", mustHave))
    subtitle: {
        if (!job)
            return ""
        if (resumed)
            return qsTr("Every file is here. %1 is installing.").arg(job.title)
        return qsTr("The authors of %1 don't allow other launchers to download these from %2. Open each page, download the file, and Portal picks it up from your Downloads folder.").arg(job.title).arg(source)
    }

    // The watched folder
    Rectangle {
        width: parent.width
        height: 44
        radius: Theme.radius
        color: Theme.raised
        border.width: 1
        border.color: Theme.line

        Rectangle {
            id: dot
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            width: 8
            height: width
            radius: width / 2
            color: dialog.resumed ? Theme.positive : Theme.warning

            SequentialAnimation on opacity {
                running: !dialog.resumed && dialog.visible && !Theme.reduceMotion
                loops: Animation.Infinite
                OpacityAnimator { from: 1; to: 0.35; duration: Theme.pulse / 2; easing.type: Easing.InOutSine }
                OpacityAnimator { from: 0.35; to: 1; duration: Theme.pulse / 2; easing.type: Easing.InOutSine }
            }
        }
        Label {
            id: watching
            x: 32
            anchors.verticalCenter: parent.verticalCenter
            text: dialog.resumed ? qsTr("Done watching") : qsTr("Watching")
            role: "strong"
        }
        Label {
            anchors.left: watching.right
            anchors.leftMargin: 10
            anchors.right: recheck.left
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            text: Discover.downloadsFolder
            role: "small"
            color: Theme.textMuted
            elide: Text.ElideMiddle
        }
        Button {
            id: recheck
            visible: !dialog.resumed
            objectName: "blockedRecheck"
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            size: "sm"
            variant: "ghost"
            iconName: "refresh-cw"
            text: qsTr("Check now")
            onClicked: Discover.rescan(dialog.job)
        }
    }

    // One row per file
    Column {
        width: parent.width
        spacing: 8

        Repeater {
            model: dialog.files

            Rectangle {
                id: entry

                required property var modelData
                required property int index

                readonly property var file: modelData
                readonly property bool found: file.state === "found"
                readonly property bool skipped: file.state === "skipped"
                readonly property bool seen: dialog.visited[file.id] === true

                objectName: "blockedFile" + index
                width: parent.width
                height: 64
                radius: Theme.radius
                color: found ? Theme.alpha(Theme.positive, 0.07) : Theme.surface
                border.width: 1
                border.color: found ? Theme.alpha(Theme.positive, 0.35) : Theme.line
                opacity: skipped ? 0.6 : 1

                Behavior on color {
                    ColorAnimation { duration: Theme.fast }
                }

                Accessible.role: Accessible.ListItem
                Accessible.name: file.title
                Accessible.description: found ? qsTr("Found in Downloads") : skipped ? qsTr("Skipped") : file.optional ? qsTr("Optional") : qsTr("Required")

                Rectangle {
                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    width: 36
                    height: 36
                    radius: 9
                    color: Theme.sunken

                    Icon {
                        anchors.centerIn: parent
                        name: entry.found ? "circle-check" : "file-down"
                        size: 18
                        color: entry.found ? Theme.positive : Theme.textMuted
                    }
                }
                Label {
                    x: 60
                    y: 12
                    width: parent.width - x - side.width - 24
                    text: entry.file.title
                    role: "strong"
                    font.weight: Font.DemiBold
                }
                Row {
                    x: 60
                    y: 34
                    width: parent.width - x - side.width - 24
                    spacing: 8

                    Label {
                        id: fileName
                        width: Math.min(implicitWidth, parent.width - tag.width - sizeText.width - 20)
                        text: entry.file.name
                        role: "small"
                        color: Theme.textDim
                        elide: Text.ElideMiddle
                    }
                    Label {
                        id: sizeText
                        text: Util.fileSize(entry.file.size)
                        role: "small"
                        tabular: true
                        color: Theme.textDim
                    }
                    Label {
                        id: tag
                        text: entry.file.optional ? qsTr("Optional") : qsTr("Required")
                        role: "meta"
                        color: entry.file.optional ? Theme.textDim : Theme.warning
                        anchors.verticalCenter: sizeText.verticalCenter
                    }
                }

                Row {
                    id: side
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    Label {
                        visible: entry.found
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Found in Downloads")
                        role: "strong"
                        color: Theme.positive
                    }
                    Label {
                        visible: entry.skipped
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Skipped")
                        role: "strong"
                        color: Theme.textMuted
                    }
                    Row {
                        visible: !entry.found && !entry.skipped && entry.seen
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8

                        Spinner {
                            size: 14
                            running: parent.visible && dialog.visible
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            text: qsTr("Waiting for the download")
                            role: "small"
                            color: Theme.textMuted
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                    Button {
                        objectName: "blockedSkip" + entry.index
                        visible: entry.file.optional && !entry.found && !entry.skipped
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        variant: "ghost"
                        text: qsTr("Skip")
                        onClicked: Discover.skipFile(dialog.job, entry.file.id)
                    }
                    Button {
                        objectName: "blockedOpen" + entry.index
                        visible: !entry.found && !entry.skipped
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        variant: entry.index === dialog.nextIndex && !entry.seen ? "primary" : "secondary"
                        iconName: "external-link"
                        text: entry.seen ? qsTr("Open again") : qsTr("Open download page")
                        tip: entry.file.url
                        onClicked: dialog.visit(entry.file)
                    }
                }
            }
        }
    }

    Label {
        visible: !dialog.resumed
        width: parent.width
        text: dialog.have === dialog.mustHave ? "" : qsTr("%1 of %2 required files found. The install carries on by itself once they are all here.").arg(dialog.have).arg(dialog.mustHave)
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }

    actions: [
        Button {
            objectName: "blockedGuide"
            visible: !dialog.resumed
            variant: "ghost"
            text: qsTr("How this works")
            Accessible.name: qsTr("How downloading by hand works, opens in your browser")
            onClicked: Guides.open("download-by-hand")
        },
        Button {
            objectName: "blockedCancel"
            visible: !dialog.resumed
            text: qsTr("Cancel the install")
            onClicked: {
                Discover.cancel(dialog.job)
                dialog.close()
            }
        },
        Button {
            objectName: "blockedLater"
            variant: dialog.resumed ? "primary" : "secondary"
            text: dialog.resumed ? qsTr("Close") : qsTr("Wait in the background")
            onClicked: dialog.close()
        }
    ]
}
