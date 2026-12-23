import QtQuick
import Portal
import Portal.Backend
import "InstanceWords.js" as InstanceWords

// The versions of one mod, the ones for this game first. Picking one holds the mod there
// until it is unpinned. The list comes from the site the mod was installed
// from, so it takes a moment the first time.
Dialog {
    id: dialog

    property var content: null
    property var item: null
    property var versions: []

    // The build's id: its number can be that of others too.
    signal picked(string id)
    signal unpinRequested()

    readonly property string listState: content ? content.versionsState : ""

    function show(it) {
        item = it
        versions = content ? content.versionsFor(it) : []
        open()
    }

    Connections {
        target: dialog.content
        enabled: dialog.visible
        function onVersionsChanged() {
            // The file was swapped: the list was about the one that left.
            if (dialog.content.versionsState === "")
                dialog.close()
            else if (dialog.content.versionsState === "ready" && dialog.item)
                dialog.versions = dialog.content.versionsFor(dialog.item)
        }
    }

    objectName: "versionDialog"
    width: Math.min(600, (parent ? parent.width : 600) - 48)
    title: item ? qsTr("Change version of %1").arg(item.name) : ""
    subtitle: qsTr("The mod stays on the version you pick. Update all skips pinned mods until you unpin them.")

    Item {
        visible: dialog.listState !== "ready"
        width: parent.width
        height: 96

        Row {
            visible: dialog.listState === "loading"
            anchors.centerIn: parent
            spacing: 10

            Spinner {
                anchors.verticalCenter: parent.verticalCenter
                size: 16
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: dialog.item ? qsTr("Asking for the versions of %1").arg(dialog.item.name) : ""
                color: Theme.textMuted
            }
        }
        Column {
            visible: dialog.listState === "failed" || dialog.listState === "untracked" || dialog.listState === "empty"
            anchors.centerIn: parent
            width: parent.width - 40
            spacing: 10

            Label {
                objectName: "versionProblem"
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: dialog.listState === "untracked" ? qsTr("This file was not installed from Modrinth or CurseForge, so the launcher has no other versions of it to offer.")
                    : dialog.listState === "empty" ? qsTr("Its page has no version that runs in this instance.")
                    : qsTr("The versions could not be fetched. Check the connection and try again.")
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.3
            }
            Button {
                visible: dialog.listState === "failed"
                anchors.horizontalCenter: parent.horizontalCenter
                size: "sm"
                iconName: "refresh-cw"
                text: qsTr("Try again")
                onClicked: dialog.versions = dialog.content.versionsFor(dialog.item)
            }
        }
    }

    Item {
        visible: dialog.listState === "ready"
        width: parent.width
        // From the count, not from the list: a list with no height yet has nothing to measure.
        height: Math.min(dialog.versions.length * 56 - 2, Math.max(160, (dialog.parent ? dialog.parent.height : 700) - 330))

        ListView {
            id: list
            objectName: "versionList"
            anchors.fill: parent
            clip: true
            model: dialog.versions
            boundsBehavior: Flickable.StopAtBounds
            spacing: 2
            // The arrows go from button to button down the rows, not to the list's own current row.
            keyNavigationEnabled: false

            Accessible.role: Accessible.List
            Accessible.name: qsTr("Versions")

            SmoothWheel {
                flickable: list
            }
            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: entry

                required property var modelData
                required property int index

                width: list.width
                height: 54

                HoverHandler {
                    id: hover
                    enabled: entry.modelData.compatible
                }
                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radius
                    color: hover.hovered || Pad.within(entry) ? Theme.raised : "transparent"
                    border.width: entry.modelData.current ? 1 : 0
                    border.color: Theme.lineStrong
                }

                Column {
                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 24 - pick.width - 12
                    spacing: 3

                    Row {
                        spacing: 8

                        Label {
                            text: entry.modelData.version
                            role: "strong"
                            tabular: true
                            color: entry.modelData.compatible ? Theme.text : Theme.textDim
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Rectangle {
                            visible: entry.modelData.latest
                            anchors.verticalCenter: parent.verticalCenter
                            width: latestLabel.implicitWidth + 12
                            height: 18
                            radius: 5
                            color: Theme.hover

                            Label {
                                id: latestLabel
                                anchors.centerIn: parent
                                text: qsTr("Newest")
                                role: "caption"
                                color: Theme.textMuted
                            }
                        }
                        Rectangle {
                            visible: entry.modelData.current
                            anchors.verticalCenter: parent.verticalCenter
                            width: currentLabel.implicitWidth + 12
                            height: 18
                            radius: 5
                            color: Theme.hover

                            Label {
                                id: currentLabel
                                anchors.centerIn: parent
                                text: dialog.item && dialog.item.pinned ? qsTr("Pinned") : qsTr("Installed")
                                role: "caption"
                                color: Theme.text
                            }
                        }
                    }
                    Label {
                        width: parent.width
                        text: [qsTr("Minecraft %1").arg(entry.modelData.gameVersion), entry.modelData.loader, InstanceWords.channel(entry.modelData.channel),
                               Qt.locale().toString(new Date(entry.modelData.date), "d MMM yyyy")].join(", ")
                        role: "small"
                        color: entry.modelData.channel === "release" ? Theme.textDim : Theme.warning
                    }
                }

                Button {
                    id: pick
                    objectName: "pickVersion-" + entry.index
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    variant: entry.modelData.current ? "ghost" : "secondary"
                    iconName: "pin"
                    text: !entry.modelData.compatible ? qsTr("Wrong game version") : entry.modelData.current ? (dialog.item && dialog.item.pinned ? qsTr("Pinned") : qsTr("Pin this one")) : qsTr("Use and pin")
                    enabled: entry.modelData.compatible && !(entry.modelData.current && dialog.item !== null && dialog.item.pinned)
                    onClicked: {
                        dialog.picked(entry.modelData.id)
                        dialog.close()
                    }
                }
            }
        }
    }

    actions: [
        Button {
            variant: "ghost"
            text: qsTr("Unpin")
            iconName: "pin-off"
            visible: dialog.item !== null && dialog.item.pinned
            onClicked: {
                dialog.unpinRequested()
                dialog.close()
            }
        },
        Button {
            variant: "ghost"
            text: qsTr("Close")
            onClicked: dialog.close()
        }
    ]
}
