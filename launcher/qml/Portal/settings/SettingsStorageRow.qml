import QtQuick
import Portal
import "../Format.js" as Format
import "SettingsText.js" as SettingsText

// One instance, or one archive, in the storage lists: what it is, when it was
// last played, how much room it takes, and what can be done with it. Deleting
// asks first, in the row, so nothing is removed by a stray click.
FocusScope {
    id: line

    // An entry of Storage.instances, or of Storage.archives when `archived` is set.
    property var row: null
    property bool archived: false
    // The biggest size in the list, so the little bars compare across rows.
    property real maxBytes: 1
    property bool first: false
    property bool confirming: false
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
    signal remove()
    signal confirmRemove()
    signal cancelRemove()

    readonly property bool compact: width < 600
    readonly property real actionsWidth: Math.max(compact ? 64 : 124, actionsLoader.width)
    readonly property bool working: progress >= 0
    readonly property bool idleForLong: !archived && row !== null && row.stale === true
    readonly property string when: archived ? qsTr("Archived %1").arg(Format.ago(row.archivedAt).toLowerCase())
                                            : Format.ago(row.lastPlayed)
    readonly property string meta: {
        let text = row.mcVersion + " " + row.loader
        if (archived)
            text += qsTr(", was %1").arg(SettingsText.bytes(row.originalBytes))
        return compact ? text + ", " + when.toLowerCase() : text
    }

    implicitHeight: 58
    Accessible.role: Accessible.Grouping
    Accessible.name: row ? row.name : ""
    Accessible.description: row ? qsTr("%1, %2").arg(SettingsText.bytes(row.bytes)).arg(when) : ""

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

    Rectangle {
        id: plate
        x: 16
        anchors.verticalCenter: parent.verticalCenter
        width: 32
        height: 32
        radius: 8
        color: Theme.sunken
        opacity: line.archived ? 0.7 : 1

        Image {
            anchors.fill: parent
            anchors.margins: 4
            source: line.row ? line.row.icon : ""
            sourceSize: Qt.size(64, 64)
            fillMode: Image.PreserveAspectFit
            asynchronous: true
        }
    }

    // Right edge first: what you can do, then the size, then the date.
    Loader {
        id: actionsLoader
        active: !line.actionsOnHover || hover.hovered || line.current || line.activeFocus
        visible: !line.working && !line.confirming
        anchors.right: parent.right
        anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        sourceComponent: Row {
            spacing: 4

            Button {
                objectName: line.prefix + (line.archived ? "Restore" : "Archive")
                variant: "ghost"
                size: "sm"
                iconName: line.archived ? "archive-restore" : "archive"
                text: line.compact ? "" : line.archived ? qsTr("Restore") : qsTr("Archive")
                tip: line.archived ? qsTr("Unpack it back into your library")
                                   : qsTr("Pack it into one file and take it out of your library. Frees about %1.").arg(SettingsText.bytes(line.row ? line.row.bytes - line.row.archiveBytes : 0))
                onClicked: line.archived ? line.restore() : line.archive()
            }
            IconButton {
                objectName: line.prefix + "Delete"
                extent: 28
                iconName: "trash-2"
                iconSize: 15
                tip: line.archived ? qsTr("Delete this archive") : qsTr("Delete this instance")
                onClicked: line.remove()
            }
        }
    }

    Item {
        id: sizeColumn
        visible: !line.confirming
        width: 78
        height: parent.height
        anchors.right: parent.right
        anchors.rightMargin: line.working ? 14 : line.actionsWidth + 26

        Label {
            id: sizeText
            anchors.right: parent.right
            y: line.working ? 20 : 15
            text: SettingsText.bytes(line.row ? line.row.bytes : 0)
            role: "strong"
            tabular: true
        }
        Rectangle {
            visible: !line.working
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
                color: Theme.textDim
            }
        }
    }

    Label {
        id: whenText
        visible: !line.compact && !line.confirming && !line.working
        anchors.right: sizeColumn.left
        anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        width: 118
        horizontalAlignment: Text.AlignRight
        text: line.when
        role: "small"
        color: line.idleForLong ? Theme.warning : line.row && !line.archived && line.row.lastPlayed <= 0 ? Theme.textDim : Theme.textMuted
    }

    Column {
        id: names
        x: 60
        anchors.verticalCenter: parent.verticalCenter
        width: (line.confirming ? confirmText.x : line.working ? progressBox.x : line.compact ? sizeColumn.x : whenText.x) - 14 - x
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

    Row {
        id: confirmText
        visible: line.confirming
        anchors.right: parent.right
        anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10

        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: line.archived ? qsTr("Delete this archive for good?") : qsTr("Delete for good? Frees %1.").arg(SettingsText.bytes(line.row ? line.row.bytes : 0))
            role: "small"
            color: Theme.textMuted
        }
        Button {
            objectName: line.prefix + "DeleteConfirm"
            variant: "danger"
            size: "sm"
            text: qsTr("Delete")
            onClicked: line.confirmRemove()
        }
        Button {
            variant: "ghost"
            size: "sm"
            text: qsTr("Keep")
            onClicked: line.cancelRemove()
        }
    }
}
