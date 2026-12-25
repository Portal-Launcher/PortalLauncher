import QtQuick
import QtQuick.Controls.Basic as Basic
import Portal
import Portal.Backend

// The people behind the numbers on a profile: friends, followers, and whom they follow. Pressing somebody opens their
// profile. On your own you can remove a follower, who is not told, and stop following somebody. On another player's,
// those who keep it to themselves are only counted.
Dialog {
    id: circle
    objectName: "followsDialog"

    signal chooseRequested()

    property string personId
    property string personName
    property bool own: false
    property var lists: []             // which of the three this player lets you open
    property string which: "followers" // friends, followers or following

    // Your own followers and those you follow come with more: who is new, and who shows nothing.
    readonly property bool mine: own && which !== "friends"
    readonly property var answer: !visible ? ({}) : mine ? People.follows || ({}) : People.revision >= 0 ? People.circle(personId, which) : ({})
    readonly property var shown: (mine ? answer[which] : answer.people) || []
    readonly property int hidden: mine ? 0 : answer.hidden || 0
    readonly property bool loading: answer.state === "loading"
    readonly property bool failed: (answer.state === "failed" || answer.state === "offline") && shown.length === 0
    readonly property bool closed: !mine && answer.state === "ready" && answer.open === false
    readonly property bool empty: !loading && !failed && !closed && shown.length === 0

    function names(list) {
        return list === "friends" ? qsTr("Friends") : list === "followers" ? qsTr("Followers") : qsTr("Following")
    }
    function begin(list) {
        which = list
        open()
    }

    width: Math.min(460, (parent ? parent.width : 460) - 32)
    title: lists.length > 1 ? (own ? qsTr("Friends and followers") : personName) : names(which)
    subtitle: lists.length > 1 || own ? "" : personName

    onAboutToShow: if (own) People.loadFollows(which === "followers")
    onWhichChanged: if (opened && own && which === "followers") People.loadFollows(true)

    Column {
        width: parent.width
        spacing: 12

        Segmented {
            objectName: "followsWhich"
            visible: circle.lists.length > 1
            value: circle.which
            options: circle.lists.map(list => ({ value: list, label: circle.names(list) }))
            onPicked: value => circle.which = value
            Accessible.name: qsTr("Which list")
        }

        Repeater {
            model: circle.loading ? 3 : 0

            Skeleton {
                width: circle.availableWidth - index * 60
                height: 38
                required property int index
            }
        }
        ListView {
            id: people
            objectName: "followsPeople"
            visible: circle.shown.length > 0
            width: parent.width
            height: Math.min(contentHeight, 392)
            clip: true
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            model: circle.shown
            Basic.ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: row
                required property var modelData
                required property int index
                width: people.width
                height: 50

                // Somebody whose page is closed is only an id to Portal: their name comes from Mojang, as for any player.
                readonly property string name: row.modelData.name || nameless.name || ""
                PlayerProfile {
                    id: nameless
                    uuid: row.modelData.name ? "" : row.modelData.id
                    watching: uuid.length > 0
                }

                PersonCard {
                    x: 6
                    width: Math.min(implicitWidth, row.width - (remove.visible ? remove.width : 0) - 24)
                    anchors.verticalCenter: parent.verticalCenter
                    uuid: row.modelData.id
                    name: row.name
                    badges: row.modelData.badges || []
                    line: {
                        const one = row.modelData
                        if (circle.mine)
                            return circle.which === "followers" ? (one.isNew ? qsTr("New") : one.follows ? qsTr("You follow them") : "") : one.open === false ? qsTr("Nothing public yet") : ""
                        if (circle.own)
                            return ""
                        return one.id === People.myId ? qsTr("You") : one.relation === "friend" ? qsTr("Your friend") : one.follows ? qsTr("You follow them") : ""
                    }
                    onOpened: circle.close()
                }
                Button {
                    id: remove
                    objectName: "followsLet-" + row.index
                    visible: circle.mine
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    variant: "ghost"
                    text: circle.which === "followers" ? qsTr("Remove") : qsTr("Unfollow")
                    Accessible.name: circle.which === "followers" ? qsTr("Remove %1 from your followers").arg(row.name) : qsTr("Unfollow %1").arg(row.name)
                    onClicked: circle.which === "followers" ? People.dropFollower(row.modelData.id) : People.follow(row.modelData.id, row.name, false)
                }
            }
        }
        Button {
            objectName: "followsMore"
            visible: !circle.mine && circle.answer.next !== undefined
            variant: "ghost"
            busy: circle.answer.more === true
            text: qsTr("Show more")
            onClicked: People.moreCircle(circle.personId, circle.which)
        }
        Label {
            objectName: "followsHidden"
            visible: circle.hidden > 0
            width: parent.width
            text: circle.shown.length > 0 ? (circle.hidden === 1 ? qsTr("1 more keeps this private.") : qsTr("%1 more keep this private.").arg(circle.hidden))
                                          : (circle.hidden === 1 ? qsTr("1 person is hidden because they keep this private.") : qsTr("%1 people are hidden because they keep this private.").arg(circle.hidden))
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        Label {
            visible: circle.failed || circle.closed || circle.empty && circle.hidden === 0
            width: parent.width
            topPadding: 8
            bottomPadding: 8
            text: circle.answer.state === "offline" ? qsTr("Portal can't be reached, so this list can't be shown.")
                : circle.failed ? qsTr("The list could not be loaded. Try again in a moment.")
                : circle.closed ? qsTr("%1 keeps this list private.").arg(circle.personName)
                : circle.which === "friends" ? qsTr("No friends yet.")
                : circle.which === "followers" ? qsTr("No followers yet.")
                : circle.own ? qsTr("You don't follow anyone yet.") : qsTr("Not following anyone yet.")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.25
        }
        Button {
            objectName: "followsFind"
            variant: "primary"
            visible: circle.own && circle.which === "following" && circle.answer.state === "ready" && circle.empty
            iconName: "search"
            text: qsTr("Find a player")
            onClicked: {
                circle.close()
                People.findPlayer()
            }
        }
    }

    actions: [
        Button {
            objectName: "followsChoose"
            visible: circle.own
            variant: "ghost"
            iconName: "lock"
            text: qsTr("Who can see this")
            onClicked: {
                circle.close()
                circle.chooseRequested()
            }
        },
        Button {
            visible: circle.failed
            text: qsTr("Try again")
            iconName: "refresh-cw"
            onClicked: circle.mine ? People.loadFollows(circle.which === "followers") : People.reloadCircle(circle.personId, circle.which)
        }
    ]
}
