import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// Skins other launchers keep on this PC, to bring into the wardrobe. Their
// folders are only read; what is picked here is copied.
Dialog {
    id: dialog

    property var picked: ({})
    readonly property var fresh: Wardrobe.found.filter(s => !s.have)
    readonly property int pickedCount: Object.keys(picked).length

    title: qsTr("Skins from other launchers")
    subtitle: Wardrobe.scanning ? qsTr("Looking through the launchers on this PC.")
              : Wardrobe.found.length === 0 ? qsTr("No other launcher on this PC has saved skins. Portal looks in the Minecraft Launcher, Prism Launcher and its relatives, and ATLauncher.")
              : fresh.length === 0 ? qsTr("Every skin they have is in your wardrobe already.")
              : qsTr("Pick the ones to copy into your wardrobe. Nothing in the other launcher changes.")

    onOpened: picked = ({})

    Spinner {
        anchors.horizontalCenter: parent.horizontalCenter
        visible: Wardrobe.scanning
        running: visible
        size: 22
    }

    ListView {
        id: list
        objectName: "importList"
        width: parent.width
        height: Math.min(contentHeight, 320)
        visible: !Wardrobe.scanning && Wardrobe.found.length > 0
        clip: true
        model: Wardrobe.found
        spacing: 4
        boundsBehavior: Flickable.StopAtBounds

        SmoothWheel {
            flickable: list
        }
        ScrollBar.vertical: ScrollBar {}

        delegate: Rectangle {
            id: row

            required property var modelData
            readonly property bool on: dialog.picked[modelData.key] === true

            objectName: "found-" + modelData.name
            width: list.width - 10
            height: 64
            radius: Theme.radius
            color: on ? Theme.accentWash : rowHover.hovered && !modelData.have ? Theme.raised : "transparent"
            border.width: 1
            border.color: on ? Theme.accentLine : Theme.line
            opacity: modelData.have ? 0.55 : 1

            Accessible.role: Accessible.CheckBox
            Accessible.name: modelData.name
            Accessible.checked: on

            HoverHandler {
                id: rowHover
                cursorShape: row.modelData.have ? Qt.ArrowCursor : Qt.PointingHandCursor
            }
            TapHandler {
                enabled: !row.modelData.have
                onTapped: {
                    const next = Object.assign({}, dialog.picked)
                    if (next[row.modelData.key])
                        delete next[row.modelData.key]
                    else
                        next[row.modelData.key] = true
                    dialog.picked = next
                }
            }

            StillFigure {
                x: 8
                y: 4
                width: 40
                height: 56
                file: row.modelData.file
                slim: row.modelData.slim
                shadow: false
            }
            Column {
                x: 60
                width: parent.width - 60 - 44
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                Label {
                    width: parent.width
                    text: row.modelData.name
                    role: "strong"
                }
                Label {
                    width: parent.width
                    text: row.modelData.launcher + (row.modelData.have ? "  /  " + qsTr("in your wardrobe") : "")
                    role: "meta"
                    color: Theme.textDim
                }
            }
            Rectangle {
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                visible: !row.modelData.have
                width: 20
                height: 20
                radius: 6
                color: row.on ? Theme.accent : "transparent"
                border.width: row.on ? 0 : 1
                border.color: Theme.lineStrong

                Icon {
                    anchors.centerIn: parent
                    visible: row.on
                    name: "check"
                    size: 13
                    color: Theme.accentInk
                }
            }
        }
    }

    actions: [
        Button {
            text: qsTr("Close")
            onClicked: dialog.close()
        },
        Button {
            objectName: "importAll"
            visible: dialog.fresh.length > 1 && dialog.pickedCount === 0
            text: qsTr("Pick all %1").arg(dialog.fresh.length)
            onClicked: {
                const next = {}
                for (const s of dialog.fresh)
                    next[s.key] = true
                dialog.picked = next
            }
        },
        Button {
            objectName: "importConfirm"
            variant: "primary"
            enabled: dialog.pickedCount > 0
            text: dialog.pickedCount > 0 ? Format.count(dialog.pickedCount, qsTr("Copy 1 skin"), qsTr("Copy %1 skins")) : qsTr("Copy")
            onClicked: {
                const added = Wardrobe.importFound(Object.keys(dialog.picked))
                dialog.close()
                if (added > 0)
                    App.toast("success", Format.count(added, qsTr("Copied 1 skin into your wardrobe"), qsTr("Copied %1 skins into your wardrobe")), "")
            }
        }
    ]
}
