import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social
import "../Format.js" as Format

// Getting people in: the link on the left, with its limits, and your friends
// on the right to invite directly. Used as step three of sharing and as the
// Invite tab once a pack is shared.
Item {
    id: pane

    property var pack: null
    property bool showJoined: true

    property var chosen: ({})
    // The ones the last invites went to. Whoever they did not reach is ticked again.
    property var asked: ({})
    property bool copied: false
    property bool linkChanged: false

    readonly property int chosenCount: Object.keys(chosen).length
    readonly property real leftWidth: Math.round((width - 24) * 0.52)
    readonly property var people: {
        const order = { "playing": 0, "online": 1, "offline": 2 }
        const words = friendSearch.text.toLowerCase()
        return Friends.all.filter(f => words.length === 0 || f.name.toLowerCase().indexOf(words) >= 0)
                          .sort((a, b) => order[a.presence] !== order[b.presence] ? order[a.presence] - order[b.presence] : a.name.localeCompare(b.name, undefined, { sensitivity: "base" }))
    }
    readonly property var joined: pack ? pack.members.filter(m => !m.you) : []

    function standing(userId) {
        if (!pack)
            return ""
        if (pack.members.some(m => m.userId === userId || m.friendId === userId))
            return "joined"
        if (pack.pending.some(m => m.userId === userId))
            return "invited"
        return ""
    }

    function toggle(userId) {
        if (standing(userId) !== "")
            return
        const next = Object.assign({}, chosen)
        if (next[userId])
            delete next[userId]
        else
            next[userId] = true
        chosen = next
    }

    function send() {
        const ids = Object.keys(chosen)
        if (ids.length > 0 && pack)
            privateAsk.ask(pack, () => pane.sendTo(ids))
    }

    function sendTo(ids) {
        asked = chosen
        chosen = ({})
        Sharing.invite(pack, ids)
    }

    Connections {
        target: Sharing
        function onInvitesFailed(pack, userIds) {
            if (pack !== pane.pack)
                return
            const next = Object.assign({}, pane.chosen)
            for (const id of userIds) {
                if (pane.asked[id])
                    next[id] = true
            }
            pane.chosen = next
        }
    }

    function copy() {
        privateAsk.ask(pack, pane.copyNow)
    }

    function copyNow() {
        Sharing.copyLink(pack)
        copied = true
        copiedTimer.restart()
    }

    SharePrivateAsk {
        id: privateAsk
    }

    Timer {
        id: copiedTimer
        interval: 2200
        onTriggered: pane.copied = false
    }

    // Left: the link
    Column {
        id: linkSide
        width: pane.leftWidth
        spacing: 0

        Label {
            text: qsTr("Invite link")
            role: "title"
        }
        Item { width: 1; height: 10 }

        Rectangle {
            width: parent.width
            height: 44
            radius: Theme.radius
            color: Theme.raised
            border.width: 1
            border.color: pane.copied ? Theme.alpha(Theme.positive, 0.6) : Theme.line

            Behavior on border.color {
                ColorAnimation { duration: Theme.fast }
            }

            Icon {
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                name: "link"
                size: 15
                color: Theme.textDim
            }
            TextInput {
                id: linkText
                objectName: "shareLink"
                x: 36
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 36 - copyButton.width - 14
                text: pane.pack ? pane.pack.link : ""
                readOnly: true
                selectByMouse: true
                clip: true
                // Shows the start of the link, not the cursor at its end with "https:" pushed off the edge.
                autoScroll: activeFocus
                color: Theme.text
                selectionColor: Theme.alpha(Theme.accent, 0.4)
                selectedTextColor: Theme.text
                font.family: Theme.fontMono
                font.pixelSize: 12
                activeFocusOnTab: false

                // The same question as on the button beside it.
                Keys.onPressed: event => {
                    if (event.matches(StandardKey.Copy)) {
                        event.accepted = true
                        pane.copy()
                    }
                }

                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Invite link: %1").arg(text)
            }
            Button {
                id: copyButton
                objectName: "shareCopy"
                enabled: pane.pack !== null && pane.pack.link.length > 0
                anchors.right: parent.right
                anchors.rightMargin: 5
                anchors.verticalCenter: parent.verticalCenter
                width: 96
                variant: pane.copied || pane.chosenCount > 0 ? "secondary" : "primary"
                iconName: pane.copied ? "check" : "copy"
                text: pane.copied ? qsTr("Copied") : qsTr("Copy")
                onClicked: pane.copy()
            }
        }

        Item { width: 1; height: 8 }
        Label {
            width: parent.width
            text: !pane.pack ? ""
                : pane.pack.link.length === 0 ? qsTr("There is no link yet. Pick how long one should last and it is made.")
                : pane.linkChanged ? qsTr("This is a new link. One you handed out before keeps working until it runs out.")
                : pane.pack.linkExpires > 0 ? qsTr("Anyone with the link can join until it runs out. Expires %1, good for %2.").arg(Social.until(pane.pack.linkExpires)).arg(qsTr("%Ln uses", "", pane.pack.linkMaxUses))
                : qsTr("Anyone with the link can join until it runs out.")
            role: "small"
            color: pane.linkChanged ? Theme.accentText : Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.25
        }
        Item { width: 1; height: 4; visible: where.visible }
        // Where the person at the other end puts it, so nobody has to ask.
        Label {
            id: where
            visible: pane.pack !== null && pane.pack.link.length > 0
            width: parent.width
            text: qsTr("Opening the link takes them into Portal, or to its download if they don't have it yet. It works on the Modrinth App too.")
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.25
        }

        Item { width: 1; height: 16 }

        Item {
            width: parent.width
            height: Theme.controlHeight

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Expires after")
                color: Theme.textMuted
            }
            Segmented {
                objectName: "shareExpiry"
                anchors.right: parent.right
                value: pane.pack ? pane.pack.linkDays : 7
                options: [
                    { value: 1, label: qsTr("1 day") },
                    { value: 3, label: qsTr("3 days") },
                    { value: 7, label: qsTr("7 days") }
                ]
                onPicked: v => {
                    Sharing.setLink(pane.pack, v, pane.pack.linkMaxUses)
                    pane.linkChanged = true
                    pane.copied = false
                }
            }
        }
        Item { width: 1; height: 8 }
        Item {
            width: parent.width
            height: Theme.controlHeight

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Can be used")
                color: Theme.textMuted
            }
            Segmented {
                objectName: "shareUses"
                anchors.right: parent.right
                value: pane.pack ? pane.pack.linkMaxUses : 10
                options: [
                    { value: 1, label: qsTr("Once") },
                    { value: 3, label: qsTr("3 times") },
                    { value: 5, label: qsTr("5 times") },
                    { value: 10, label: qsTr("10 times") }
                ]
                onPicked: v => {
                    Sharing.setLink(pane.pack, pane.pack.linkDays, v)
                    pane.linkChanged = true
                    pane.copied = false
                }
            }
        }

        Item { width: 1; height: 20; visible: pane.showJoined }

        Row {
            visible: pane.showJoined
            spacing: 8

            Label {
                text: qsTr("Joined so far")
                role: "title"
            }
            Label {
                text: pane.joined.length
                role: "small"
                tabular: true
                color: Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        Item { width: 1; height: 10; visible: pane.showJoined }

        Label {
            visible: pane.showJoined && pane.joined.length === 0
            width: parent.width
            text: qsTr("Nobody yet. People appear here once they have joined.")
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        Flow {
            visible: pane.showJoined && pane.joined.length > 0
            width: parent.width
            spacing: 6

            Repeater {
                model: pane.showJoined ? pane.joined.slice(0, 8) : []

                Rectangle {
                    id: tag

                    required property var modelData

                    width: tagRow.implicitWidth + 16
                    height: 30
                    radius: 15
                    color: Theme.raised
                    border.width: 1
                    border.color: Theme.line

                    Row {
                        id: tagRow
                        x: 5
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 7

                        FriendAvatar {
                            size: 20
                            name: tag.modelData.name
                            image: String(tag.modelData.avatar)
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            text: Social.clip(tag.modelData.name, 18)
                            role: "small"
                            font.weight: Font.Medium
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        x: pane.leftWidth + 12
        width: 1
        height: parent.height
        color: Theme.line
    }

    // Right: friends
    Item {
        id: friendSide
        x: pane.leftWidth + 24
        width: pane.width - x
        height: parent.height

        Label {
            id: friendsTitle
            text: qsTr("Invite friends")
            role: "title"
        }
        Label {
            anchors.left: friendsTitle.right
            anchors.leftMargin: 8
            anchors.right: parent.right
            anchors.baseline: friendsTitle.baseline
            text: qsTr("They get a notification")
            role: "small"
            color: Theme.textDim
        }

        SearchField {
            id: friendSearch
            visible: Friends.count > 8
            y: 30
            width: parent.width
            height: visible ? Theme.controlHeightSm : 0
            placeholderText: qsTr("Find a friend")
        }

        ListView {
            id: friendList
            objectName: "shareFriendList"
            anchors.top: friendSearch.visible ? friendSearch.bottom : friendsTitle.bottom
            anchors.topMargin: friendSearch.visible ? 6 : 8
            // A whole number of rows, so the list never rests with one cut off.
            height: Math.max(42 * 2, Math.floor((sendRow.y - 10 - y) / 42) * 42)
            width: parent.width
            clip: true
            model: pane.people
            reuseItems: true
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: true
            currentIndex: -1

            SmoothWheel {
                id: wheel
                flickable: friendList
                step: 84
            }

            ScrollGuard {
                flickable: friendList
                rowHeight: 42
                wheel: wheel
            }

            ScrollBar.vertical: ScrollBar {
                persistent: true
            }

            Accessible.role: Accessible.List
            Accessible.name: qsTr("Friends to invite")

            Keys.onSpacePressed: {
                if (currentIndex >= 0)
                    pane.toggle(pane.people[currentIndex].userId)
            }
            Keys.onReturnPressed: {
                if (currentIndex >= 0)
                    pane.toggle(pane.people[currentIndex].userId)
            }
            Keys.onEnterPressed: {
                if (currentIndex >= 0)
                    pane.toggle(pane.people[currentIndex].userId)
            }
            onActiveFocusChanged: if (activeFocus && currentIndex < 0 && count > 0) currentIndex = 0

            delegate: Item {
                id: person

                required property var modelData
                required property int index
                readonly property string standing: pane.standing(modelData.userId)
                readonly property bool picked: pane.chosen[modelData.userId] === true
                readonly property bool current: ListView.isCurrentItem && friendList.activeFocus

                width: friendList.width
                height: 42

                Accessible.role: Accessible.CheckBox
                Accessible.name: modelData.name
                Accessible.description: standing === "joined" ? qsTr("Joined") : standing === "invited" ? qsTr("Invited") : ""
                Accessible.checked: picked
                Accessible.onPressAction: {
                    friendList.currentIndex = person.index
                    pane.toggle(person.modelData.userId)
                }
                Accessible.onToggleAction: {
                    friendList.currentIndex = person.index
                    pane.toggle(person.modelData.userId)
                }

                HoverHandler {
                    id: personHover
                    cursorShape: person.standing === "" ? Qt.PointingHandCursor : Qt.ArrowCursor
                }
                TapHandler {
                    gesturePolicy: TapHandler.ReleaseWithinBounds
                    onTapped: {
                        friendList.currentIndex = person.index
                        pane.toggle(person.modelData.userId)
                    }
                }

                Rectangle {
                    anchors.fill: parent
                    anchors.topMargin: 1
                    anchors.bottomMargin: 1
                    anchors.rightMargin: 10
                    radius: Theme.radius
                    color: person.picked ? Theme.accentWash : personHover.hovered && person.standing === "" ? Theme.raised : "transparent"

                    FocusRing {
                        visible: person.current
                    }
                }

                Rectangle {
                    x: 8
                    anchors.verticalCenter: parent.verticalCenter
                    width: 18
                    height: 18
                    radius: 5
                    visible: person.standing === ""
                    color: person.picked ? Theme.accent : Theme.raised
                    border.width: person.picked ? 0 : 1
                    border.color: Theme.lineStrong

                    Icon {
                        anchors.centerIn: parent
                        visible: person.picked
                        name: "check"
                        size: 13
                        color: Theme.accentInk
                    }
                }
                Icon {
                    x: 9
                    anchors.verticalCenter: parent.verticalCenter
                    visible: person.standing !== ""
                    name: person.standing === "joined" ? "check" : "clock"
                    size: 15
                    color: person.standing === "joined" ? Theme.positive : Theme.textDim
                }

                FriendAvatar {
                    x: 36
                    anchors.verticalCenter: parent.verticalCenter
                    size: 26
                    name: person.modelData.name
                    image: String(person.modelData.avatar)
                    presence: person.modelData.presence
                }
                Label {
                    x: 72
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 72 - note.implicitWidth - 26
                    text: person.modelData.name
                    role: "strong"
                    color: person.standing === "" ? Theme.text : Theme.textMuted
                }
                Label {
                    id: note
                    anchors.right: parent.right
                    anchors.rightMargin: 20
                    anchors.verticalCenter: parent.verticalCenter
                    text: person.standing === "joined" ? qsTr("Joined") : person.standing === "invited" ? qsTr("Invited")
                        : person.modelData.presence === "playing" ? qsTr("In game") : person.modelData.presence === "online" ? qsTr("Online") : ""
                    role: "small"
                    color: person.standing === "joined" ? Theme.positive : Theme.textDim
                }
            }
        }

        Label {
            anchors.centerIn: friendList
            visible: pane.people.length === 0
            width: parent.width - 20
            horizontalAlignment: Text.AlignHCenter
            text: Friends.count === 0 ? qsTr("No friends on Modrinth yet. Send the link instead.") : qsTr("Nobody matches \"%1\"").arg(friendSearch.text)
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }

        Item {
            id: sendRow
            anchors.bottom: parent.bottom
            width: parent.width
            height: Theme.controlHeight

            Button {
                objectName: "shareSendInvites"
                width: parent.width
                variant: pane.chosenCount > 0 ? "primary" : "secondary"
                iconName: "send"
                enabled: pane.chosenCount > 0
                text: pane.chosenCount === 0 ? qsTr("Pick friends to invite") : qsTr("Send %Ln invites", "", pane.chosenCount)
                onClicked: pane.send()
            }
        }
    }
}
