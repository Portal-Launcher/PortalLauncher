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

        Label {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - tools.width - 16
            text: host.busy ? qsTr("Searching %1").arg(host.sourceText) : host.failed ? "" : Format.count(Discover.total, qsTr("1 result"), qsTr("%1 results")) + (host.appliedQuery !== "" ? qsTr(" for \"%1\"").arg(host.appliedQuery) : "")
            role: "strong"
            color: host.busy ? Theme.textDim : Theme.text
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

    Flow {
        visible: host.chips.length > 0
        width: parent.width
        spacing: 6

        Repeater {
            model: host.chips

            DiscoverFilterChip {
                required property var modelData
                text: modelData.label
                onClicked: host.removeChip(modelData)
            }
        }
        Button {
            visible: host.chips.length > 1
            size: "sm"
            variant: "ghost"
            text: qsTr("Clear all")
            onClicked: host.clearFilters()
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
