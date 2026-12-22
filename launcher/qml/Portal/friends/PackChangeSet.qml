import QtQuick
import Portal
import "../Format.js" as Format

// What one friend sent at one time: who, when, why, and the things in it. The owner takes them in or leaves them, all or
// one by one; whoever sent them can take them back.
Rectangle {
    id: card

    property var entry: ({ items: [] })
    property bool owner: false
    property bool busy: false
    // The ones not to take, by their number.
    property var skipped: []

    signal taken(int n, var items)
    signal declined(int n, var items)
    signal takenBack(int n)

    readonly property var open: entry.items.filter(i => i.state === "waiting")
    readonly property var chosen: open.filter(i => skipped.indexOf(i.index) < 0).map(i => i.index)

    implicitHeight: column.height + 28
    radius: Theme.radiusLg
    color: Theme.window
    border.width: 1
    border.color: Theme.line

    Column {
        id: column
        x: 14
        y: 14
        width: parent.width - 28
        spacing: 10

        Item {
            width: parent.width
            height: 32

            FriendAvatar {
                id: face
                size: 32
                name: card.entry.by || ""
                minecraftUuid: card.entry.uuid || ""
                bust: (card.entry.uuid || "").length > 0
                ringColor: card.color
            }
            Column {
                anchors.left: face.right
                anchors.leftMargin: 12
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1

                Label {
                    width: parent.width
                    text: card.entry.me ? qsTr("You") : card.entry.by && card.entry.by.length > 0 ? card.entry.by : qsTr("Somebody who has left")
                    role: "strong"
                }
                Label {
                    width: parent.width
                    text: Format.ago(card.entry.at)
                    role: "small"
                    color: Theme.textDim
                }
            }
        }
        Label {
            visible: text.length > 0
            width: parent.width
            text: card.entry.why || ""
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            maximumLineCount: 4
        }
        Column {
            width: parent.width

            Repeater {
                model: card.entry.items

                PackChangeRow {
                    required property var modelData
                    width: parent.width
                    change: modelData
                    pickable: card.owner && modelData.state === "waiting" && card.open.length > 1
                    picked: card.skipped.indexOf(modelData.index) < 0
                    outcome: modelData.state === "in" ? qsTr("In version %1").arg(modelData.version) : modelData.state === "no" ? qsTr("Left out") : modelData.state === "back" ? qsTr("Taken back") : modelData.state === "live" ? qsTr("Everybody has it") : ""
                    outcomeInk: modelData.state === "in" || modelData.state === "live" ? Theme.positive : Theme.textDim
                    onPickRequested: on => card.skipped = on ? card.skipped.filter(i => i !== modelData.index) : card.skipped.concat([modelData.index])
                }
            }
        }
        Row {
            anchors.right: parent.right
            spacing: 8

            Button {
                visible: card.owner && card.open.length > 0
                size: "sm"
                variant: "ghost"
                text: card.chosen.length === card.open.length ? qsTr("Leave it out") : qsTr("Leave out %1").arg(card.chosen.length)
                enabled: card.chosen.length > 0 && !card.busy
                onClicked: card.declined(card.entry.n, card.chosen)
            }
            Button {
                objectName: "crewTake-" + card.entry.n
                visible: card.owner && card.open.length > 0
                size: "sm"
                text: card.chosen.length === card.open.length ? qsTr("Take it in") : qsTr("Take in %1").arg(card.chosen.length)
                enabled: card.chosen.length > 0 && !card.busy
                onClicked: card.taken(card.entry.n, card.chosen)
            }
            Button {
                objectName: "crewBack-" + card.entry.n
                visible: (!card.owner && card.entry.me === true && card.open.length > 0) || ((card.owner || card.entry.me === true) && card.entry.live > 0)
                size: "sm"
                variant: "ghost"
                enabled: !card.busy
                text: card.owner ? qsTr("Take it out") : qsTr("Take back")
                tip: card.entry.live > 0 ? qsTr("Everybody goes back to what the pack had before") : ""
                onClicked: card.takenBack(card.entry.n)
            }
        }
    }
}
