import QtQuick
import Portal
import Portal.Backend
import "PeopleWords.js" as PeopleWords

// Only the player sees the active and away split.
Column {
    id: sources

    property var life: ({})            // People.life
    property color tone: Theme.accent

    readonly property real measured: (life.on || 0) + (life.off || 0)
    readonly property var folder: life.folder || ({})
    property bool open: false

    spacing: 0
    visible: (life.total || 0) >= 3600 || folder.on === true

    // ---- Hands on, hands off

    Column {
        visible: sources.measured >= 3600
        width: parent.width
        spacing: 8
        bottomPadding: 22

        Accessible.role: Accessible.StaticText
        Accessible.name: hands.text + ". " + away.text

        Item {
            width: parent.width
            height: 20

            Label {
                id: hands
                text: qsTr("Active %1").arg(PeopleWords.hoursLong(sources.life.on || 0))
                role: "strong"
                tabular: true
            }
            Label {
                id: away
                anchors.right: parent.right
                text: qsTr("Away %1").arg(PeopleWords.hoursLong(sources.life.off || 0))
                color: Theme.textMuted
                tabular: true
            }
        }
        Row {
            width: parent.width
            height: 6
            spacing: 2

            Rectangle {
                width: Math.round((parent.width - 2) * (sources.life.on || 0) / Math.max(1, sources.measured))
                height: 6
                radius: 3
                color: sources.tone
            }
            Rectangle {
                width: Math.max(0, parent.width - 2 - Math.round((parent.width - 2) * (sources.life.on || 0) / Math.max(1, sources.measured)))
                height: 6
                radius: 3
                color: Theme.mix(sources.tone, Theme.window, Theme.dark ? 0.7 : 0.62)
            }
        }
        Label {
            width: Math.min(parent.width, 640)
            text: qsTr("Away starts five minutes after your last input, or when another window is in front. If Portal can't read your controller, long stretches without input count as neither. All of it counts as play time, and other players can't see this.")
            role: "small"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.25
        }
    }

    // ---- Where each hour comes from

    Button {
        id: opener
        objectName: "lifeSources"
        visible: sources.visible
        x: -10
        variant: "ghost"
        size: "sm"
        iconName: sources.open ? "chevron-up" : "chevron-down"
        text: qsTr("Where these hours come from")
        Accessible.checkable: true
        Accessible.checked: sources.open
        onClicked: sources.open = !sources.open
    }
    Column {
        visible: sources.open
        width: parent.width
        topPadding: 10
        spacing: 14

        Label {
            width: parent.width
            text: qsTr("Portal counts the time you play through this launcher. Importing a pack or a world doesn’t add its old hours.")
            role: "small"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        Label {
            visible: (sources.life.pcs || 0) > 1
            width: parent.width
            text: qsTr("Combined from %1 PCs.").arg(sources.life.pcs)
            role: "small"
            color: Theme.textMuted
        }
        Button {
            visible: sources.folder.on === true
            objectName: "lifeFolderOff"
            x: -10
            variant: "ghost"
            size: "sm"
            text: qsTr("Stop reading Minecraft's own folder")
            onClicked: People.readOwnFolder(false)
        }
    }
}
