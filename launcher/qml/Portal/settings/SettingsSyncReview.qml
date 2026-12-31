import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// Everything the next sync would change, instance by instance, before any of
// it happens. Untick a line to leave that setting alone.
Dialog {
    id: review

    property string filter: ""
    property var collapsed: ({})

    readonly property var words: filter.toLowerCase().split(/\s+/).filter(w => w.length > 0)

    // The list as flat rows, so a plain ListView can scroll through thousands:
    // { kind: "instance" | "change" | "note", ... }
    readonly property var rows: {
        const out = []
        for (const group of SettingsSync.pending) {
            const nameHit = review.matchesWords(group.name)
            const changes = review.words.length === 0 || nameHit ? group.changes
                          : group.changes.filter(c => review.matchesWords(c.label + " " + c.key + " " + c.from + " " + c.to))
            if (changes.length === 0)
                continue
            const folded = review.collapsed[group.instanceId] === true
            out.push({ kind: "instance", group: group, ids: changes.map(c => c.changeId), count: changes.length, folded: folded })
            if (folded)
                continue
            for (const change of changes)
                out.push({ kind: "change", change: change })
            if (group.unsupported.length > 0)
                out.push({ kind: "note", which: "unsupported", group: group })
            if ((group.left ?? []).length > 0)
                out.push({ kind: "note", which: "left", group: group })
        }
        return out
    }
    readonly property var shownIds: {
        const ids = []
        for (const row of rows) {
            if (row.kind === "instance") {
                for (const id of row.ids)
                    ids.push(id)
            }
        }
        return ids
    }
    readonly property int instanceCount: {
        let n = 0
        for (const group of SettingsSync.pending) {
            if (group.changes.some(c => !SettingsSync.skipped[c.changeId]))
                n++
        }
        return n
    }

    function matchesWords(text) {
        const hay = String(text).toLowerCase()
        for (const word of words) {
            if (hay.indexOf(word) < 0)
                return false
        }
        return true
    }

    function toggleFold(instanceId) {
        const keep = list.contentY
        const next = Object.assign({}, collapsed)
        next[instanceId] = !next[instanceId]
        collapsed = next
        list.contentY = Math.max(0, Math.min(keep, list.contentHeight - list.height))
    }

    width: Math.min(760, roomWide - 48)
    title: qsTr("Review what sync will change")
    subtitle: SettingsSync.fromOtherPc ? qsTr("Settings are copied from %1. Untick anything you want to leave as it is.").arg(qsTr("your other PC"))
            : SettingsSync.source ? qsTr("Settings are copied from %1. Untick anything you want to leave as it is.").arg(SettingsSync.source.name) : ""
    onAboutToShow: {
        filter = ""
        filterField.clear()
        collapsed = ({})
    }

    SettingsFocusFollow {}

    Item {
        width: parent.width
        height: filterField.height

        SearchField {
            id: filterField
            objectName: "syncReviewFilter"
            width: Math.min(280, parent.width * 0.5)
            placeholderText: qsTr("Filter by setting or instance")
            onTextChanged: review.filter = text
        }
        Row {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 16

            SettingsLink {
                text: review.words.length > 0 ? qsTr("Select all shown") : qsTr("Select all")
                onClicked: SettingsSync.setSkipped(review.shownIds, false)
            }
            SettingsLink {
                objectName: "syncReviewUntickAll"
                text: review.words.length > 0 ? qsTr("Deselect all shown") : qsTr("Deselect all")
                onClicked: SettingsSync.setSkipped(review.shownIds, true)
            }
        }
    }

    Rectangle {
        width: parent.width
        height: Math.max(120, Math.min(list.contentHeight + 2, (review.parent ? review.parent.height : 720) - 330))
        radius: Theme.radiusLg
        color: Theme.window
        border.width: 1
        border.color: Theme.line

        ListView {
            id: list
            objectName: "syncReviewList"
            anchors.fill: parent
            anchors.margins: 1
            clip: true
            model: review.rows
            reuseItems: true
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: true
            keyNavigationEnabled: true
            highlightMoveDuration: 0
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Changes sync will make")

            // Up and Down move through the lines. Space ticks or unticks the line (or
            // every change under an instance), Enter folds an instance, and Left and
            // Right fold and unfold it; Left on a change goes up to its instance. A on a
            // controller ticks, as Space does: folding is Left and Right on the pad.
            function rowAt(index) {
                return review.rows[index] ?? null
            }
            function toggleAt(index) {
                const row = rowAt(index)
                if (!row)
                    return
                if (row.kind === "instance")
                    SettingsSync.setSkipped(row.ids, row.ids.every(id => SettingsSync.skipped[id] !== true))
                else if (row.kind === "change")
                    SettingsSync.setSkipped([row.change.changeId], SettingsSync.skipped[row.change.changeId] !== true)
            }
            function foldAt(index, fold) {
                const row = rowAt(index)
                if (row && row.kind === "instance" && row.folded !== fold) {
                    review.toggleFold(row.group.instanceId)
                } else if (row && row.kind !== "instance" && fold) {
                    for (let i = index - 1; i >= 0; i--) {
                        if (review.rows[i].kind === "instance") {
                            currentIndex = i
                            break
                        }
                    }
                }
            }
            function activate(index) {
                const row = rowAt(index)
                if (row && row.kind === "instance" && !Pad.active)
                    review.toggleFold(row.group.instanceId)
                else
                    toggleAt(index)
            }
            Keys.onSpacePressed: toggleAt(currentIndex)
            Keys.onReturnPressed: activate(currentIndex)
            Keys.onEnterPressed: activate(currentIndex)
            Keys.onLeftPressed: foldAt(currentIndex, true)
            Keys.onRightPressed: foldAt(currentIndex, false)

            SmoothWheel {
                flickable: list
            }

            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: line

                required property var modelData
                required property int index

                readonly property string kind: modelData.kind
                readonly property bool current: ListView.isCurrentItem && list.activeFocus
                readonly property bool ticked: kind === "change" ? SettingsSync.skipped[modelData.change.changeId] !== true
                                             : kind === "instance" ? modelData.ids.every(id => SettingsSync.skipped[id] !== true) : false
                readonly property string noteText: kind !== "note" ? ""
                    : modelData.which === "left" ? qsTr("Also left alone: %1").arg(modelData.group.left.join(" "))
                    : (modelData.group.unsupported.length === 1
                       ? qsTr("Left alone, because Minecraft %1 does not have it: %2").arg(modelData.group.mcVersion)
                       : qsTr("Left alone, because Minecraft %1 does not have them: %2").arg(modelData.group.mcVersion)).arg(modelData.group.unsupported.join(", "))

                width: list.width
                height: kind === "instance" ? 46 : kind === "note" ? 38 : 34

                Accessible.role: kind === "note" ? Accessible.StaticText : Accessible.CheckBox
                Accessible.name: kind === "instance" ? qsTr("All changes for %1").arg(modelData.group.name)
                               : kind === "change" ? qsTr("%1: %2 to %3").arg(modelData.change.label).arg(modelData.change.from).arg(modelData.change.to)
                               : noteText
                Accessible.description: kind === "instance" ? (modelData.folded ? qsTr("Collapsed") : qsTr("Expanded")) : ""
                Accessible.checkable: kind !== "note"
                Accessible.checked: ticked
                Accessible.onPressAction: {
                    list.currentIndex = line.index
                    list.toggleAt(line.index)
                }
                Accessible.onToggleAction: {
                    list.currentIndex = line.index
                    list.toggleAt(line.index)
                }

                FocusRing {
                    visible: line.current
                    z: 3
                    anchors.margins: 3
                    ringRadius: 3
                }

                // Instance header
                Loader {
                    active: line.kind === "instance"
                    anchors.fill: parent
                    sourceComponent: Item {
                        id: groupHead

                        readonly property var group: line.modelData.group
                        readonly property int off: {
                            let n = 0
                            for (const id of line.modelData.ids) {
                                if (SettingsSync.skipped[id])
                                    n++
                            }
                            return n
                        }

                        Rectangle {
                            visible: line.index > 0
                            width: parent.width
                            height: 1
                            color: Theme.line
                        }
                        HoverHandler {
                            id: headerHover
                        }
                        TapHandler {
                            gesturePolicy: TapHandler.ReleaseWithinBounds
                            onTapped: {
                                list.currentIndex = line.index
                                review.toggleFold(groupHead.group.instanceId)
                            }
                        }

                        CheckBox {
                            id: all
                            x: 12
                            anchors.verticalCenter: parent.verticalCenter
                            focusPolicy: Qt.NoFocus
                            tristate: true
                            checkState: groupHead.off === 0 ? Qt.Checked : groupHead.off === line.modelData.count ? Qt.Unchecked : Qt.PartiallyChecked
                            nextCheckState: () => groupHead.off === 0 ? Qt.Unchecked : Qt.Checked
                            // The line itself is the control for assistive tools.
                            Accessible.ignored: true
                            onClicked: {
                                SettingsSync.setSkipped(line.modelData.ids, checkState === Qt.Unchecked)
                                checkState = Qt.binding(() => groupHead.off === 0 ? Qt.Checked : groupHead.off === line.modelData.count ? Qt.Unchecked : Qt.PartiallyChecked)
                            }
                        }
                        Rectangle {
                            id: tile
                            x: 42
                            anchors.verticalCenter: parent.verticalCenter
                            width: 26
                            height: 26
                            radius: 6
                            color: Theme.sunken

                            Image {
                                anchors.fill: parent
                                anchors.margins: 3
                                source: groupHead.group.icon
                                sourceSize: Qt.size(48, 48)
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                            }
                        }
                        Label {
                            id: groupName
                            x: 78
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, parent.width - x - 250)
                            text: groupHead.group.name
                            role: "strong"
                            font.weight: Font.DemiBold
                        }
                        Label {
                            anchors.left: groupName.right
                            anchors.leftMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: groupHead.group.mcVersion + " " + groupHead.group.loader
                            role: "meta"
                            color: Theme.loaderColor(groupHead.group.loader)
                        }
                        Label {
                            anchors.right: chevron.left
                            anchors.rightMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: groupHead.off === 0 ? qsTr("%Ln changes", "", line.modelData.count)
                                                   : qsTr("%1 of %2").arg(line.modelData.count - groupHead.off).arg(line.modelData.count)
                            role: "small"
                            tabular: true
                            color: Theme.textMuted
                        }
                        Icon {
                            id: chevron
                            anchors.right: parent.right
                            anchors.rightMargin: 14
                            anchors.verticalCenter: parent.verticalCenter
                            name: "chevron-down"
                            size: 14
                            color: headerHover.hovered ? Theme.text : Theme.textDim
                            rotation: line.modelData.folded ? -90 : 0
                        }
                    }
                }

                // One change
                Loader {
                    active: line.kind === "change"
                    anchors.fill: parent
                    sourceComponent: Item {
                        id: changeLine

                        readonly property var change: line.modelData.change
                        readonly property bool skipped: SettingsSync.skipped[change.changeId] === true

                        HoverHandler {
                            id: changeHover
                        }
                        TapHandler {
                            gesturePolicy: TapHandler.ReleaseWithinBounds
                            onTapped: {
                                list.currentIndex = line.index
                                SettingsSync.setSkipped([changeLine.change.changeId], !changeLine.skipped)
                            }
                        }
                        Rectangle {
                            anchors.fill: parent
                            anchors.leftMargin: 6
                            anchors.rightMargin: 6
                            radius: Theme.radiusSm
                            color: changeHover.hovered ? Theme.raised : "transparent"
                        }

                        CheckBox {
                            x: 42
                            anchors.verticalCenter: parent.verticalCenter
                            focusPolicy: Qt.NoFocus
                            checked: !changeLine.skipped
                            Accessible.ignored: true
                            onClicked: {
                                SettingsSync.setSkipped([changeLine.change.changeId], !checked)
                                checked = Qt.binding(() => !changeLine.skipped)
                            }
                        }
                        Item {
                            anchors.fill: parent
                            anchors.leftMargin: 78
                            anchors.rightMargin: 14
                            opacity: changeLine.skipped ? 0.45 : 1

                            Icon {
                                id: kindIcon
                                anchors.verticalCenter: parent.verticalCenter
                                name: SettingsSync.category(changeLine.change.category)?.icon ?? "settings"
                                size: 14
                                color: Theme.textDim
                            }
                            Label {
                                id: changeName
                                x: 24
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.min(implicitWidth, parent.width * 0.42)
                                text: changeLine.change.label
                            }
                            Label {
                                anchors.left: changeName.right
                                anchors.leftMargin: 10
                                anchors.right: values.left
                                anchors.rightMargin: 12
                                anchors.verticalCenter: parent.verticalCenter
                                text: changeLine.change.key
                                font.family: Theme.fontMono
                                font.pixelSize: 11
                                color: Theme.textDim
                            }
                            Row {
                                id: values
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 8

                                Label {
                                    width: Math.min(implicitWidth, 150)
                                    text: changeLine.change.from
                                    color: Theme.textMuted
                                    font.strikeout: !changeLine.skipped
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                                Icon {
                                    name: "arrow-right"
                                    size: 13
                                    color: Theme.textDim
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                                Label {
                                    width: Math.min(implicitWidth, 210)
                                    text: changeLine.change.to
                                    font.weight: Font.Medium
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                        }
                    }
                }

                // Settings this instance's Minecraft version does not have
                Loader {
                    active: line.kind === "note"
                    anchors.fill: parent
                    sourceComponent: Item {
                        Icon {
                            x: 78
                            anchors.verticalCenter: parent.verticalCenter
                            name: "info"
                            size: 14
                            color: Theme.textDim
                        }
                        Label {
                            x: 102
                            width: parent.width - x - 14
                            anchors.verticalCenter: parent.verticalCenter
                            text: line.noteText
                            role: "small"
                            color: Theme.textMuted
                        }
                    }
                }
            }
        }

        Label {
            anchors.centerIn: parent
            visible: review.rows.length === 0
            text: review.words.length > 0 ? qsTr("No change matches \"%1\"").arg(review.filter.trim()) : qsTr("Nothing to change")
            color: Theme.textDim
        }
    }

    SettingsNote {
        tone: "plain"
        iconName: "shield-check"
        text: qsTr("The files being replaced are backed up first, so this sync can be undone from History.")
    }

    actions: [
        Button {
            text: qsTr("Cancel")
            onClicked: review.close()
        },
        Button {
            objectName: "syncReviewApply"
            variant: "primary"
            enabled: SettingsSync.selectedCount > 0
            text: SettingsSync.selectedCount === 0 ? qsTr("Nothing selected")
                : SettingsSync.selectedCount === SettingsSync.pendingCount ? qsTr("Sync %1 in %2").arg(qsTr("%Ln settings", "", SettingsSync.selectedCount)).arg(qsTr("%Ln instances", "", review.instanceCount))
                : qsTr("Sync %1 of %2 settings").arg(SettingsSync.selectedCount).arg(SettingsSync.pendingCount)
            onClicked: {
                SettingsSync.syncNow()
                review.close()
            }
        }
    ]
}
