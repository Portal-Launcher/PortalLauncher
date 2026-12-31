import QtQuick
import Portal
import Portal.Backend
import "Units.js" as Units

// What the launcher found in other launchers on this PC, and one button to
// bring it over. Launchers are rows; opening one lists its instances.
//
// The panel knows nothing about where it is shown. Setup puts it between its
// own heading and footer and drives it through primary() and secondary(); a
// dialog turns showActions on and listens for finished() and cancelled().
// `backend` is the launcher's importer (Setup.importer): launchers, notFound, emptyFolder,
// scanning, candidateCount, selectedCount, selectedBytes, copyBytes, freeBytes,
// linkAvailable, linkShared, importState, importProgress, importCurrent,
// importResult, setLauncherSelected(), importSelected(), cancelImport() and
// lookElsewhere().
Item {
    id: panel

    property var backend: Setup.importer
    // One column, for a narrow host such as a dialog.
    property bool compact: false
    // The tallest the panel may grow when launchers are opened.
    property real maxHeight: 440
    // Draws its own buttons. Off when the host has a footer of its own.
    property bool showActions: false
    // What the buttons say when the host is not a setup step.
    property string doneLabel: qsTr("Continue")
    property string skipLabel: qsTr("Skip this")

    // The user is through with the panel; count is how many instances came in.
    signal finished(int count)
    // The user backed out without bringing anything in.
    signal cancelled()

    property var expanded: ({})    // launcherId -> true
    // The launcher whose arrow had focus when the rows were rebuilt.
    property string refocus: ""

    readonly property string phase: backend.importState
    readonly property bool found: backend.launchers.length > 0
    // Everything there is came in before: nothing is left to tick.
    readonly property bool allIn: found && phase === "idle" && backend.launchers.every(one => one.offeredCount === 0)
    // The first look is still on its way.
    readonly property bool looking: backend.scanning && !found
    // The drive the library is on has room for what is chosen.
    readonly property bool fits: backend.freeBytes <= 0 || backend.copyBytes <= backend.freeBytes
    readonly property var outcome: backend.importResult
    // What a look in a folder somebody picked came to, when that is nothing.
    readonly property string vain: backend.emptyFolder.length > 0 ? qsTr("Nothing to import was found in %1.").arg(backend.emptyFolder) : ""
    readonly property int chosen: backend.selectedCount
    readonly property bool stacked: compact || width < 640
    // What the chosen ones bring besides their files.
    readonly property var brings: {
        const said = { packs: 0 }
        if (chosen === 0)
            return said
        for (const launcher of backend.launchers) {
            for (const one of launcher.instances) {
                if (!one.selected)
                    continue
                said.packs += one.pack ? 1 : 0
            }
        }
        return said
    }
    readonly property var rows: {
        const out = []
        for (const l of backend.launchers) {
            out.push({ kind: "launcher", launcher: l, item: null })
            if (expanded[l.launcherId]) {
                for (const c of l.instances)
                    out.push({ kind: "instance", launcher: l, item: c })
            }
        }
        return out
    }

    readonly property string lead: found ? qsTr("Portal looked on this PC and found %1 in %2. Choose what to import.")
                    .arg(qsTr("%Ln instances", "", backend.candidateCount))
                    .arg(qsTr("%Ln other launchers", "", backend.launchers.length))
                : looking ? qsTr("Portal is looking for other launchers on this PC. It only reads; nothing in them is changed.")
                : qsTr("Portal looked for other launchers on this PC and found none, so there is nothing to import.")
    readonly property bool starts: found && phase === "idle" && chosen > 0 && fits
    readonly property string primaryLabel: starts ? qsTr("Import %Ln instances", "", chosen) : doneLabel
    readonly property string primaryIcon: starts ? "download" : ""
    // A host with its own buttons waits for a running import; setup lets you go on.
    // An import also waits for a fresh look, which replaces the list when it lands.
    readonly property bool primaryEnabled: !(showActions && phase === "running") && !(found && phase === "idle" && chosen > 0 && !fits) && !(starts && backend.scanning)
    readonly property string secondaryLabel: !found ? "" : phase === "idle" && chosen > 0 ? skipLabel : phase === "running" ? qsTr("Stop") : ""

    readonly property real noteHeight: 36
    readonly property real actionsHeight: showActions ? 58 : 0
    readonly property real summaryWidth: Math.min(312, Math.round(width * 0.34))
    // Height with every launcher closed, so a host can reserve it and let
    // opening one grow the list into the room below.
    readonly property real collapsedHeight: !found ? nothing.height + actionsHeight
        : (stacked ? Math.min(220, backend.launchers.length * 56 + 12) + noteHeight + 14 + summary.height
                   : Math.max(backend.launchers.length * 56 + 12, summary.height) + noteHeight) + actionsHeight

    implicitHeight: !found ? nothing.height + actionsHeight
        : listPanel.height + noteHeight + (stacked ? 14 + summary.height : 0) + actionsHeight

    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Import from other launchers")

    function primary() {
        if (starts) {
            if (!backend.scanning)
                backend.importSelected()
        } else if (primaryEnabled) {
            finished(phase === "done" && outcome ? outcome.imported : 0)
        }
    }

    function secondary() {
        if (phase === "running")
            backend.cancelImport()
        else
            cancelled()
    }

    function toggle(launcher, keepFocus) {
        const next = Object.assign({}, expanded)
        next[launcher.launcherId] = !next[launcher.launcherId]
        // the rows are rebuilt, so put the view back where it was
        const at = list.contentY
        if (keepFocus)
            refocus = launcher.launcherId
        expanded = next
        list.contentY = Math.max(0, Math.min(at, list.contentHeight - list.height))
    }

    Keys.onPressed: event => {
        if (showActions && (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)) {
            // A on a controller ticks the box it is on; it does not start the import.
            if (Pad.active && Pad.focusItem && Pad.focusItem.checkable === true)
                return
            // Held down is one press: the end of an import does not close itself.
            if (!event.isAutoRepeat)
                primary()
            event.accepted = true
        }
    }

    // Nothing found: the lead says so; this only shows where it looked.
    Column {
        id: nothing
        visible: !panel.found
        width: parent.width
        spacing: 0

        Row {
            visible: panel.looking
            spacing: 10

            Spinner {
                anchors.verticalCenter: parent.verticalCenter
                size: 16
                running: parent.visible
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Looking")
                color: Theme.textMuted
            }
        }
        // Where it looked, as a sentence: a tag for each looked like something to press.
        Label {
            visible: !panel.looking
            width: Math.min(parent.width, 660)
            text: (panel.vain.length > 0 ? panel.vain + " " : "") + qsTr("Looked for %1.").arg(panel.backend.notFound.join(", "))
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.35
        }
        Item {
            visible: !panel.looking
            width: 1
            height: 24
        }
        Button {
            visible: !panel.looking
            iconName: "folder-search"
            text: qsTr("Look in another folder")
            onClicked: panel.backend.lookElsewhere()
        }
    }

    Panel {
        id: listPanel
        visible: panel.found
        width: panel.stacked ? parent.width : parent.width - summary.width - 20
        // As tall as the summary beside it, and taller when launchers are open,
        // down to the room there is.
        height: Math.max(120, Math.min(panel.maxHeight - panel.noteHeight - panel.actionsHeight - (panel.stacked ? 14 + summary.height : 0),
                                       Math.max(panel.stacked ? 0 : summary.height, list.contentHeight + 12)))
        clip: true

        // A few dozen rows at most, and the two row kinds share nothing, so
        // delegates are not pooled here.
        ListView {
            id: list
            objectName: "importList"
            anchors.fill: parent
            anchors.margins: 6
            clip: true
            model: panel.rows
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: false

            SmoothWheel {
                flickable: list
            }

            ScrollBar.vertical: ScrollBar {}

            FocusScroll {
                view: list
                margin: 6
            }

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

                        readonly property bool open: panel.expanded[row.launcher.launcherId] === true
                        readonly property int total: row.launcher.instances.length
                        // Without what an earlier import brought in: that is ticked off already.
                        readonly property int offered: row.launcher.offeredCount
                        // taller than 56 when the folder path needs a second line
                        readonly property real need: Math.max(56, headText.height + 22)

                        Accessible.role: Accessible.ListItem
                        Accessible.name: qsTr("%1, %2").arg(row.launcher.name).arg(qsTr("%Ln instances", "", head.total))
                        // The arrow button is the keyboard way in; this is the same
                        // action for assistive tools that act on the whole row.
                        Accessible.onPressAction: panel.toggle(row.launcher, false)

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
                            onTapped: panel.toggle(row.launcher, false)
                        }

                        CheckBox {
                            id: all
                            objectName: "launcherCheck-" + row.launcher.launcherId
                            x: 12
                            anchors.verticalCenter: parent.verticalCenter
                            tristate: true
                            enabled: panel.phase === "idle" && head.offered > 0
                            Accessible.name: qsTr("Import everything from %1").arg(row.launcher.name)
                            nextCheckState: function() {
                                const want = row.launcher.selectedCount < head.offered
                                panel.backend.setLauncherSelected(row.launcher, want)
                                return want ? Qt.Checked : Qt.Unchecked
                            }

                            Binding {
                                target: all
                                property: "checkState"
                                value: row.launcher.selectedCount === head.offered ? Qt.Checked : row.launcher.selectedCount === 0 ? Qt.Unchecked : Qt.PartiallyChecked
                            }
                        }

                        // The launcher's own icon when its program is on this PC. Otherwise a
                        // small dark tile with its colour as a lit edge and a folder of instances.
                        Item {
                            id: mark
                            x: 44
                            anchors.verticalCenter: parent.verticalCenter
                            width: 34
                            height: 34

                            Image {
                                id: own
                                anchors.fill: parent
                                source: row.launcher.mark
                                sourceSize: Qt.size(68, 68)
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                                visible: status === Image.Ready
                            }
                            Rectangle {
                                anchors.fill: parent
                                visible: !own.visible
                                radius: 9
                                color: Theme.sunken
                                border.width: 1
                                border.color: Theme.alpha(row.launcher.tint, Theme.dark ? 0.45 : 0.6)

                                Rectangle {
                                    x: 7
                                    anchors.bottom: parent.bottom
                                    anchors.bottomMargin: 6
                                    width: parent.width - 14
                                    height: 2
                                    radius: 1
                                    color: Theme.dark ? row.launcher.tint : Qt.darker(row.launcher.tint, 1.5)
                                }
                                Icon {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    y: 7
                                    name: "folder-open"
                                    size: 16
                                    color: Theme.dark ? Theme.mix(row.launcher.tint, Theme.text, 0.3) : Qt.darker(row.launcher.tint, 1.8)
                                }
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
                                id: placeLabel
                                width: parent.width
                                text: row.launcher.place
                                // Mono, but in its own case: a path is not a label.
                                role: "caption"
                                font.family: Theme.fontMono
                                font.weight: Font.Normal
                                color: Theme.textDim
                                elide: Text.ElideMiddle

                                HoverHandler {
                                    id: placeHover
                                }
                                // The whole folder, also while the controller is on this launcher's tick
                                // (the arrow has a tip of its own).
                                Tip {
                                    text: row.launcher.folder
                                    shown: (placeHover.hovered || (Pad.active && all.activeFocus)) && placeLabel.text !== row.launcher.folder
                                }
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
                                visible: panel.phase !== "idle" && row.launcher.selectedCount > 0
                                text: qsTr("%1 of %2 done").arg(row.launcher.doneCount).arg(row.launcher.selectedCount)
                                role: "meta"
                                color: row.launcher.doneCount === row.launcher.selectedCount ? Theme.positive : Theme.accentText
                            }
                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: panel.phase === "idle"
                                text: head.offered === 0 ? qsTr("%1 of %2 done").arg(head.total).arg(head.total)
                                    : row.launcher.selectedCount === head.offered ? qsTr("%Ln instances", "", head.offered)
                                    : qsTr("%1 of %2").arg(row.launcher.selectedCount).arg(head.offered)
                                role: "meta"
                                color: head.offered === 0 ? Theme.positive : Theme.textMuted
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
                            Accessible.name: qsTr("%1: %2").arg(row.launcher.name).arg(tip)
                            rotation: head.open ? 0 : -90
                            onClicked: panel.toggle(row.launcher, activeFocus)

                            // The rows were rebuilt under the focused arrow: take focus back
                            // once the new row is in the window.
                            Component.onCompleted: {
                                if (panel.refocus === row.launcher.launcherId) {
                                    panel.refocus = ""
                                    Qt.callLater(() => chevron.forceActiveFocus(Qt.TabFocusReason))
                                }
                            }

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
                            enabled: panel.phase === "idle"
                            Accessible.name: qsTr("Import %1").arg(row.candidate.name)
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
                                wrapMode: Text.Wrap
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
                                visible: line.status !== "copying" && line.status !== "failed" && !panel.compact
                                text: row.candidate.mcVersion
                                role: "meta"
                                color: Theme.textMuted
                            }
                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: line.status !== "copying" && line.status !== "failed" && !panel.compact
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
        id: note
        visible: panel.found
        anchors.top: listPanel.bottom
        anchors.topMargin: 8
        spacing: 6

        Label {
            anchors.verticalCenter: parent.verticalCenter
            visible: text.length > 0
            // Every launcher that was looked for, or the first few when the row has no room for all.
            readonly property var missing: panel.backend.notFound
            text: panel.vain.length > 0 ? panel.vain
                : missing.length === 0 ? ""
                : missing.length <= 3 || panel.width >= 900 ? qsTr("Not on this PC: %1.").arg(missing.join(", "))
                : qsTr("Not on this PC: %1 and %2 more.").arg(missing.slice(0, 2).join(", ")).arg(missing.length - 2)
            width: Math.min(implicitWidth, panel.width - look.width - 6)
            role: "small"
            color: Theme.textDim
        }
        Button {
            id: look
            anchors.verticalCenter: parent.verticalCenter
            variant: "ghost"
            size: "sm"
            // Nothing is looked for while instances come in: the list they come from would be replaced.
            enabled: panel.phase !== "running"
            iconName: "folder-search"
            text: qsTr("Look in another folder")
            onClicked: panel.backend.lookElsewhere()
        }
    }

    // What will happen, what is happening, what happened. Beside the list in
    // a wide host, under it in a narrow one.
    Panel {
        id: summary
        visible: panel.found
        x: panel.stacked ? 0 : parent.width - width
        y: panel.stacked ? listPanel.height + panel.noteHeight + 14 : 0
        width: panel.stacked ? parent.width : panel.summaryWidth
        height: summaryColumn.height + 2 * summaryColumn.x
        color: panel.stacked ? "transparent" : Theme.surface
        border.width: panel.stacked ? 0 : 1

        Column {
            id: summaryColumn
            x: panel.stacked ? 0 : 22
            y: x
            width: parent.width - 2 * x
            spacing: 14

            Column {
                width: parent.width
                spacing: 3

                Label {
                    width: parent.width
                    text: panel.phase === "done" ? (panel.outcome && panel.outcome.imported === 0 ? qsTr("Nothing was imported")
                            : qsTr("%Ln instances are in your library", "", panel.outcome ? panel.outcome.imported : 0))
                        : panel.phase === "running" ? qsTr("Importing %Ln instances", "", panel.chosen)
                        : panel.allIn ? qsTr("%1 of %2 done").arg(panel.backend.candidateCount).arg(panel.backend.candidateCount)
                        : panel.chosen === 0 ? qsTr("Nothing chosen")
                        : qsTr("%Ln instances chosen", "", panel.chosen)
                    role: "heading"
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
                Label {
                    width: parent.width
                    visible: !panel.allIn
                    text: panel.phase === "done" ? (!panel.outcome || panel.outcome.imported === 0 ? (panel.outcome && panel.outcome.stopped ? qsTr("Stopped before anything was imported.") : qsTr("See what went wrong below."))
                            : (panel.outcome.stopped ? qsTr("Stopped. ") : "")
                              + (panel.outcome.linked > 0 ? qsTr("Uses %1 of space. Another %2 is linked instead of copied.").arg(Units.bytes(panel.outcome.bytes)).arg(Units.bytes(panel.outcome.linked))
                                                          : qsTr("Uses %1 of space.").arg(Units.bytes(panel.outcome.bytes))))
                        : panel.phase === "running" ? (panel.backend.importCurrent.length > 0 ? qsTr("Now: %1").arg(panel.backend.importCurrent) : qsTr("Starting"))
                        : panel.chosen === 0 ? qsTr("Select a launcher, or open it to pick instances.")
                        : qsTr("Current size: %1").arg(Units.bytes(panel.backend.selectedBytes))
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
            }

            ProgressBar {
                visible: panel.phase === "running"
                width: parent.width
                value: panel.backend.importProgress
            }

            Rectangle {
                width: parent.width
                height: 1
                color: Theme.line
            }

            Repeater {
                model: panel.phase === "done" && panel.outcome ? panel.outcome.failed : []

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
                        text: qsTr("%1 wasn't imported. %2").arg(miss.modelData.name).arg(miss.modelData.reason)
                        role: "small"
                        color: Theme.textMuted
                        wrapMode: Text.Wrap
                        elide: Text.ElideNone
                        lineHeight: 1.3
                    }
                }
            }

            Row {
                visible: panel.phase === "idle" && !panel.fits && panel.chosen > 0
                width: parent.width
                spacing: 10

                Icon {
                    y: 2
                    name: "triangle-alert"
                    size: 15
                    color: Theme.warning
                }
                Label {
                    width: parent.width - 25
                    text: qsTr("That is more than the %1 free on the drive your library is on. Choose fewer.").arg(Units.bytes(panel.backend.freeBytes))
                    role: "small"
                    color: Theme.warning
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.3
                }
            }
            Row {
                visible: panel.phase !== "done"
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
                    text: (panel.chosen > 0 ? qsTr("Needs about %1 of space.").arg(Units.bytes(panel.backend.copyBytes)) + " " : "")
                        + (panel.backend.linkShared ? qsTr("Worlds and settings are copied. Mods, resource packs and shader packs on the same drive are linked to the files already there, so they are not stored twice.")
                                                    : qsTr("Everything is copied: worlds, settings, mods and packs."))
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.3
                }
            }
            Row {
                visible: panel.phase !== "done" && panel.brings.packs > 0
                width: parent.width
                spacing: 10

                Icon {
                    y: 2
                    name: "package"
                    size: 15
                    color: Theme.textDim
                }
                Label {
                    objectName: "importBrings"
                    width: parent.width - 25
                    text: qsTr("%Ln of them are modpacks. Portal offers their updates from now on.", "", panel.brings.packs)
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.3
                }
            }
            // Only where it would save something: an instance on the same drive as the library.
            CheckBox {
                id: link
                objectName: "linkShared"
                visible: panel.backend.linkAvailable && panel.phase !== "done"
                enabled: panel.phase === "idle"
                width: parent.width
                text: qsTr("Link mods and packs instead of copying")
                onToggled: panel.backend.linkShared = checked

                Binding {
                    target: link
                    property: "checked"
                    value: panel.backend.linkShared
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
                    text: qsTr("Your other launchers stay as they are. Nothing in them is moved, changed or removed.")
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.3
                }
            }
        }
    }

    // For a host with no footer of its own.
    Row {
        id: actions
        visible: panel.showActions
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        spacing: 8

        Button {
            objectName: "importSecondary"
            visible: panel.secondaryLabel.length > 0
            text: panel.secondaryLabel
            onClicked: panel.secondary()
        }
        Button {
            objectName: "importPrimary"
            variant: "primary"
            enabled: panel.primaryEnabled
            text: panel.primaryLabel
            iconName: panel.primaryIcon
            onClicked: panel.primary()
        }
    }
}
