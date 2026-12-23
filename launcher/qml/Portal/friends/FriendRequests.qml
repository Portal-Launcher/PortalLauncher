import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social
import "../Format.js" as Format

// Friend requests waiting for an answer, and the ones you sent. They sit with
// the other things that wait on you, beside the list, so a pile of them never
// pushes who is in game off the first screen. A few show; the rest unfold.
Column {
    id: block

    // The request whose Accept is violet, when nothing else on the page matters more.
    property string primaryId: ""
    // How many rows show before "Show all".
    property int limit: 3
    property bool expanded: false

    // On a Portal account somebody has a face and a page: who is asking can be looked at before saying yes.
    property bool portal: false
    signal opened(string id, string name)

    readonly property int total: Friends.requests.length + Friends.outgoing.length
    readonly property var rows: {
        const all = Friends.requests.map(r => ({ incoming: true, person: r })).concat(Friends.outgoing.map(r => ({ incoming: false, person: r })))
        return expanded || all.length <= limit + 1 ? all : all.slice(0, limit)
    }

    visible: total > 0
    spacing: 0
    // Air above the heading, as over every other heading in this column; none where it starts the column.
    topPadding: y > 16 ? 14 : 0

    component Line: Item {
        id: line

        property string name
        property string avatar
        property string status
        property color statusColor: Theme.textMuted
        property bool quiet: false
        property string uuid: ""
        signal opened()
        default property alias buttons: buttonRow.data

        // The hover reaches past the column, so a face stands right under the heading.
        x: -10
        width: parent.width + 20
        height: 62

        HoverHandler {
            id: hover
            cursorShape: line.uuid.length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor
        }
        TapHandler {
            enabled: line.uuid.length > 0
            onTapped: line.opened()
        }
        activeFocusOnTab: uuid.length > 0
        Keys.onReturnPressed: if (uuid.length > 0) opened()
        Keys.onEnterPressed: if (uuid.length > 0) opened()

        Rectangle {
            anchors.fill: parent
            anchors.topMargin: 2
            anchors.bottomMargin: 2
            radius: Theme.radius
            color: hover.hovered || Pad.within(line) ? Theme.raised : "transparent"

            Behavior on color {
                ColorAnimation { duration: Theme.instant }
            }
        }
        FriendAvatar {
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            size: 42
            name: line.name
            image: line.avatar
            bust: line.uuid.length > 0
            minecraftUuid: line.uuid
            opacity: line.quiet ? 0.7 : 1
        }
        Label {
            x: 64
            y: 11
            width: Math.max(40, buttonRow.x - x - 12)
            text: line.name
            role: "title"
            color: line.quiet ? Theme.textMuted : Theme.text
        }
        Label {
            x: 64
            y: 34
            width: Math.max(40, buttonRow.x - x - 12)
            text: line.status
            role: "small"
            color: line.statusColor
        }
        Row {
            id: buttonRow
            anchors.right: parent.right
            // A word without a plate ends where the column does, its padding hanging over.
            readonly property Item last: children.length > 0 ? children[children.length - 1] : null
            anchors.rightMargin: 10 - (line.quiet && last ? last.rightPadding : 0)
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
        }
        FocusRing {
            visible: line.activeFocus
            ringRadius: Theme.radius
        }
    }

    SectionHeading {
        width: parent.width
        height: 38
        title: Friends.requests.length > 0 ? qsTr("Friend requests") : qsTr("Requests you sent")
        count: block.total
    }

    Repeater {
        model: block.rows

        Line {
            id: request

            required property var modelData
            readonly property var person: modelData.person

            name: person.name
            objectName: "request-" + person.userId
            avatar: String(person.avatar)
            uuid: block.portal ? person.userId : ""
            onOpened: block.opened(person.userId, person.name)
            // Short, so the name and both buttons fit the narrow column.
            status: modelData.incoming ? qsTr("Asked %1").arg(Social.ago(person.sentAt)) : qsTr("You asked %1").arg(Social.ago(person.sentAt))
            statusColor: modelData.incoming ? Theme.textMuted : Theme.textDim
            quiet: !modelData.incoming

            Accessible.role: uuid.length > 0 ? Accessible.Button : Accessible.ListItem
            Accessible.onPressAction: if (uuid.length > 0) opened()
            Accessible.name: modelData.incoming ? qsTr("%1 wants to be friends").arg(person.name) : qsTr("Request sent to %1").arg(person.name)

            // In the narrow column Decline is a cross, so the name and when they asked keep their room.
            Button {
                visible: request.modelData.incoming
                size: "sm"
                variant: "ghost"
                iconName: block.width < 360 ? "x" : ""
                text: block.width < 360 ? "" : qsTr("Decline")
                tip: block.width < 360 ? qsTr("Decline") : ""
                Accessible.name: qsTr("Decline %1").arg(request.person.name)
                onClicked: Friends.decline(request.person.userId)
            }
            Button {
                visible: request.modelData.incoming
                objectName: "requestAccept-" + request.person.userId
                size: "sm"
                variant: block.primaryId === request.person.userId ? "primary" : "secondary"
                text: qsTr("Accept")
                Accessible.name: qsTr("Accept %1").arg(request.person.name)
                onClicked: Friends.accept(request.person.userId)
            }
            Button {
                visible: !request.modelData.incoming
                objectName: "requestCancel-" + request.person.userId
                size: "sm"
                variant: "ghost"
                text: qsTr("Cancel")
                Accessible.name: qsTr("Cancel request to %1").arg(request.person.name)
                onClicked: Friends.cancelRequest(request.person.userId)
            }
        }
    }

    Button {
        objectName: "requestsMore"
        visible: block.total > block.limit + 1
        x: 4
        size: "sm"
        variant: "ghost"
        trailingIconName: block.expanded ? "chevron-up" : "chevron-down"
        text: block.expanded ? qsTr("Show fewer") : qsTr("Show %Ln more", "", block.total - block.rows.length)
        onClicked: block.expanded = !block.expanded
    }
}
