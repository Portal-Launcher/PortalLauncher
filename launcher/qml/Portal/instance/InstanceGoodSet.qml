import QtQuick
import Portal
import Portal.Backend
import "InstanceWords.js" as InstanceWords

// After a crash: when the instance last ran well, and what is different since. All of it can be put back at once or
// line by line, and History can undo it.
Rectangle {
    id: card

    property var snapshot: null
    property var diff: []
    // Something is being changed already, or the game is running.
    property bool busy: false

    signal goBack()
    signal putBack(var line)

    readonly property int shown: 3
    property bool all: false
    readonly property var lines: all ? diff : diff.slice(0, shown)
    readonly property int canPutBack: diff.filter(d => d.back).length
    readonly property string worked: snapshot ? InstanceWords.worked(snapshot) : ""

    onSnapshotChanged: all = false

    implicitHeight: body.height + 28
    radius: Theme.radius
    color: Theme.raised
    border.width: 1
    border.color: Theme.line

    Accessible.role: Accessible.Grouping
    Accessible.name: worked
    Accessible.description: qsTr("Different since then: %1").arg(InstanceWords.sinceSummary(diff, diff.length))

    Icon {
        x: 14
        y: 15
        name: "history"
        size: 16
        color: Theme.textMuted
    }

    Column {
        id: body
        x: 40
        y: 14
        width: parent.width - x - 14
        spacing: 10

        Row {
            width: parent.width
            spacing: 12

            Column {
                width: parent.width - (goButton.visible ? goButton.width + parent.spacing : 0)
                spacing: 2

                Label {
                    objectName: "goodSetWorked"
                    width: parent.width
                    text: card.worked
                    role: "strong"
                }
                Label {
                    width: parent.width
                    text: qsTr("This is different since then. It need not be the cause.")
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.25
                }
            }
            Button {
                id: goButton
                objectName: "goBack"
                visible: card.canPutBack > 1
                enabled: !card.busy
                text: qsTr("Put it all back")
                onClicked: card.goBack()
            }
        }

        Column {
            width: parent.width
            spacing: 2

            Repeater {
                model: card.lines

                Item {
                    id: change

                    required property var modelData
                    required property int index

                    width: parent.width
                    height: 28

                    HoverHandler {
                        id: changeHover
                    }
                    Tip {
                        text: change.modelData.files && change.modelData.files.length > 0 ? change.modelData.files.slice(0, 12).join("\n") : what.truncated ? what.text : ""
                        shown: changeHover.hovered || back.visualFocus
                    }
                    Label {
                        id: what
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - (back.visible ? back.width + 12 : 0)
                        text: change.modelData.said
                        role: "small"
                    }
                    Button {
                        id: back
                        objectName: "putBack-" + change.index
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        visible: change.modelData.back
                        enabled: !card.busy
                        size: "sm"
                        variant: "ghost"
                        text: qsTr("Put back")
                        Accessible.name: qsTr("Put back: %1").arg(change.modelData.said)
                        onClicked: card.putBack(change.modelData)
                    }
                }
            }
            Button {
                objectName: "goodSetMore"
                visible: card.diff.length > card.shown
                size: "sm"
                variant: "ghost"
                text: card.all ? qsTr("Show less") : qsTr("Show %1 more").arg(card.diff.length - card.shown)
                onClicked: card.all = !card.all
            }
        }
    }
}
