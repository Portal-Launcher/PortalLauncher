import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "InstanceWords.js" as InstanceWords

// One mod, resource pack, shader pack or data pack in the content list.
// Kept light: anything that only shows on hover sits behind a Loader.
Item {
    id: row

    property var item: null              // InstanceContentItem
    property bool selected: false
    property bool selecting: false       // something is selected, so checkboxes stay up
    property bool current: false         // keyboard cursor
    property bool menuOpen: false
    property color tint: Theme.accentText

    signal picked(int modifiers)
    signal toggled()
    signal menuRequested(real x, real y)
    signal updateRequested()
    signal switched(bool on)

    readonly property bool hot: hover.hovered || menuOpen
    readonly property bool off: item !== null && !item.enabled
    readonly property bool broken: item !== null && item.issue.length > 0
    readonly property bool wide: width > 760
    readonly property bool picking: row.hot || row.selected || row.selecting

    implicitHeight: 44

    Accessible.role: Accessible.ListItem
    Accessible.name: item ? item.name : ""
    Accessible.description: item ? (broken ? item.issue : qsTr("Version %1").arg(item.version)) : ""
    Accessible.selected: selected

    HoverHandler {
        id: hover
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: mouse => {
            if (mouse.button === Qt.RightButton)
                row.menuRequested(mouse.x, mouse.y)
            else
                row.picked(mouse.modifiers)
        }
    }

    Rectangle {
        anchors.fill: parent
        anchors.topMargin: 1
        anchors.bottomMargin: 1
        radius: Theme.radius
        color: row.selected ? Theme.alpha(row.tint, 0.16) : row.hot ? Theme.raised : "transparent"
        border.width: row.current ? 1 : 0
        border.color: Theme.alpha(row.tint, 0.5)
    }

    // The picture and the checkbox share one slot, so the list keeps a single left edge.
    Rectangle {
        id: tile
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        width: 28
        height: 28
        radius: 7
        color: Theme.raised
        opacity: row.picking ? 0 : row.off ? 0.45 : 1

        Loader {
            anchors.fill: parent
            active: row.item !== null && (!art.item || !art.item.ready)
            sourceComponent: Icon {
                name: "puzzle"
                size: 18
                color: Theme.textDim
            }
        }
        Loader {
            id: art
            anchors.fill: parent
            active: row.item !== null && String(row.item.icon).length > 0
            sourceComponent: Cover {
                radius: 7
                source: row.item ? row.item.icon : ""
                decodeSize: Qt.size(64, 64)
                placeholder: "transparent"
            }
        }
    }
    Loader {
        x: tile.x + Math.round((tile.width - width) / 2)
        anchors.verticalCenter: parent.verticalCenter
        active: row.picking
        sourceComponent: CheckBox {
            checked: row.selected
            focusPolicy: Qt.NoFocus
            onClicked: {
                row.toggled()
                checked = Qt.binding(() => row.selected)
            }
            Accessible.name: qsTr("Select %1").arg(row.item ? row.item.name : "")
        }
    }

    Label {
        id: nameLabel
        x: 50
        y: 6
        width: Math.min(implicitWidth, row.width - x - cluster.width - 28)
        text: row.item ? row.item.name : ""
        role: "strong"
        color: row.off ? Theme.textDim : Theme.text
    }
    Label {
        x: 50
        y: 24
        width: row.width - x - cluster.width - 28
        role: "small"
        color: row.broken ? Theme.danger : Theme.textDim
        text: {
            const it = row.item
            if (!it)
                return ""
            if (row.broken)
                return it.issue
            const who = it.author.length > 0 ? it.author : qsTr("Unknown author")
            return row.hot ? who + "  /  " + it.fileName + "  /  " + InstanceWords.bytes(it.size) : who
        }
    }

    // Everything about the file's state sits together at the right edge, so the
    // name has the room and nothing floats in the middle.
    Row {
        id: cluster
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 12

        Rectangle {
            visible: row.wide && row.item !== null && row.item.group.length > 0
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(104, tagLabel.implicitWidth + 14)
            height: 20
            radius: 5
            color: row.hot || row.selected ? Theme.hover : Theme.raised

            Label {
                id: tagLabel
                anchors.centerIn: parent
                width: Math.min(implicitWidth, 90)
                text: row.item ? row.item.group : ""
                role: "caption"
                color: Theme.textMuted
            }
        }

        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6

            Label {
                width: Math.min(implicitWidth, row.item !== null && row.item.pinned ? 98 : 118)
                anchors.verticalCenter: parent.verticalCenter
                text: row.item ? row.item.version : ""
                role: "meta"
                color: row.off ? Theme.textDisabled : Theme.textMuted
            }
            Icon {
                visible: row.item !== null && row.item.pinned
                anchors.verticalCenter: parent.verticalCenter
                name: "pin"
                size: 12
                color: Theme.textMuted

                HoverHandler {
                    id: pinHover
                }
                Tip {
                    text: qsTr("Pinned. Update all skips it.")
                    shown: pinHover.hovered
                }
            }
        }

        Loader {
            visible: active
            anchors.verticalCenter: parent.verticalCenter
            active: row.item !== null && (row.item.hasUpdate || row.item.updating)
            sourceComponent: T.AbstractButton {
                id: chip
                implicitHeight: 22
                implicitWidth: Math.min(112, chipRow.implicitWidth + 14)
                hoverEnabled: true
                focusPolicy: Qt.NoFocus
                enabled: row.item !== null && !row.item.updating
                onClicked: row.updateRequested()

                Accessible.role: Accessible.Button
                Accessible.name: row.item ? qsTr("Update to %1").arg(row.item.updateVersion) : ""

                contentItem: Item {
                    Row {
                        id: chipRow
                        anchors.centerIn: parent
                        spacing: 5

                        Spinner {
                            visible: row.item !== null && row.item.updating
                            size: 11
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Icon {
                            visible: row.item !== null && !row.item.updating
                            name: "arrow-up"
                            size: 11
                            color: row.tint
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            width: Math.min(implicitWidth, 80)
                            text: row.item ? row.item.updateVersion : ""
                            role: "meta"
                            color: row.tint
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }
                background: Rectangle {
                    radius: 6
                    color: chip.down ? Theme.alpha(row.tint, 0.32) : chip.hovered ? Theme.alpha(row.tint, 0.24) : Theme.alpha(row.tint, 0.14)
                }
                Tip {
                    text: row.item ? qsTr("Update from %1 to %2").arg(row.item.version).arg(row.item.updateVersion) : ""
                    shown: chip.hovered
                }
            }
        }

        Switch {
            objectName: "rowSwitch"
            quiet: true
            anchors.verticalCenter: parent.verticalCenter
            focusPolicy: Qt.NoFocus
            checked: row.item !== null && row.item.enabled
            enabled: row.item !== null
            // The control flips itself on click; hand the decision back to the file's state.
            onToggled: {
                row.switched(checked)
                checked = Qt.binding(() => row.item !== null && row.item.enabled)
            }
            Accessible.name: row.item ? qsTr("%1 enabled").arg(row.item.name) : ""
        }

        // The place for the menu is kept whether or not the pointer is here, so the switch does not move.
        Item {
            anchors.verticalCenter: parent.verticalCenter
            width: 28
            height: 28

            Loader {
                anchors.fill: parent
                active: row.hot
                sourceComponent: IconButton {
                    extent: 28
                    iconName: "ellipsis"
                    tip: qsTr("More")
                    focusPolicy: Qt.NoFocus
                    onClicked: row.menuRequested(row.width - 38, row.height)
                }
            }
        }
    }
}
