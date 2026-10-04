import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social
import "../Format.js" as Format

// A single row of friends for other pages to embed: who is in game or
// online right now, with Join where it is possible. It fits as many people
// as its width allows and sends you to the Friends page for the rest.
//   FriendsStrip { width: parent.width; onOpenFriends: page.navigate("friends", {}) }
Item {
    id: strip

    signal openFriends()

    // The strip shows one violet Join, for the friend worth joining first. A page
    // that already has its own main action turns that off and gets all quiet Joins.
    property bool primaryJoin: true

    readonly property string bestId: Social.bestJoin(Friends.online, f => Library.byId(f.instanceId))
    readonly property var people: {
        const rank = f => f.userId === bestId ? 0 : Friends.canJoin(f) ? 1 : f.presence === "playing" ? 2 : 3
        return Friends.online.slice().sort((a, b) => rank(a) !== rank(b) ? rank(a) - rank(b) : a.name.localeCompare(b.name, undefined, { sensitivity: "base" }))
    }
    readonly property int waiting: Friends.requests.length + Friends.invites.filter(v => v.state === "pending").length
    readonly property real room: Math.max(0, width - lead.width - tail.width - 36)
    readonly property int cellWidth: 214
    readonly property int fits: Math.max(0, Math.floor((room + 8) / (cellWidth + 8)))
    readonly property int shown: Math.min(fits, people.length)

    implicitHeight: 64
    implicitWidth: 720

    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Friends")

    Panel {
        anchors.fill: parent
    }

    // Who this is about
    Item {
        id: lead
        x: 16
        width: leadColumn.implicitWidth + 16
        height: parent.height

        Column {
            id: leadColumn
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            Label {
                text: qsTr("Friends")
                role: "title"
            }
            Label {
                text: !Friends.signedIn ? qsTr("Not signed in")
                    : Friends.onlineCount === 0 ? qsTr("Nobody online")
                    : Friends.playingCount > 0 ? qsTr("%1 in game, %2 online").arg(Friends.playingCount).arg(Friends.onlineCount - Friends.playingCount)
                    : qsTr("%1 online").arg(Friends.onlineCount)
                role: "small"
                color: Theme.textDim
            }
        }
    }

    Rectangle {
        visible: Friends.signedIn && strip.shown > 0
        x: lead.x + lead.width
        anchors.verticalCenter: parent.verticalCenter
        width: 1
        height: 32
        color: Theme.line
    }

    // The people
    Row {
        visible: Friends.signedIn
        x: lead.x + lead.width + 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8

        Repeater {
            model: strip.shown

            Item {
                id: cell

                required property int index
                readonly property var friend: strip.people[index] ?? null
                readonly property var instance: friend && friend.instanceId.length > 0 ? Library.byId(friend.instanceId) : null
                readonly property var invite: friend && friend.inviteId.length > 0 ? Friends.inviteById(friend.inviteId) : null
                readonly property bool joinable: Friends.canJoin(friend)

                width: strip.cellWidth
                height: 48

                activeFocusOnTab: true

                Accessible.role: Accessible.ListItem
                Accessible.name: friend ? friend.name : ""
                Accessible.description: !friend ? "" : friend.presence === "playing" ? friend.playing : qsTr("Online")
                Accessible.onPressAction: strip.openFriends()

                Keys.onPressed: event => {
                    if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                        strip.openFriends()
                        event.accepted = true
                    }
                }

                HoverHandler {
                    id: cellHover
                }
                TapHandler {
                    gesturePolicy: TapHandler.ReleaseWithinBounds
                    onTapped: strip.openFriends()
                }

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radius
                    color: cellHover.hovered || cell.activeFocus ? Theme.raised : "transparent"

                    Behavior on color {
                        ColorAnimation { duration: Theme.instant }
                    }

                    FocusRing {
                        visible: cell.activeFocus
                        anchors.margins: 0
                        ringRadius: Theme.radius - 3
                    }
                }
                FriendAvatar {
                    x: 8
                    anchors.verticalCenter: parent.verticalCenter
                    size: 32
                    name: cell.friend ? cell.friend.name : ""
                    image: cell.friend ? String(cell.friend.avatar) : ""
                    presence: cell.friend ? cell.friend.presence : ""
                    ringColor: cellHover.hovered ? Theme.raised : Theme.surface
                }
                Label {
                    x: 50
                    y: 7
                    width: parent.width - 50 - (cell.joinable ? join.width + 14 : 8)
                    text: cell.friend ? cell.friend.name : ""
                    role: "strong"
                    font.weight: Font.DemiBold
                }
                Label {
                    x: 50
                    y: 26
                    width: parent.width - 50 - (cell.joinable ? join.width + 14 : 8)
                    text: !cell.friend ? "" : cell.friend.presence === "playing" ? cell.friend.playing : qsTr("Online")
                    role: "small"
                    color: Theme.textDim
                }
                Loader {
                    id: join
                    active: cell.joinable
                    visible: active
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    sourceComponent: JoinButton {
                        objectName: "stripJoin-" + (cell.friend ? cell.friend.userId : "")
                        height: Theme.controlHeightSm
                        primary: strip.primaryJoin && cell.friend !== null && cell.friend.userId === strip.bestId
                        instance: cell.instance
                        invite: cell.invite
                        friendName: cell.friend ? cell.friend.name : ""
                        packName: cell.friend ? cell.friend.playing : ""
                        server: cell.friend ? cell.friend.server : ""
                        text: running ? qsTr("Playing") : launching ? qsTr("Starting") : installing ? qsTr("Installing") : qsTr("Join")
                        onClicked: Friends.join(cell.friend.userId)
                    }
                }
            }
        }
    }

    Label {
        visible: Friends.signedIn && strip.people.length === 0
        x: lead.x + lead.width + 12
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(0, tail.x - x - 12)
        text: Friends.count === 0 ? qsTr("Add friends to see when they are playing.") : qsTr("You will see friends here when they come online.")
        color: Theme.textMuted
    }
    Label {
        visible: !Friends.signedIn
        x: lead.x + lead.width + 12
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(0, tail.x - x - 12)
        text: qsTr("Sign in with Modrinth to see who is playing and join them.")
        color: Theme.textMuted
    }

    // The rest, and anything waiting for an answer
    Row {
        id: tail
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 6

        Button {
            visible: Friends.signedIn && strip.waiting > 0
            size: "sm"
            iconName: "mail"
            text: Format.count(strip.waiting, qsTr("1 waiting"), qsTr("%1 waiting"))
            tip: qsTr("Friend requests and pack invites")
            anchors.verticalCenter: parent.verticalCenter
            onClicked: strip.openFriends()
        }
        Button {
            objectName: "friendsStripAll"
            size: "sm"
            variant: !Friends.signedIn ? "primary" : "ghost"
            trailingIconName: "chevron-right"
            text: !Friends.signedIn ? qsTr("Sign in")
                : strip.people.length > strip.shown ? qsTr("%1 more").arg(strip.people.length - strip.shown) : qsTr("All friends")
            anchors.verticalCenter: parent.verticalCenter
            onClicked: strip.openFriends()
        }
    }
}
