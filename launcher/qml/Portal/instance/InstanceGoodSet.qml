import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords

// After a crash: the last set of mods that closed the game cleanly, and what
// going back to it would change. The files are put back, and History can undo it.
Rectangle {
    id: card

    property var snapshot: null
    property var diff: []

    signal goBack()

    readonly property int shown: 3
    readonly property string setName: snapshot ? InstanceWords.workingSetName(snapshot.when) : ""

    implicitHeight: body.height + 28
    radius: Theme.radius
    color: Theme.raised
    border.width: 1
    border.color: Theme.line

    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Go back to %1").arg(setName)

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
                width: parent.width - goButton.width - parent.spacing
                spacing: 2

                Label {
                    width: parent.width
                    text: qsTr("Go back to %1").arg(card.setName)
                    role: "strong"
                }
                Label {
                    width: parent.width
                    text: card.snapshot ? qsTr("Saved when the game last closed cleanly, %1. It changes %2.").arg(Qt.locale().toString(new Date(card.snapshot.when), "ddd d MMM, HH:mm")).arg(Format.count(card.diff.length, qsTr("1 mod"), qsTr("%1 mods"))) : ""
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
                text: qsTr("Go back")
                onClicked: card.goBack()
            }
        }

        Column {
            width: parent.width
            spacing: 2

            Repeater {
                model: card.diff.slice(0, card.shown)

                Item {
                    id: change

                    required property var modelData

                    width: parent.width
                    height: 22

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - versions.width - 12
                        text: change.modelData.name
                        role: "small"
                    }
                    Row {
                        id: versions
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6

                        Label {
                            visible: change.modelData.kind === "version"
                            text: change.modelData.from
                            role: "meta"
                            color: Theme.textDim
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Icon {
                            visible: change.modelData.kind === "version"
                            name: "arrow-right"
                            size: 11
                            color: Theme.textDim
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            text: change.modelData.kind === "version" ? change.modelData.to : change.modelData.kind === "on" ? qsTr("Turned on") : qsTr("Turned off")
                            role: "meta"
                            color: Theme.text
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }
            }
            Label {
                visible: card.diff.length > card.shown
                text: qsTr("and %1 more").arg(card.diff.length - card.shown)
                role: "small"
                color: Theme.textDim
            }
        }
    }
}
