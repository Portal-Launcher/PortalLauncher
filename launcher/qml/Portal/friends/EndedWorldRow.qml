import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social

// A shared world that ended and still lies in Google Drive: until which day, and the way back to this PC. The buttons
// go below the words where the column is narrow.
Item {
    id: row

    // As SharedWorlds.drive.resting has it; empty while the list gets shorter.
    property var world: ({})
    // Nothing comes below it, so it has no line there.
    property bool last: false
    signal deleteAsked()

    readonly property bool there: world.id !== undefined
    readonly property bool getting: there && world.getting === true
    readonly property string problem: there ? world.problem || "" : ""
    // Its day has come, and nobody could delete it: that takes the account it lies in.
    readonly property bool late: there && world.until < Date.now()
    readonly property bool roomy: width >= words.wanted + buttons.width + 24
    readonly property string line: !there ? ""
        : problem.length > 0 ? problem
        : getting ? (world.left ? qsTr("Getting it back. %1 left.").arg(world.left) : qsTr("Getting it back"))
        : late ? qsTr("Still in Google Drive. It's deleted when %1 is connected again.").arg(world.address)
        : qsTr("In Google Drive until %1, %2").arg(Social.day(world.until)).arg(Social.bytes(world.bytes))

    implicitHeight: (roomy ? Math.max(words.height, buttons.height) : words.height + 10 + buttons.height) + 24

    Accessible.role: Accessible.Grouping
    Accessible.name: there ? world.name : ""
    Accessible.description: line

    Column {
        id: words
        // Room for the line without the name, so that a long name doesn't move the buttons.
        readonly property real wanted: 300
        y: row.roomy ? Math.round((row.height - height) / 2) : 12
        width: row.roomy ? row.width - buttons.width - 24 : row.width
        spacing: row.getting ? 6 : 3

        Label {
            width: parent.width
            text: row.there ? row.world.name : ""
            role: "strong"
        }
        Label {
            width: parent.width
            text: row.line
            role: "small"
            color: row.problem.length > 0 ? Theme.warning : Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        ProgressBar {
            visible: row.getting && row.problem.length === 0
            width: parent.width
            implicitHeight: 3
            indeterminate: !row.there || !(row.world.progress >= 0)
            value: row.there ? Math.max(0, row.world.progress) : 0
        }
    }
    Flow {
        id: buttons
        // In one line while there is room for it.
        readonly property real oneLine: (drop.visible ? drop.implicitWidth + spacing : 0) + back.implicitWidth
        x: row.roomy ? row.width - width : 0
        y: row.roomy ? Math.round((row.height - height) / 2) : words.y + words.height + 10
        width: Math.min(oneLine, row.width)
        spacing: 8

        Button {
            id: back
            objectName: row.there ? "endedWorldBack-" + row.world.id : ""
            size: "sm"
            text: row.getting ? qsTr("Stop") : qsTr("Get it back")
            Accessible.name: !row.there ? text : row.getting ? qsTr("Stop getting %1 back").arg(row.world.name) : qsTr("Get %1 back").arg(row.world.name)
            onClicked: row.getting ? SharedWorlds.stopBack(row.world.id) : SharedWorlds.getBack(row.world.id)
        }
        Button {
            id: drop
            objectName: row.there ? "endedWorldDelete-" + row.world.id : ""
            visible: !row.getting
            size: "sm"
            variant: "ghost"
            text: qsTr("Delete now")
            Accessible.name: row.there ? qsTr("Delete %1 from Google Drive now").arg(row.world.name) : text
            onClicked: row.deleteAsked()
        }
    }
    Rectangle {
        visible: !row.last
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.line
    }
}
