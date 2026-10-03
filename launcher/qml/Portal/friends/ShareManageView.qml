import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social
import "../Format.js" as Format

// An instance that is already shared, from the owner's side: send an update,
// see who is in, bring more people in, or stop sharing.
Item {
    id: view

    property var pack: null
    property string tab: "update"   // update, members, invite
    // Set after a push so the empty Update tab can say it went out.
    property bool justPushed: false

    signal stopRequested()
    signal finished()

    readonly property int memberCount: pack ? pack.members.length : 0
    readonly property int otherCount: Math.max(0, memberCount - 1)
    readonly property bool pushing: pack !== null && pack.busy === "pushing"
    readonly property int newUploads: pack ? pack.changes.added.filter(a => a.source === "upload").length : 0
    property string confirmingId: ""

    readonly property var people: {
        if (!pack)
            return []
        const out = []
        const sorted = pack.members.slice().sort((a, b) => (a.role === "owner" ? 0 : 1) - (b.role === "owner" ? 0 : 1))
        for (const m of sorted)
            out.push({ kind: "member", userId: m.userId, name: m.name, avatar: String(m.avatar), role: m.role, you: m.you, via: m.via, upToDate: m.upToDate, sentAt: 0 })
        if (pack.pending.length > 0)
            out.push({ kind: "header", userId: "", name: qsTr("Invited, not joined yet"), avatar: "", role: "", you: false, via: "", upToDate: false, sentAt: 0 })
        for (const p of pack.pending)
            out.push({ kind: "pending", userId: p.userId, name: p.name, avatar: String(p.avatar), role: "", you: false, via: "", upToDate: false, sentAt: p.sentAt })
        return out
    }

    onTabChanged: tabs.current = tab
    onPackChanged: {
        justPushed = false
        confirmingId = ""
    }

    function push() {
        if (!pack || pack.changeCount === 0 || pushing)
            return
        Sharing.push(pack, changelog.text.trim())
        justPushed = true
        changelog.clear()
    }

    Tabs {
        id: tabs
        objectName: "shareTabs"
        width: parent.width
        tabs: [
            { key: "update", label: qsTr("Update"), icon: "arrow-up-from-line", count: view.pack && view.pack.changeCount > 0 ? view.pack.changeCount : undefined },
            { key: "members", label: qsTr("Members"), icon: "users", count: view.memberCount },
            { key: "invite", label: qsTr("Invite"), icon: "send", count: undefined }
        ]
        onPicked: key => view.tab = key
    }

    Item {
        id: content
        anchors.top: tabs.bottom
        anchors.topMargin: 16
        anchors.bottom: footer.top
        anchors.bottomMargin: 16
        width: parent.width

        // Update: what changed since the last push, a note, and the button.
        Item {
            anchors.fill: parent
            visible: view.tab === "update"

            // Changes to send
            Item {
                anchors.fill: parent
                visible: view.pack !== null && view.pack.changeCount > 0 && !view.pushing

                Label {
                    id: changesTitle
                    text: !view.pack ? "" : view.pack.changeCount === 1 ? qsTr("1 change since version %1").arg(view.pack.version) : qsTr("%1 changes since version %2").arg(view.pack.changeCount).arg(view.pack.version)
                    role: "title"
                }
                Label {
                    anchors.right: parent.right
                    anchors.baseline: changesTitle.baseline
                    text: view.pack ? qsTr("Last pushed %1").arg(Social.ago(view.pack.lastPush)) : ""
                    role: "small"
                    color: Theme.textDim
                }

                Rectangle {
                    id: diffFrame
                    anchors.top: changesTitle.bottom
                    anchors.topMargin: 10
                    anchors.bottom: uploadNote.visible ? uploadNote.top : changelog.top
                    anchors.bottomMargin: 10
                    width: parent.width
                    radius: Theme.radiusLg
                    color: Theme.window
                    border.width: 1
                    border.color: Theme.line

                    Flickable {
                        id: diffScroll
                        objectName: "shareDiff"
                        anchors.fill: parent
                        anchors.margins: 1
                        clip: true
                        contentHeight: diffList.height + 8
                        boundsBehavior: Flickable.StopAtBounds

                        SmoothWheel {
                            flickable: diffScroll
                        }

                        ScrollBar.vertical: ScrollBar {}

                        ShareDiffList {
                            id: diffList
                            y: 4
                            width: parent.width
                            changes: view.pack ? view.pack.changes : null
                        }
                    }
                }

                Row {
                    id: uploadNote
                    visible: view.newUploads > 0
                    anchors.bottom: changelog.top
                    anchors.bottomMargin: 10
                    width: parent.width
                    height: visible ? 18 : 0
                    spacing: 8

                    Icon {
                        name: "info"
                        size: 14
                        color: Theme.warning
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        width: parent.width - 22
                        text: Format.count(view.newUploads, qsTr("1 new file is not on Modrinth. Members are asked before it is added."), qsTr("%1 new files are not on Modrinth. Members are asked before they are added."))
                        role: "small"
                        color: Theme.textMuted
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }

                ShareTextArea {
                    id: changelog
                    objectName: "shareChangelog"
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 66
                    placeholderText: qsTr("Tell members what changed. They see this before the update is applied.")
                }
            }

            // Sending
            Column {
                visible: view.pushing
                anchors.centerIn: parent
                width: Math.min(parent.width, 420)
                spacing: 12

                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: view.pack ? view.pack.stage : ""
                    role: "title"
                }
                ProgressBar {
                    width: parent.width
                    height: 6
                    value: view.pack ? view.pack.progress : 0
                }
                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Members do not need to do anything yet.")
                    role: "small"
                    color: Theme.textMuted
                }
            }

            // Nothing to send
            Column {
                visible: view.pack !== null && view.pack.changeCount === 0 && !view.pushing
                anchors.centerIn: parent
                width: Math.min(parent.width, 440)
                spacing: 0

                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 56
                    height: 56
                    radius: 16
                    color: Theme.alpha(Theme.positive, 0.12)

                    Icon {
                        anchors.centerIn: parent
                        name: "check"
                        size: 24
                        color: Theme.positive
                    }
                }
                Item { width: 1; height: 16 }
                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: !view.pack ? "" : view.justPushed ? qsTr("Version %1 is out").arg(view.pack.version) : qsTr("Members have everything")
                    role: "heading"
                }
                Item { width: 1; height: 8 }
                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: !view.pack ? "" : view.justPushed
                        ? Format.count(view.otherCount, qsTr("Your member gets it the next time they start the pack."), qsTr("All %1 members get it the next time they start the pack."))
                        : qsTr("Nothing has changed since version %1, pushed %2. Change the mods in this instance, then come back here to send them out.").arg(view.pack.version).arg(Social.ago(view.pack.lastPush))
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.35
                }
            }
        }

        // Members
        ListView {
            id: memberList
            objectName: "shareMembers"
            anchors.fill: parent
            visible: view.tab === "members"
            clip: true
            model: view.people
            boundsBehavior: Flickable.StopAtBounds

            SmoothWheel {
                flickable: memberList
            }

            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: person

                required property var modelData
                required property int index
                readonly property bool confirming: view.confirmingId === modelData.userId && modelData.kind === "member"
                readonly property var friend: modelData.userId.length > 0 ? Friends.byId(modelData.userId) : null

                width: memberList.width
                height: modelData.kind === "header" ? 40 : 52

                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.name

                Label {
                    visible: person.modelData.kind === "header"
                    x: 4
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 6
                    text: person.modelData.name
                    role: "title"
                }

                Rectangle {
                    visible: person.modelData.kind !== "header"
                    anchors.fill: parent
                    anchors.topMargin: 2
                    anchors.bottomMargin: 2
                    anchors.rightMargin: 10
                    radius: Theme.radius
                    color: person.confirming ? Theme.alpha(Theme.danger, 0.08) : personHover.hovered ? Theme.raised : "transparent"
                }
                HoverHandler {
                    id: personHover
                }

                FriendAvatar {
                    visible: person.modelData.kind !== "header"
                    x: 8
                    anchors.verticalCenter: parent.verticalCenter
                    size: 32
                    name: person.modelData.name
                    image: person.modelData.avatar
                    presence: person.modelData.you ? "online" : person.friend ? person.friend.presence : ""
                    ringColor: Theme.surface
                    opacity: person.modelData.kind === "pending" ? 0.6 : 1
                }

                // Normal row
                Item {
                    visible: person.modelData.kind !== "header" && !person.confirming
                    anchors.fill: parent

                    Label {
                        id: personName
                        x: 52
                        y: 9
                        width: Math.min(implicitWidth, parent.width - 52 - 200)
                        text: person.modelData.name
                        role: "strong"
                        font.weight: Font.DemiBold
                        color: person.modelData.kind === "pending" ? Theme.textMuted : Theme.text
                    }
                    Label {
                        visible: person.modelData.you
                        anchors.left: personName.right
                        anchors.leftMargin: 6
                        anchors.baseline: personName.baseline
                        text: qsTr("you")
                        role: "small"
                        color: Theme.textDim
                    }
                    Label {
                        x: 52
                        y: 28
                        width: parent.width - 52 - 170
                        text: {
                            const m = person.modelData
                            if (m.kind === "pending")
                                return qsTr("Invited %1").arg(Social.ago(m.sentAt))
                            if (m.role === "owner")
                                return qsTr("Shares this pack")
                            const how = m.via === "link" ? qsTr("Joined with the link") : qsTr("Joined by invite")
                            return how + ", " + (m.upToDate ? qsTr("on version %1").arg(view.pack ? view.pack.version : 1) : qsTr("has not updated yet"))
                        }
                        role: "small"
                        color: Theme.textDim
                    }

                    Rectangle {
                        visible: person.modelData.role === "owner"
                        anchors.right: parent.right
                        anchors.rightMargin: 22
                        anchors.verticalCenter: parent.verticalCenter
                        width: ownerTag.implicitWidth + 10
                        height: 16
                        radius: 4
                        color: Theme.accentWash

                        Label {
                            id: ownerTag
                            anchors.centerIn: parent
                            text: qsTr("Owner")
                            role: "meta"
                            color: Theme.accentText
                        }
                    }
                    Button {
                        visible: person.modelData.kind === "member" && person.modelData.role !== "owner"
                        objectName: "memberRemove-" + person.modelData.userId
                        anchors.right: parent.right
                        anchors.rightMargin: 18
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        variant: "ghost"
                        iconName: "user-minus"
                        text: qsTr("Remove")
                        Accessible.name: qsTr("Remove %1").arg(person.modelData.name)
                        onClicked: view.confirmingId = person.modelData.userId
                    }
                    Button {
                        visible: person.modelData.kind === "pending"
                        anchors.right: parent.right
                        anchors.rightMargin: 18
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        variant: "ghost"
                        text: qsTr("Cancel invite")
                        Accessible.name: qsTr("Cancel the invite to %1").arg(person.modelData.name)
                        onClicked: Sharing.cancelInvite(view.pack, person.modelData.userId)
                    }
                }

                // Asking before a member is removed, in the row itself
                Item {
                    visible: person.confirming
                    anchors.fill: parent

                    Label {
                        x: 52
                        y: 9
                        width: parent.width - 52 - 190
                        text: qsTr("Remove %1 from this pack?").arg(person.modelData.name)
                        role: "strong"
                        font.weight: Font.DemiBold
                    }
                    Label {
                        x: 52
                        y: 28
                        width: parent.width - 52 - 190
                        text: qsTr("They keep their copy and worlds, but stop getting your updates.")
                        role: "small"
                        color: Theme.textMuted
                    }
                    Row {
                        anchors.right: parent.right
                        anchors.rightMargin: 18
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6

                        Button {
                            size: "sm"
                            text: qsTr("Keep")
                            onClicked: view.confirmingId = ""
                        }
                        Button {
                            objectName: "memberRemoveConfirm"
                            size: "sm"
                            variant: "danger"
                            text: qsTr("Remove")
                            onClicked: {
                                Sharing.removeMember(view.pack, person.modelData.userId)
                                view.confirmingId = ""
                            }
                        }
                    }
                }
            }
        }

        // Invite
        Loader {
            anchors.fill: parent
            active: view.tab === "invite" && view.pack !== null
            sourceComponent: ShareInvitePane {
                pack: view.pack
                showJoined: false
            }
        }
    }

    Item {
        id: footer
        anchors.bottom: parent.bottom
        width: parent.width
        height: Theme.controlHeight

        Button {
            objectName: "shareStop"
            variant: "ghost"
            iconName: "circle-x"
            text: qsTr("Stop sharing")
            enabled: !view.pushing
            onClicked: view.stopRequested()
        }
        Row {
            anchors.right: parent.right
            spacing: 8

            Button {
                text: qsTr("Close")
                onClicked: view.finished()
            }
            Button {
                objectName: "sharePush"
                visible: view.tab === "update" && view.pack !== null && (view.pack.changeCount > 0 || view.pushing)
                variant: "primary"
                iconName: "arrow-up-from-line"
                busy: view.pushing
                text: Format.count(view.otherCount, qsTr("Push update to 1 member"), qsTr("Push update to %1 members"))
                onClicked: view.push()
            }
        }
    }
}
