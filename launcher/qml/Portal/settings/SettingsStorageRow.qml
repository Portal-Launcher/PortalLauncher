import QtQuick
import Portal
import "../Format.js" as Format
import "SettingsText.js" as SettingsText

// One instance, or one archive, in the storage lists: what it is, when it was
// last played, how much room it takes, and what can be done with it. Removing
// goes to the recycle bin and can be undone, so it does not ask first.
FocusScope {
    id: line

    // An entry of Storage.instances, or of Storage.archives when `archived` is set.
    property var row: null
    property bool archived: false
    // The biggest size in the list, so the little bars compare across rows.
    property real maxBytes: 1
    property bool first: false
    // The row the keyboard is on: drawn like a hovered one, with its buttons.
    property bool current: false
    // In a long list the buttons are only built for the row under the pointer
    // or the one with keyboard focus, which keeps scrolling light.
    property bool actionsOnHover: false
    // Names for the controls, so scripted runs can tell the two lists apart.
    property string prefix: "storage"
    // 0..1 while Storage is packing or unpacking this one, -1 when idle.
    property real progress: -1

    signal archive()
    signal restore()
    signal recycle()

    // In a list that keeps the keyboard itself (the storage dialog's): Right goes from the
    // row into its buttons, Left from the first button back out, and Up and Down from a
    // button ask for the same button on the row above or below.
    property bool listKeys: false
    signal leaveActions()
    signal stepRows(int by, int slot)

    // Puts the keyboard on one of the row's buttons, 0 the first; false when none is there.
    function focusActions(slot) {
        const buttons = actionsLoader.item ? actionsLoader.item.children : []
        const button = buttons[Math.min(slot, buttons.length - 1)]
        if (!button || !button.enabled || !line.visible || line.working)
            return false
        button.forceActiveFocus(Qt.TabFocusReason)
        return true
    }

    readonly property bool compact: width < 600
    readonly property real actionsWidth: Math.max(compact ? 64 : 124, actionsLoader.width)
    readonly property bool working: progress >= 0
    // An archive on a drive that is not connected. Nothing can be done with it until it is.
    readonly property bool away: archived && row !== null && row.away === true
    // Its size has not been measured yet.
    readonly property bool pending: !archived && row !== null && row.pending === true
    readonly property bool idleForLong: !archived && row !== null && row.stale === true
    readonly property string when: archived ? qsTr("Archived %1").arg(Format.agoInside(row.archivedAt))
                                            : Format.ago(row.lastPlayed)
    readonly property string meta: {
        if (away)
            return qsTr("On drive %1, which isn't connected").arg(row.drive)
        let text = row.mcVersion + " " + row.loader
        if (archived) {
            text += row.originalBytes > 0 ? qsTr(", was %1").arg(SettingsText.bytes(row.originalBytes)) : ""
            if (row.elsewhere > 0)
                text += qsTr(", %Ln mods are downloaded again", "", row.elsewhere)
        }
        // Its size is what is its own; the mods it shares are stored once and counted with the shared files.
        else if (row.sharedBytes > 0)
            text += qsTr(", uses %1 of shared mods").arg(SettingsText.bytes(row.sharedBytes))
        return compact ? text + ", " + when.toLowerCase() : text
    }

    implicitHeight: 58
    Accessible.role: Accessible.ListItem
    Accessible.name: row ? row.name : ""
    Accessible.description: away ? meta : row ? qsTr("%1, %2").arg(pending ? qsTr("size not measured yet") : SettingsText.bytes(row.bytes)).arg(when) : ""
    Accessible.selected: current

    HoverHandler {
        id: hover
    }

    Rectangle {
        visible: !line.first
        x: 16
        width: parent.width - 32
        height: 1
        color: Theme.line
    }
    Rectangle {
        anchors.fill: parent
        anchors.margins: 4
        radius: Theme.radius
        color: Theme.raised
        opacity: hover.hovered || line.current || line.activeFocus ? 1 : 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.instant }
        }
    }

    PackIcon {
        id: plate
        x: 16
        anchors.verticalCenter: parent.verticalCenter
        width: 32
        height: 32
        source: line.row ? line.row.icon : ""
        opacity: line.archived ? 0.7 : 1
    }

    // Right edge first: what you can do, then the size, then the date.
    Loader {
        id: actionsLoader
        active: !line.actionsOnHover || hover.hovered || line.current || line.activeFocus
        visible: !line.working
        anchors.right: parent.right
        anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        sourceComponent: Row {
            spacing: 4

            Button {
                objectName: line.prefix + (line.archived ? "Restore" : "Archive")
                variant: "ghost"
                size: "sm"
                enabled: !line.away
                iconName: line.archived ? "archive-restore" : "archive"
                text: line.compact ? "" : line.archived ? qsTr("Restore") : qsTr("Archive")
                tip: line.archived ? qsTr("Unpack it back into your library")
                                   : qsTr("Pack it into one file and take it out of your library")
                onClicked: line.archived ? line.restore() : line.archive()
                Keys.onLeftPressed: event => {
                    event.accepted = line.listKeys
                    if (event.accepted)
                        line.leaveActions()
                }
                Keys.onRightPressed: event => {
                    event.accepted = line.listKeys
                    if (event.accepted)
                        line.focusActions(1)
                }
                Keys.onUpPressed: event => {
                    event.accepted = line.listKeys
                    if (event.accepted)
                        line.stepRows(-1, 0)
                }
                Keys.onDownPressed: event => {
                    event.accepted = line.listKeys
                    if (event.accepted)
                        line.stepRows(1, 0)
                }
            }
            IconButton {
                objectName: line.prefix + "Recycle"
                enabled: !line.away
                extent: 28
                iconName: "trash-2"
                iconSize: 15
                tip: line.archived ? (Qt.platform.os === "windows" ? qsTr("Move this archive to the recycle bin") : qsTr("Move this archive to the trash")) : (Qt.platform.os === "windows" ? qsTr("Move this instance to the recycle bin") : qsTr("Move this instance to the trash"))
                onClicked: line.recycle()
                Keys.onRightPressed: event => event.accepted = line.listKeys
                Keys.onLeftPressed: event => {
                    event.accepted = line.listKeys
                    if (event.accepted)
                        line.focusActions(0)
                }
                Keys.onUpPressed: event => {
                    event.accepted = line.listKeys
                    if (event.accepted)
                        line.stepRows(-1, 1)
                }
                Keys.onDownPressed: event => {
                    event.accepted = line.listKeys
                    if (event.accepted)
                        line.stepRows(1, 1)
                }
            }
        }
    }

    Item {
        id: sizeColumn
        width: 78
        height: parent.height
        anchors.right: parent.right
        anchors.rightMargin: line.working ? 14 : line.actionsWidth + 26

        Label {
            id: sizeText
            anchors.right: parent.right
            y: line.working ? 20 : 15
            text: line.pending ? qsTr("Measuring") : SettingsText.bytes(line.row ? line.row.bytes : 0)
            role: line.pending ? "small" : "strong"
            color: line.pending ? Theme.textDim : Theme.text
            tabular: true
        }
        Rectangle {
            visible: !line.working && !line.pending
            anchors.right: parent.right
            y: 36
            width: 56
            height: 3
            radius: 1.5
            color: Theme.pressed

            Rectangle {
                width: Math.max(3, parent.width * Math.min(1, line.row ? line.row.bytes / Math.max(1, line.maxBytes) : 0))
                height: parent.height
                radius: 1.5
                color: line.archived ? SettingsUi.storageColors.archives : SettingsUi.storageColors.instances
            }
        }
    }

    Label {
        id: whenText
        visible: !line.compact && !line.working
        anchors.right: sizeColumn.left
        anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(118, Math.min(170, Math.ceil(implicitWidth)))
        horizontalAlignment: Text.AlignRight
        text: line.when
        role: "small"
        color: line.idleForLong ? Theme.warning : line.row && !line.archived && line.row.lastPlayed <= 0 ? Theme.textDim : Theme.textMuted
    }

    Column {
        id: names
        x: 60
        anchors.verticalCenter: parent.verticalCenter
        width: (line.working ? progressBox.x : line.compact ? sizeColumn.x : whenText.x) - 14 - x
        spacing: 2

        Label {
            width: parent.width
            text: line.row ? line.row.name : ""
            role: "strong"
            elide: Text.ElideRight
        }
        Label {
            width: parent.width
            text: line.meta
            role: "small"
            color: Theme.textMuted
        }
    }

    Item {
        id: progressBox
        visible: line.working
        anchors.right: sizeColumn.left
        anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        width: 130
        height: 30

        Label {
            width: parent.width
            text: line.archived ? qsTr("Unpacking") : qsTr("Packing")
            role: "small"
            color: Theme.textMuted
        }
        ProgressBar {
            y: 20
            width: parent.width
            value: Math.max(0, line.progress)
        }
    }
}
