import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social

// Friend requests waiting for an answer, and the ones you sent. Laid out like
// the friend rows below it (same plate, same avatar, same right edge for the
// buttons) so the page reads as one list.
Column {
    id: block

    // The request whose Accept is violet, when nothing else on the page matters more.
    property string primaryId: ""

    readonly property int total: Friends.requests.length + Friends.outgoing.length
    // Known from the counts, so a list that holds this as its header does not
    // start scrolled past it while the rows are still being laid out.
    readonly property real wanted: total > 0 ? 40 + total * 56 : 0

    visible: total > 0
    spacing: 0

    component Line: Item {
        id: line

        property string name
        property string avatar
        property string status
        property color statusColor: Theme.textMuted
        property bool quiet: false
        default property alias buttons: buttonRow.data

        width: parent.width
        height: 56

        HoverHandler {
            id: hover
        }

        Rectangle {
            anchors.fill: parent
            anchors.topMargin: 2
            anchors.bottomMargin: 2
            radius: Theme.radius
            color: hover.hovered ? Theme.raised : "transparent"

            Behavior on color {
                ColorAnimation { duration: Theme.instant }
            }
        }
        FriendAvatar {
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            size: 36
            name: line.name
            image: line.avatar
            opacity: line.quiet ? 0.7 : 1
        }
        Label {
            x: 58
            y: 10
            width: Math.max(40, buttonRow.x - x - 12)
            text: line.name
            role: "strong"
            font.weight: Font.DemiBold
            color: line.quiet ? Theme.textMuted : Theme.text
        }
        Label {
            x: 58
            y: 30
            width: Math.max(40, buttonRow.x - x - 12)
            text: line.status
            role: "small"
            color: line.statusColor
        }
        Row {
            id: buttonRow
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
        }
    }

    FriendSectionHeader {
        width: parent.width
        title: qsTr("Requests")
        count: block.total
        foldable: false
        glyph: "user-plus"
    }

    Repeater {
        model: Friends.requests

        Line {
            id: incoming

            required property var modelData

            name: modelData.name
            avatar: String(modelData.avatar)
            status: qsTr("Wants to be friends, sent %1").arg(Social.ago(modelData.sentAt))

            Accessible.role: Accessible.ListItem
            Accessible.name: qsTr("%1 wants to be friends").arg(modelData.name)

            Button {
                size: "sm"
                variant: "ghost"
                text: qsTr("Decline")
                Accessible.name: qsTr("Decline %1").arg(incoming.modelData.name)
                onClicked: Friends.decline(incoming.modelData.userId)
            }
            Button {
                objectName: "requestAccept-" + incoming.modelData.userId
                size: "sm"
                variant: block.primaryId === incoming.modelData.userId ? "primary" : "secondary"
                text: qsTr("Accept")
                Accessible.name: qsTr("Accept %1").arg(incoming.modelData.name)
                onClicked: Friends.accept(incoming.modelData.userId)
            }
        }
    }

    Repeater {
        model: Friends.outgoing

        Line {
            id: sent

            required property var modelData

            name: modelData.name
            avatar: String(modelData.avatar)
            status: qsTr("You asked %1. Waiting for an answer.").arg(Social.ago(modelData.sentAt))
            statusColor: Theme.textDim
            quiet: true

            Accessible.role: Accessible.ListItem
            Accessible.name: qsTr("Request sent to %1").arg(modelData.name)

            Button {
                size: "sm"
                text: qsTr("Cancel")
                Accessible.name: qsTr("Cancel request to %1").arg(sent.modelData.name)
                onClicked: Friends.cancelRequest(sent.modelData.userId)
            }
        }
    }
}
