import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "Units.js" as Units

// What the launcher found in other launchers on this PC, and one button to
// bring it over. Launchers are rows; opening one lists its instances.
SetupStep {
    id: step

    property var expanded: ({})    // launcherId -> true

    readonly property string phase: Setup.importState
    readonly property bool found: Setup.launchers.length > 0
    readonly property int chosen: Setup.selectedCount
    readonly property var rows: {
        const out = []
        for (const l of Setup.launchers) {
            out.push({ kind: "launcher", launcher: l, item: null })
            if (expanded[l.launcherId]) {
                for (const c of l.instances)
                    out.push({ kind: "instance", launcher: l, item: c })
            }
        }
        return out
    }

    title: qsTr("Bring your things")
    lead: found ? qsTr("Portal looked on this PC and found %1 in %2. Choose what comes along.")
                    .arg(Format.count(Setup.candidateCount, qsTr("1 instance"), qsTr("%1 instances")))
                    .arg(Format.count(Setup.launchers.length, qsTr("1 other launcher"), qsTr("%1 other launchers")))
                : qsTr("Portal looked for other launchers on this PC and found none, so there is nothing to bring in.")
    primaryLabel: found && phase === "idle" && chosen > 0 ? Format.count(chosen, qsTr("Bring in 1 instance"), qsTr("Bring in %1 instances")) : qsTr("Continue")
    primaryIcon: found && phase === "idle" && chosen > 0 ? "download" : ""
    secondaryLabel: !found ? "" : phase === "idle" && chosen > 0 ? qsTr("Skip this") : phase === "running" ? qsTr("Stop") : ""
    // Sized for the launchers collapsed, so opening one grows the list into the
    // room below instead of moving the heading. The note under the list is 36.
    bodyNatural: found ? Math.max(Setup.launchers.length * 56 + 12, summary.height) + 36 : nothing.height

    function primary() {
        if (found && phase === "idle" && chosen > 0)
            Setup.importSelected()
        else
            host.next()
    }

    function secondary() {
        if (phase === "running")
            Setup.cancelImport()
        else
            host.next()
    }

    function toggle(launcher) {
        const next = Object.assign({}, expanded)
        next[launcher.launcherId] = !next[launcher.launcherId]
        // the rows are rebuilt, so put the view back where it was
        const at = list.contentY
        expanded = next
        list.contentY = Math.max(0, Math.min(at, list.contentHeight - list.height))
    }

    // Nothing found: the lead says so; this only shows where it looked.
    Column {
        id: nothing
        visible: !step.found
        width: parent.width
        spacing: 14

        Label {
            width: parent.width
            text: qsTr("Looked for %1.").arg(Setup.notFound.join(", "))
            color: Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        Button {
            iconName: "folder-search"
            text: qsTr("Look in another folder")
            onClicked: Setup.lookElsewhere()
        }
    }

    Panel {
        id: listPanel
        visible: step.found
        width: parent.width - summary.width - 20
        // As tall as the summary beside it, and taller when launchers are open,
        // down to the footer.
        height: Math.min(step.bandBottom - step.bodyTop - 36, Math.max(summary.height, list.contentHeight + 12))
        clip: true

        // A few dozen rows at most, and the two row kinds share nothing, so
        // delegates are not pooled here.
        ListView {
            id: list
            objectName: "importList"
            anchors.fill: parent
            anchors.margins: 6
            clip: true
            model: step.rows
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: false

            SmoothWheel {
                flickable: list
            }

            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: row

                required property var modelData
                required property int index

                readonly property bool isLauncher: modelData.kind === "launcher"
                readonly property var launcher: modelData.launcher
                readonly property var candidate: modelData.item

                width: list.width
                height: isLauncher ? (headLoader.item ? headLoader.item.need : 56) : (lineLoader.item ? lineLoader.item.need : 40)

                Loader {
                    id: headLoader
                    anchors.fill: parent
                    active: row.isLauncher
                    sourceComponent: Item {
                        id: head

                        readonly property bool open: step.expanded[row.launcher.launcherId] === true
                        readonly property int total: row.launcher.instances.length
                        // taller than 56 when the folder path needs a second line
                        readonly property real need: Math.max(56, headText.height + 22)

                        Accessible.role: Accessible.ListItem
                        Accessible.name: qsTr("%1, %2").arg(row.launcher.name).arg(Format.count(head.total, qsTr("1 instance"), qsTr("%1 instances")))

                        Rectangle {
                            anchors.fill: parent
                            anchors.topMargin: 1
                            anchors.bottomMargin: 1
                            radius: Theme.radius
                            color: headHover.hovered ? Theme.raised : "transparent"

                            Behavior on color {
                                ColorAnimation { duration: Theme.instant }
                            }
                        }
                        HoverHandler {
                            id: headHover
                            cursorShape: Qt.PointingHandCursor
                        }
                        TapHandler {
                            onTapped: step.toggle(row.launcher)
                        }

                        CheckBox {
                            id: all
                            objectName: "launcherCheck-" + row.launcher.launcherId
                            x: 12
                            anchors.verticalCenter: parent.verticalCenter
                            tristate: true
                            enabled: step.phase === "idle"
                            Accessible.name: qsTr("Bring everything from %1").arg(row.launcher.name)
                            nextCheckState: function() {
                                const want = row.launcher.selectedCount < head.total
                                Setup.setLauncherSelected(row.launcher, want)
                                return want ? Qt.Checked : Qt.Unchecked
                            }

                            Binding {
                                target: all
                                property: "checkState"
                                value: row.launcher.selectedCount === 0 ? Qt.Unchecked : row.launcher.selectedCount === head.total ? Qt.Checked : Qt.PartiallyChecked
                            }
                        }

                        Rectangle {
                            id: mark
                            x: 44
                            anchors.verticalCenter: parent.verticalCenter
                            width: 34
                            height: 34
                            radius: 9
                            color: Theme.mix(Theme.raised, row.launcher.tint, Theme.dark ? 0.16 : 0.22)

                            Label {
                                anchors.centerIn: parent
                                text: row.launcher.name.charAt(0)
                                role: "title"
                                color: Theme.dark ? Theme.mix(row.launcher.tint, Theme.text, 0.25) : Qt.darker(row.launcher.tint, 1.9)
                            }
                        }

                        Column {
                            id: headText
                            anchors.left: mark.right
                            anchors.leftMargin: 12
                            anchors.right: figures.left
                            anchors.rightMargin: 16
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 1

                            Label {
                                width: parent.width
                                text: row.launcher.name
                                role: "strong"
                                font.weight: Font.DemiBold
                                wrapMode: Text.WordWrap
                                elide: Text.ElideNone
                            }
                            Label {
                                width: parent.width
                                // a path may break after any backslash
                                text: row.launcher.folder.replace(/\\/g, "\\​")
                                role: "small"
                                color: Theme.textDim
                                wrapMode: Text.Wrap
                                elide: Text.ElideNone
                            }
                        }

                        Row {
                            id: figures
                            anchors.right: chevron.left
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 14

                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: step.phase !== "idle" && row.launcher.selectedCount > 0
                                text: qsTr("%1 of %2 done").arg(row.launcher.doneCount).arg(row.launcher.selectedCount)
                                role: "meta"
                                color: row.launcher.doneCount === row.launcher.selectedCount ? Theme.positive : Theme.accentText
                            }
                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: step.phase === "idle"
                                text: row.launcher.selectedCount === head.total ? Format.count(head.total, qsTr("1 instance"), qsTr("%1 instances"))
                                    : qsTr("%1 of %2").arg(row.launcher.selectedCount).arg(head.total)
                                role: "meta"
                                color: Theme.textMuted
                            }
                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 58
                                horizontalAlignment: Text.AlignRight
                                text: Units.bytes(row.launcher.totalBytes)
                                role: "meta"
                                color: Theme.textDim
                            }
                        }

                        IconButton {
                            id: chevron
                            objectName: "expand-" + row.launcher.launcherId
                            anchors.right: parent.right
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            extent: 30
                            iconName: "chevron-down"
                            tip: head.open ? qsTr("Hide instances") : qsTr("Choose instances")
                            rotation: head.open ? 0 : -90
                            onClicked: step.toggle(row.launcher)

                            Behavior on rotation {
                                NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                            }
                        }
                    }
                }

                Loader {
                    id: lineLoader
                    anchors.fill: parent
                    active: !row.isLauncher
                    sourceComponent: Item {
                        id: line

                        readonly property string status: row.candidate.status
                        // taller than 40 when a long name or a failure note wraps
                        readonly property real need: Math.max(40, lineText.height + 16)

                        Accessible.role: Accessible.ListItem
                        Accessible.name: row.candidate.name

                        CheckBox {
                            id: one
                            x: 44
                            anchors.verticalCenter: parent.verticalCenter
                            visible: line.status === ""
                            enabled: step.phase === "idle"
                            Accessible.name: qsTr("Bring %1").arg(row.candidate.name)
                            onToggled: row.candidate.selected = checked

                            Binding {
                                target: one
                                property: "checked"
                                value: row.candidate.selected
                            }
                        }
                        Item {
                            x: 44
                            anchors.verticalCenter: parent.verticalCenter
                            width: 18
                            height: 18
                            visible: line.status !== ""

                            Spinner {
                                anchors.centerIn: parent
                                size: 14
                                visible: line.status === "copying"
                                running: visible
                            }
                            Icon {
                                anchors.centerIn: parent
                                visible: line.status !== "copying"
                                name: line.status === "done" ? "check" : line.status === "failed" ? "triangle-alert" : "clock"
                                size: 14
                                color: line.status === "done" ? Theme.positive : line.status === "failed" ? Theme.warning : Theme.textDim
                            }
                        }

                        Column {
                            id: lineText
                            x: 74
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.max(80, tail.x - x - 14)
                            spacing: 1

                            Label {
                                width: parent.width
                                text: row.candidate.name
                                color: row.candidate.selected || line.status !== "" ? Theme.text : Theme.textDim
                                wrapMode: Text.WordWrap
                                elide: Text.ElideNone
                            }
                            Label {
                                width: parent.width
                                visible: line.status === "failed"
                                text: row.candidate.error
                                role: "small"
                                color: Theme.warning
                                wrapMode: Text.WordWrap
                                elide: Text.ElideNone
                            }
                        }

                        Row {
                            id: tail
                            anchors.right: parent.right
                            anchors.rightMargin: 46
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 14

                            ProgressBar {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: line.status === "copying"
                                width: 96
                                value: row.candidate.progress
                            }
                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: line.status !== "copying" && line.status !== "failed"
                                text: row.candidate.mcVersion
                                role: "meta"
                                color: Theme.textMuted
                            }
                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: line.status !== "copying" && line.status !== "failed"
                                width: 64
                                text: row.candidate.loader
                                role: "meta"
                                color: Theme.loaderColor(row.candidate.loader)
                            }
                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 58
                                horizontalAlignment: Text.AlignRight
                                text: Units.bytes(row.candidate.bytes)
                                role: "meta"
                                color: Theme.textDim
                            }
                        }
                    }
                }
            }
        }
    }

    Row {
        visible: step.found
        anchors.top: listPanel.bottom
        anchors.topMargin: 8
        spacing: 6

        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: Setup.notFound.length > 0 ? qsTr("Not on this PC: %1.").arg(Setup.notFound.join(", ")) : ""
            role: "small"
            color: Theme.textDim
        }
        Button {
            anchors.verticalCenter: parent.verticalCenter
            variant: "ghost"
            size: "sm"
            iconName: "folder-search"
            text: qsTr("Look in another folder")
            onClicked: Setup.lookElsewhere()
        }
    }

    // What will happen, what is happening, what happened.
    Panel {
        id: summary
        visible: step.found
        anchors.right: parent.right
        width: Math.min(312, Math.round(parent.width * 0.34))
        height: summaryColumn.height + 44

        Column {
            id: summaryColumn
            x: 22
            y: 22
            width: parent.width - 44
            spacing: 14

            Column {
                width: parent.width
                spacing: 3

                Label {
                    width: parent.width
                    text: step.phase === "done" ? Format.count(Setup.importResult?.imported ?? 0, qsTr("1 instance is in your library"), qsTr("%1 instances are in your library"))
                        : step.phase === "running" ? Format.count(step.chosen, qsTr("Bringing in 1 instance"), qsTr("Bringing in %1 instances"))
                        : step.chosen === 0 ? qsTr("Nothing chosen")
                        : Format.count(step.chosen, qsTr("1 instance chosen"), qsTr("%1 instances chosen"))
                    role: "heading"
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
                Label {
                    width: parent.width
                    text: step.phase === "done" ? qsTr("Took %1 of space here.").arg(Units.bytes(Setup.importResult?.bytes ?? 0))
                        : step.phase === "running" ? (Setup.importCurrent.length > 0 ? qsTr("Now: %1").arg(Setup.importCurrent) : qsTr("Starting"))
                        : step.chosen === 0 ? qsTr("Tick a launcher or open it to pick instances.")
                        : qsTr("%1 where they are now").arg(Units.bytes(Setup.selectedBytes))
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
            }

            ProgressBar {
                visible: step.phase === "running"
                width: parent.width
                value: Setup.importProgress
            }

            Rectangle {
                width: parent.width
                height: 1
                color: Theme.line
            }

            Repeater {
                model: step.phase === "done" ? (Setup.importResult?.failed ?? []) : []

                Row {
                    id: miss
                    required property var modelData
                    width: summaryColumn.width
                    spacing: 10

                    Icon {
                        y: 2
                        name: "triangle-alert"
                        size: 15
                        color: Theme.warning
                    }
                    Label {
                        width: parent.width - 25
                        text: qsTr("%1 was left behind. %2").arg(miss.modelData.name).arg(miss.modelData.reason)
                        role: "small"
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        lineHeight: 1.3
                    }
                }
            }

            Row {
                visible: step.phase !== "done"
                width: parent.width
                spacing: 10

                Icon {
                    y: 2
                    name: "copy"
                    size: 15
                    color: Theme.textDim
                }
                Label {
                    width: parent.width - 25
                    text: step.chosen > 0 ? qsTr("Takes about %1 here. Worlds and settings are copied; mods and game files are linked, so they are not stored twice.").arg(Units.bytes(Setup.copyBytes))
                        : qsTr("Worlds and settings are copied; mods and game files are linked, so they are not stored twice.")
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.3
                }
            }
            Row {
                width: parent.width
                spacing: 10

                Icon {
                    y: 2
                    name: "shield-check"
                    size: 15
                    color: Theme.positive
                }
                Label {
                    width: parent.width - 25
                    text: qsTr("Your other launchers stay exactly as they are. Nothing in them is moved, changed or removed.")
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.3
                }
            }
        }
    }
}
