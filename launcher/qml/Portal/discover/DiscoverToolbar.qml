import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// Above the results: how many there are, how they are sorted and shown, the
// filters that are on, and a note when one of the two sites did not answer.
Column {
    id: toolbar

    required property Item host

    spacing: 10

    Item {
        width: parent.width
        height: 34

        // The count in the display face, what it counts in small mono beside it.
        Label {
            id: countLabel
            anchors.verticalCenter: parent.verticalCenter
            // Nothing found is said by the page below; a lone zero in the display face is not.
            visible: !host.busy && !host.failed && Discover.total > 0
            width: visible ? implicitWidth : 0
            text: Discover.total.toLocaleString(Qt.locale(), "f", 0)
            role: "display"
            font.pixelSize: 24
        }
        Label {
            id: countWords
            anchors.left: countLabel.visible ? countLabel.right : parent.left
            anchors.leftMargin: countLabel.visible ? 10 : 0
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, Math.min(implicitWidth, parent.width - tools.width - (countLabel.visible ? countLabel.width + 10 : 0) - 16))
            visible: !host.failed
            text: host.busy ? qsTr("Searching %1").arg(host.sourceText)
                : (Discover.total === 0 ? qsTr("No results") : Discover.total === 1 ? qsTr("result") : qsTr("results")) + (host.appliedQuery !== "" ? qsTr(" for \"%1\"").arg(host.appliedQuery) : "")
            role: "meta"
            color: host.busy ? Theme.textDim : Theme.textMuted
        }
        // Said once here instead of under every card.
        Label {
            anchors.left: countWords.right
            anchors.leftMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, parent.width - tools.width - countLabel.width - countWords.width - 54)
            visible: host.type === "modpack" && !host.busy && !host.failed
            text: qsTr("/  each pack installs as an instance of its own")
            role: "meta"
            color: Theme.textDim
        }

        Row {
            id: tools
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

            Button {
                id: sortButton
                objectName: "discoverSort"
                variant: "ghost"
                iconName: "arrow-down-up"
                text: host.sortLabels[host.sort]
                tip: qsTr("Sort by")
                onClicked: sortMenu.popup(sortButton, 0, sortButton.height + 6)

                Menu {
                    id: sortMenu
                    Instantiator {
                        model: ["relevance", "downloads", "follows", "newest", "updated"]
                        delegate: MenuItem {
                            required property string modelData
                            text: host.sortLabels[modelData]
                            checkable: true
                            checked: host.sort === modelData
                            onTriggered: host.sort = modelData
                        }
                        onObjectAdded: (index, object) => sortMenu.insertItem(index, object)
                        onObjectRemoved: (index, object) => sortMenu.removeItem(object)
                    }
                }
            }
            Segmented {
                objectName: "discoverView"
                value: host.view
                options: [
                    { value: "list", icon: "list", tip: qsTr("List") },
                    { value: "grid", icon: "layout-grid", tip: qsTr("Grid") }
                ]
                onPicked: v => {
                    host.view = v
                    value = Qt.binding(() => host.view)
                }
            }
        }
    }

    // After a chip goes, focus moves to the one that takes its place, so a run
    // of Backspace presses clears them all.
    function focusChip(index, reason) {
        const n = host.chips.length
        const next = n > 0 ? chipRepeater.itemAt(Math.min(index, n - 1)) : null
        if (next)
            next.forceActiveFocus(reason === undefined ? Qt.TabFocusReason : reason)
        else
            host.restoreFocus()
    }

    Flow {
        objectName: "discoverChips"
        visible: host.chips.length > 0
        width: parent.width
        spacing: 6

        Repeater {
            id: chipRepeater
            model: host.chips

            DiscoverFilterChip {
                required property var modelData
                required property int index
                objectName: "discoverChip" + index
                text: modelData.label
                onClicked: {
                    // Asked for first: removing the chip rebuilds the row, this one included.
                    Qt.callLater(toolbar.focusChip, index, visualFocus ? Qt.TabFocusReason : Qt.MouseFocusReason)
                    host.removeChip(modelData)
                }
            }
        }
        Button {
            objectName: "discoverClearAll"
            visible: host.chips.length > 1
            size: "sm"
            variant: "ghost"
            text: qsTr("Clear all")
            onClicked: {
                host.clearFilters()
                Qt.callLater(host.restoreFocus)
            }
        }
    }

    // One source failed, the other answered: say so instead of quietly showing less.
    Rectangle {
        visible: Discover.failedSource !== "" && !host.busy && !host.failed
        width: parent.width
        height: 40
        radius: Theme.radius
        color: Theme.alpha(Theme.warning, 0.1)
        border.width: 1
        border.color: Theme.alpha(Theme.warning, 0.35)

        Icon {
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            name: "triangle-alert"
            size: 15
            color: Theme.warning
        }
        Label {
            x: 36
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - partialRetry.width - 16
            text: Discover.failedSource !== "" ? qsTr("%1 didn't answer. These results are from %2 only.").arg(Discover.sourceName(Discover.failedSource)).arg(Discover.sourceName(Discover.failedSource === "curseforge" ? "modrinth" : "curseforge")) : ""
        }
        Button {
            id: partialRetry
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            size: "sm"
            variant: "ghost"
            iconName: "refresh-cw"
            text: qsTr("Retry")
            onClicked: host.retry()
        }
    }
}
