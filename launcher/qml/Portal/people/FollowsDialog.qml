import QtQuick
import QtQuick.Controls.Basic as Basic
import Portal
import Portal.Backend

// Whom you follow, and who follows you. Pressing somebody opens their profile. A follower you would rather not have is
// taken off here and is not told; somebody you follow is let go here.
Dialog {
    id: follows
    objectName: "followsDialog"

    signal chooseRequested()

    property bool followers: false
    readonly property var lists: People.follows || ({})
    readonly property var shown: (followers ? lists.followers : lists.following) || []
    readonly property bool loading: lists.state === "loading"
    readonly property bool failed: (lists.state === "failed" || lists.state === "offline") && shown.length === 0

    width: Math.min(460, (parent ? parent.width : 460) - 32)
    title: followers ? qsTr("Followers") : qsTr("Following")
    subtitle: followers ? qsTr("They see what you made public, and nothing more.") : qsTr("You hear about what they make public, like their reviews.")

    onAboutToShow: People.loadFollows(followers)
    onFollowersChanged: if (opened && followers) People.loadFollows(true)

    Column {
        width: parent.width
        spacing: 12

        Segmented {
            objectName: "followsWhich"
            value: follows.followers ? "followers" : "following"
            options: [
                { value: "following", label: qsTr("You follow") },
                { value: "followers", label: follows.lists.fresh > 0 ? qsTr("Follow you, %1 new").arg(follows.lists.fresh) : qsTr("Follow you") }
            ]
            onPicked: value => follows.followers = value === "followers"
            Accessible.name: qsTr("Which list")
        }

        Repeater {
            model: follows.loading ? 3 : 0

            Skeleton {
                width: follows.availableWidth - index * 60
                height: 38
                required property int index
            }
        }
        ListView {
            id: people
            visible: follows.shown.length > 0
            width: parent.width
            height: Math.min(contentHeight, 392)
            clip: true
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            model: follows.shown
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
                    width: Math.min(implicitWidth, row.width - remove.width - 24)
                    anchors.verticalCenter: parent.verticalCenter
                    uuid: row.modelData.id
                    name: row.name
                    badges: row.modelData.badges || []
                    line: follows.followers ? (row.modelData.isNew ? qsTr("New") : row.modelData.follows ? qsTr("You follow them too") : "")
                        : row.modelData.open === false ? qsTr("Nothing public yet") : ""
                    onOpened: follows.close()
                }
                Button {
                    id: remove
                    objectName: "followsLet-" + row.index
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    variant: "ghost"
                    text: follows.followers ? qsTr("Remove") : qsTr("Unfollow")
                    Accessible.name: follows.followers ? qsTr("Remove %1 from your followers").arg(row.name) : qsTr("Unfollow %1").arg(row.name)
                    onClicked: follows.followers ? People.dropFollower(row.modelData.id) : People.follow(row.modelData.id, row.name, false)
                }
            }
        }
        Label {
            visible: !follows.loading && follows.shown.length === 0
            width: parent.width
            topPadding: 8
            bottomPadding: 8
            text: follows.lists.state === "offline" ? qsTr("Portal can't be reached, so this list can't be shown.")
                : follows.failed ? qsTr("The list could not be read. Try again in a moment.")
                : follows.followers ? qsTr("Nobody yet. Set a part of your profile to Everyone, and there is something to follow you for.")
                : qsTr("Nobody yet. Find a player by their Minecraft name and press Follow.")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.25
        }
        Button {
            objectName: "followsChoose"
            variant: "primary"
            visible: follows.followers && !follows.loading && !follows.failed && follows.shown.length === 0
            text: qsTr("Choose who sees what")
            onClicked: {
                follows.close()
                follows.chooseRequested()
            }
        }
        Button {
            objectName: "followsFind"
            variant: "primary"
            visible: !follows.followers && !follows.loading && !follows.failed && follows.lists.state === "ready" && follows.shown.length === 0
            iconName: "search"
            text: qsTr("Find a player")
            onClicked: {
                follows.close()
                People.findPlayer()
            }
        }
    }

    actions: [
        Button {
            visible: follows.failed
            text: qsTr("Try again")
            iconName: "refresh-cw"
            onClicked: People.loadFollows(follows.followers)
        }
    ]
}
