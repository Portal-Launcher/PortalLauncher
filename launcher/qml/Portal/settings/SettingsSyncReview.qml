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
    readonly property var categoryIcons: ({
        controls: "gamepad-2", video: "monitor", audio: "volume-2", accessibility: "accessibility",
        chat: "message-square", servers: "server", resourcePacks: "layers", shaders: "sparkles"
    })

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
                out.push({ kind: "note", group: group })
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

    width: Math.min(760, parent.width - 48)
    title: qsTr("Review what sync will change")
    subtitle: SettingsSync.source ? qsTr("Settings are copied from %1. Untick anything you want to leave as it is.").arg(SettingsSync.source.name) : ""
    onAboutToShow: {
        filter = ""
        filterField.clear()
        collapsed = ({})
    }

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
                text: review.words.length > 0 ? qsTr("Tick all shown") : qsTr("Tick all")
                onClicked: SettingsSync.setSkipped(review.shownIds, false)
            }
            SettingsLink {
                objectName: "syncReviewUntickAll"
                text: review.words.length > 0 ? qsTr("Untick all shown") : qsTr("Untick all")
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

            SmoothWheel {
                flickable: list
            }

            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: line

                required property var modelData
                required property int index

                readonly property string kind: modelData.kind

                width: list.width
                height: kind === "instance" ? 46 : kind === "note" ? 38 : 34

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
                            onTapped: review.toggleFold(groupHead.group.instanceId)
                        }

                        CheckBox {
                            id: all
                            x: 12
                            anchors.verticalCenter: parent.verticalCenter
                            tristate: true
                            checkState: groupHead.off === 0 ? Qt.Checked : groupHead.off === line.modelData.count ? Qt.Unchecked : Qt.PartiallyChecked
                            nextCheckState: () => groupHead.off === 0 ? Qt.Unchecked : Qt.Checked
                            Accessible.name: qsTr("All changes for %1").arg(groupHead.group.name)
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
                            text: groupHead.off === 0 ? Format.count(line.modelData.count, qsTr("1 change"), qsTr("%1 changes"))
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
                            onTapped: SettingsSync.setSkipped([changeLine.change.changeId], !changeLine.skipped)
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
                            checked: !changeLine.skipped
                            Accessible.name: qsTr("%1: %2 to %3").arg(changeLine.change.label).arg(changeLine.change.from).arg(changeLine.change.to)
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
                                name: review.categoryIcons[changeLine.change.category] || "settings"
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
                            text: (line.modelData.group.unsupported.length === 1
                                   ? qsTr("Left alone, because Minecraft %1 does not have it: %2").arg(line.modelData.group.mcVersion)
                                   : qsTr("Left alone, because Minecraft %1 does not have them: %2").arg(line.modelData.group.mcVersion)).arg(line.modelData.group.unsupported.join(", "))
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
            text: SettingsSync.selectedCount === 0 ? qsTr("Nothing ticked")
                : SettingsSync.selectedCount === SettingsSync.pendingCount ? qsTr("Sync %1 in %2").arg(Format.count(SettingsSync.selectedCount, qsTr("1 setting"), qsTr("%1 settings"))).arg(Format.count(review.instanceCount, qsTr("1 instance"), qsTr("%1 instances")))
                : qsTr("Sync %1 of %2 settings").arg(SettingsSync.selectedCount).arg(SettingsSync.pendingCount)
            onClicked: {
                SettingsSync.syncNow()
                review.close()
            }
        }
    ]
}
