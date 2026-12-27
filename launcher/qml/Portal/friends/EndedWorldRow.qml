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
    signal stopAsked()

    readonly property bool there: world.id !== undefined
    readonly property bool getting: there && world.getting === true
    readonly property string problem: there ? world.problem || "" : ""
    // Asked for and not here yet: until then it isn't deleted, whatever its day was.
    readonly property bool wanted: there && world.wanted === true
    // Its day has come, and nobody could delete it: that takes the account it lies in.
    readonly property bool late: there && world.until > 0 && world.until < Date.now()
    readonly property bool stays: wanted && late && world.bytes > 0
    readonly property bool roomy: width >= words.wanted + buttons.width + 24
    // Nothing of it is left there, so the row can only go.
    readonly property bool empty: there && world.empty === true
    readonly property string line: !there ? ""
        : problem.length > 0 ? problem
        : world.here && !wanted ? qsTr("A complete copy of this world is still on this PC.")
        : getting ? (world.left ? qsTr("Getting it back. %1 left.").arg(world.left) : qsTr("Getting it back"))
        : stays ? staysLine
        : late ? qsTr("Still in Google Drive. It's deleted when %1 is connected again.").arg(world.address)
        : world.older > 0 ? qsTr("You have the save from %1. The newer ones are gone. In Google Drive until %2, %3").arg(Social.day(world.older)).arg(Social.day(world.until)).arg(Social.bytes(world.bytes))
        : qsTr("In Google Drive until %1, %2").arg(Social.day(world.until)).arg(Social.bytes(world.bytes))

    readonly property string staysLine: qsTr("It stays in Google Drive until you have it back.")
    // Under that, each in a line of its own: the save before the newest one, and what holds for its day.
    readonly property string more: {
        if (!there)
            return ""
        const lines = []
        if (world.offered)
            lines.push(world.before > 0 ? qsTr("Google Drive also has the save from %1.").arg(Social.day(world.before)) : qsTr("Google Drive also has an older save."))
        if (world.have > 0)
            lines.push(qsTr("You have the save from %1.").arg(Social.day(world.have)))
        else if (world.have < 0)
            lines.push(qsTr("You have an older save of it."))
        if (stays && line !== staysLine)
            lines.push(staysLine)
        return lines.join("\n")
    }

    implicitHeight: (roomy ? Math.max(words.height, buttons.height) : words.height + 10 + buttons.height) + 24

    Accessible.role: Accessible.Grouping
    Accessible.name: there ? world.name : ""
    Accessible.description: more.length > 0 ? [line, more].join("\n") : line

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
        Label {
            visible: row.more.length > 0
            width: parent.width
            text: row.more
            role: "small"
            color: Theme.textMuted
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
        readonly property real oneLine: (before.visible ? before.implicitWidth + spacing : 0) + (drop.visible ? drop.implicitWidth + spacing : 0) + back.implicitWidth
        x: row.roomy ? row.width - width : 0
        y: row.roomy ? Math.round((row.height - height) / 2) : words.y + words.height + 10
        width: Math.min(oneLine, row.width)
        spacing: 8

        Button {
            id: before
            objectName: row.there ? "endedWorldBefore-" + row.world.id : ""
            visible: row.there && row.world.offered === true
            size: "sm"
            text: qsTr("Get the save before it")
            Accessible.name: row.there ? qsTr("Get the save of %1 from before the newest one").arg(row.world.name) : text
            onClicked: SharedWorlds.getBefore(row.world.id)
        }
        Button {
            id: back
            objectName: row.there ? "endedWorldBack-" + row.world.id : ""
            size: "sm"
            text: row.empty ? qsTr("Remove from this list") : row.getting ? qsTr("Stop") : qsTr("Get it back")
            Accessible.name: !row.there ? text : row.empty ? qsTr("Remove %1 from this list").arg(row.world.name) : row.getting ? qsTr("Stop getting %1 back").arg(row.world.name) : qsTr("Get %1 back").arg(row.world.name)
            onClicked: {
                if (row.empty)
                    SharedWorlds.stopBack(row.world.id)
                else if (row.getting)
                    row.stopAsked()
                else
                    SharedWorlds.getBack(row.world.id)
            }
        }
        Button {
            id: drop
            objectName: row.there ? "endedWorldDelete-" + row.world.id : ""
            visible: !row.getting && !row.empty
            size: "sm"
            variant: "ghost"
            text: qsTr("Delete now")
            Accessible.name: !row.there ? text : row.world.here ? qsTr("Delete %1 now").arg(row.world.name) : qsTr("Delete %1 from Google Drive now").arg(row.world.name)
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
