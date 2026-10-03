import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social

// Friend requests waiting for an answer, and the ones you sent.
Column {
    id: block

    // The request whose Accept is violet, when nothing else on the page matters more.
    property string primaryId: ""

    readonly property int total: Friends.requests.length + Friends.outgoing.length
    // Known from the counts, so a list that holds this as its header does not
    // start scrolled past it while the rows are still being laid out.
    readonly property real wanted: total > 0 ? 48 + total * 52 : 0

    visible: total > 0
    spacing: 0

    Item {
        width: parent.width
        height: 34

        Row {
            x: 10
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 9
            spacing: 8

            Label {
                text: qsTr("Requests")
                role: "title"
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: block.total
                role: "small"
                tabular: true
                color: Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }

    Panel {
        width: parent.width
        height: rows.height + 8

        Column {
            id: rows
            y: 4
            width: parent.width

            Repeater {
                model: Friends.requests

                Item {
                    id: incoming

                    required property var modelData

                    width: rows.width
                    height: 52

                    Accessible.role: Accessible.ListItem
                    Accessible.name: qsTr("%1 wants to be friends").arg(modelData.name)

                    FriendAvatar {
                        x: 12
                        anchors.verticalCenter: parent.verticalCenter
                        size: 32
                        name: incoming.modelData.name
                        image: String(incoming.modelData.avatar)
                    }
                    Label {
                        x: 56
                        y: 9
                        width: buttons.x - x - 10
                        text: incoming.modelData.name
                        role: "strong"
                        font.weight: Font.DemiBold
                    }
                    Label {
                        x: 56
                        y: 28
                        width: buttons.x - x - 10
                        text: qsTr("Wants to be friends, sent %1").arg(Social.ago(incoming.modelData.sentAt))
                        role: "small"
                        color: Theme.textMuted
                    }
                    Row {
                        id: buttons
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6

                        Button {
                            objectName: "requestAccept-" + incoming.modelData.userId
                            size: "sm"
                            variant: block.primaryId === incoming.modelData.userId ? "primary" : "secondary"
                            text: qsTr("Accept")
                            Accessible.name: qsTr("Accept %1").arg(incoming.modelData.name)
                            onClicked: Friends.accept(incoming.modelData.userId)
                        }
                        Button {
                            size: "sm"
                            variant: "ghost"
                            text: qsTr("Decline")
                            Accessible.name: qsTr("Decline %1").arg(incoming.modelData.name)
                            onClicked: Friends.decline(incoming.modelData.userId)
                        }
                    }
                }
            }

            Repeater {
                model: Friends.outgoing

                Item {
                    id: sent

                    required property var modelData

                    width: rows.width
                    height: 52

                    Accessible.role: Accessible.ListItem
                    Accessible.name: qsTr("Request sent to %1").arg(modelData.name)

                    FriendAvatar {
                        x: 12
                        anchors.verticalCenter: parent.verticalCenter
                        size: 32
                        name: sent.modelData.name
                        image: String(sent.modelData.avatar)
                        opacity: 0.7
                    }
                    Label {
                        x: 56
                        y: 9
                        width: cancel.x - x - 10
                        text: sent.modelData.name
                        role: "strong"
                        color: Theme.textMuted
                    }
                    Label {
                        x: 56
                        y: 28
                        width: cancel.x - x - 10
                        text: qsTr("You asked %1. Waiting for an answer.").arg(Social.ago(sent.modelData.sentAt))
                        role: "small"
                        color: Theme.textDim
                    }
                    Button {
                        id: cancel
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        variant: "ghost"
                        text: qsTr("Cancel")
                        Accessible.name: qsTr("Cancel request to %1").arg(sent.modelData.name)
                        onClicked: Friends.cancelRequest(sent.modelData.userId)
                    }
                }
            }
        }
    }

    Item {
        width: 1
        height: 6
    }
}
