import QtQuick
import Portal

// One thing that is different: a mod added, taken out or moved to another version, in the colours and marks of the list
// a push shows. With `pickable` it can be left out.
// change: { kind: "added" | "updated" | "removed", type, name, from, to, stands }
Item {
    id: row

    property var change: ({})
    property bool pickable: false
    property bool picked: true
    // On the way back to an earlier version.
    property bool back: false
    // One word at the end: what became of it.
    property string outcome: ""
    property color outcomeInk: Theme.textDim

    signal pickRequested(bool on)

    readonly property bool added: change.kind === "added"
    readonly property bool removed: change.kind === "removed"
    readonly property color tone: added ? Theme.positive : removed ? Theme.danger : Theme.info
    // Somebody else changed the same thing in the meantime.
    readonly property bool moved: change.stands === "differs"
    readonly property string versions: removed ? (change.from || "") : added ? (change.to || "") : change.from && change.to ? change.from + "  →  " + change.to : (change.to || "")

    implicitHeight: moved ? 50 : 34

    Accessible.role: Accessible.ListItem
    Accessible.name: (added ? qsTr("Adds %1") : removed ? qsTr("Takes out %1") : qsTr("Changes %1")).arg(change.name || "") + (versions.length > 0 ? ", " + versions : "")

    CheckBox {
        id: box
        visible: row.pickable
        y: 5
        checked: row.picked
        Accessible.name: row.Accessible.name
        onToggled: {
            row.pickRequested(checked)
            // It shows what is chosen, and that is kept by whoever has the list.
            checked = Qt.binding(() => row.picked)
        }
    }
    Rectangle {
        id: mark
        x: row.pickable ? 30 : 0
        y: 7
        width: 20
        height: 20
        radius: 6
        color: Theme.alpha(row.tone, 0.14)

        Icon {
            anchors.centerIn: parent
            name: row.added ? "plus" : row.removed ? "minus" : row.back ? "arrow-down" : "arrow-up"
            size: 12
            color: row.tone
        }
    }
    Label {
        id: nameLabel
        x: mark.x + 30
        y: 17 - height / 2
        width: Math.min(implicitWidth, Math.max(60, parent.width - x - (outcomeLabel.visible ? outcomeLabel.implicitWidth + 12 : 0) - Math.min(versionLabel.implicitWidth, 190) - 10))
        text: row.change.name || ""
        role: "strong"
        color: row.removed || (row.pickable && !row.picked) ? Theme.textMuted : Theme.text
    }
    Label {
        id: versionLabel
        anchors.left: nameLabel.right
        anchors.leftMargin: 10
        anchors.baseline: nameLabel.baseline
        width: Math.max(0, Math.min(implicitWidth, parent.width - x - (outcomeLabel.visible ? outcomeLabel.implicitWidth + 12 : 0)))
        text: row.versions
        role: "meta"
        color: Theme.textDim
    }
    Label {
        id: outcomeLabel
        visible: text.length > 0
        anchors.right: parent.right
        anchors.baseline: nameLabel.baseline
        text: row.outcome
        role: "small"
        color: row.outcomeInk
    }
    Label {
        visible: row.moved
        x: nameLabel.x
        y: 28
        width: parent.width - x
        text: row.change.state === "live" ? qsTr("You changed this too. Making it a version uses this one.") : row.removed ? qsTr("The pack has another version of it by now") : qsTr("The pack changed this too in the meantime. Taking it in uses this one.")
        role: "small"
        color: Theme.warning
    }
}
