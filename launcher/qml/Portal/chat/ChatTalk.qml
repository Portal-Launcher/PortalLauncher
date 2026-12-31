import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../friends"
import "../people"

// The conversation with one friend: what was said, and the field to write in.
FocusScope {
    id: talk

    // As the friends list has them; null for somebody who is not on it.
    property var friend: null
    // The list is not beside it, so there is a way back to it.
    property bool alone: false

    readonly property string standing: Chat.revision >= 0 && Chat.peer.length > 0 ? Chat.standing(Chat.peer) : ""
    readonly property bool away: friend !== null && friend.presence === "offline" && Friends.presenceKnown && Chat.up
    readonly property bool mayWrite: Chat.me === "friends" && standing === "yes"
    readonly property int length: Chat.lengthOf(field.text)
    readonly property bool tooLong: length > Chat.longest || Chat.linesOf(field.text) > 12
    readonly property bool atEnd: view.atYEnd
    readonly property int lines: view.count
    readonly property string noteWords: note.visible ? note.words : ""
    readonly property var instance: friend && friend.instanceId.length > 0 && Library.revision >= 0 ? Library.byId(friend.instanceId) : null
    readonly property var invite: friend && friend.inviteId.length > 0 && Friends.invites.length >= 0 ? Friends.inviteById(friend.inviteId) : null
    readonly property string world: friend && friend.presence === "playing" ? friend.world || "" : ""
    readonly property bool canJoin: friend !== null && friend.presence === "playing" && ((world.length > 0 && Together.canJoinWorlds) || instance !== null || invite !== null)
    property bool settled: false
    // Came in while the player was reading further up.
    property bool below: false

    signal navigate(string page, var args)

    objectName: "chatTalkRoot"
    function askReport(ids) { reportAsk.build().ask(ids) }

    function focusField() {
        if (field.visible && field.enabled)
            field.forceActiveFocus(Qt.OtherFocusReason)
        else
            moreButton.forceActiveFocus(Qt.OtherFocusReason)
    }
    // Only what is really on the screen of somebody who is there counts as read.
    function look() {
        if (visible && Chat.shown && Window.active && view.atYEnd)
            Chat.look()
    }
    function toEnd() {
        // Rows that were made while nobody saw them have not all found their height yet.
        view.forceLayout()
        view.positionViewAtBeginning()
        view.stick = true
        below = false
        look()
    }
    function send(sure) {
        if (!mayWrite || tooLong || Chat.lengthOf(field.text) === 0)
            return
        if (sure !== true && Chat.looksSecret(field.text)) {
            secretAsk.open()
            return
        }
        if (Chat.send(field.text)) {
            field.clear()
            toEnd()
        } else {
            Chat.say("error", qsTr("The message could not be kept"), qsTr("Your drive may be full. What you wrote is still in the field."))
        }
    }
    // At the cursor, in place of what is selected.
    function put(emoji) {
        if (field.selectedText.length > 0)
            field.remove(field.selectionStart, field.selectionEnd)
        field.insert(field.cursorPosition, emoji)
    }
    // Their profile is a page of the launcher.
    function profile() {
        People.open(Chat.peer, friend ? friend.name : Chat.peerName)
        Chat.toLauncher()
    }
    function openLink(address) {
        const link = Chat.linkAt(address)
        if (link.own) {
            Chat.follow(address)
            return
        }
        linkAsk.address = address
        linkAsk.shown = link.address
        linkAsk.host = link.host
        linkAsk.build()
        linkAsk.open()
    }

    onVisibleChanged: {
        settled = false
        if (visible)
            settle.restart()
    }
    Timer {
        id: settle
        interval: 300
        onTriggered: talk.settled = true
    }
    Window.onActiveChanged: look()
    Connections {
        target: Chat
        function onPeerChanged() {
            field.keep()
            field.peer = Chat.peer
            field.text = Chat.peer.length > 0 ? Chat.draft() : ""
            field.cursorPosition = field.length
            talk.below = false
            talk.settled = false
            settle.restart()
            Qt.callLater(talk.toEnd)
        }
        function onChanged() { Qt.callLater(talk.look) }
        function onShownChanged() {
            if (!Chat.shown)
                field.keep()
            else
                Qt.callLater(talk.look)
        }
    }

    ChatHead {
        id: head

        IconButton {
            id: goBack
            objectName: "chatBack"
            visible: talk.alone
            anchors.verticalCenter: parent.verticalCenter
            iconName: "arrow-left"
            tip: qsTr("All messages")
            onClicked: Chat.show("")
        }
        // Who it is, and the way to their profile.
        T.Button {
            id: who
            objectName: "chatWho"
            x: talk.alone ? 38 : 0
            // No wider than what it says, so the empty part of the strip is not a button.
            width: Math.min(ways.x - x - 8, 62 + Math.max(whoName.implicitWidth, line.implicitWidth))
            height: 44
            anchors.verticalCenter: parent.verticalCenter
            hoverEnabled: true
            focusPolicy: Qt.StrongFocus
            Keys.onReturnPressed: click()
            onClicked: talk.profile()
            Accessible.role: Accessible.Button
            Accessible.name: [Chat.peerName, line.text].filter(s => s.length > 0).join(", ")
            Accessible.description: qsTr("View profile")
            background: Rectangle {
                radius: Theme.radius
                color: who.down ? Theme.pressed : who.hovered ? Theme.hover : "transparent"
                FocusRing { visible: who.visualFocus }
            }
            contentItem: Item {
                PersonFace {
                    x: 6
                    anchors.verticalCenter: parent.verticalCenter
                    size: 32
                    uuid: Chat.peer
                    name: Chat.peerName
                    presence: talk.friend ? talk.friend.presence : "offline"
                }
                Label {
                    id: whoName
                    x: 48
                    y: line.visible ? 4 : 13
                    width: parent.width - 54
                    text: Chat.peerName
                    role: "strong"
                    font.weight: Font.DemiBold
                }
                Label {
                    id: line
                    visible: text.length > 0
                    x: 48
                    y: 23
                    width: parent.width - 54
                    text: !talk.friend || !Friends.presenceKnown ? "" : talk.friend.presence === "playing" ? (talk.friend.playing ? qsTr("Playing %1").arg(talk.friend.playing) : qsTr("In a game"))
                        : talk.friend.presence === "offline" ? qsTr("Offline") : talk.friend.idle ? qsTr("Away") : qsTr("Online")
                    role: "small"
                    color: talk.friend && talk.friend.presence !== "offline" && !talk.friend.idle ? Theme.positive : Theme.textDim
                }
            }
        }
        Row {
            id: ways
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            JoinButton {
                visible: talk.canJoin
                anchors.verticalCenter: parent.verticalCenter
                primary: false
                instance: talk.instance
                invite: talk.invite
                friendName: Chat.peerName
                packName: talk.friend ? talk.friend.playing : ""
                server: talk.friend ? talk.friend.server || "" : ""
                world: Together.canJoinWorlds ? talk.world : ""
                friendId: Chat.peer
                // What it asks before the game starts, and how the start goes, is in the launcher.
                onClicked: {
                    Friends.join(Chat.peer)
                    Chat.toLauncher()
                }
            }
            IconButton {
                id: moreButton
                objectName: "chatMore"
                iconName: "ellipsis"
                tip: qsTr("More")
                onClicked: more.popup(moreButton, 0, moreButton.height + 6)
            }
        }
    }

    ListView {
        id: view
        objectName: "chatLines"
        anchors.top: head.bottom
        anchors.bottom: foot.top
        width: parent.width
        clip: true
        // Rows made while the panel is out of sight take no room, and would lie on each other once it is in sight.
        model: talk.visible ? Chat.lines : null
        onModelChanged: Qt.callLater(talk.toEnd)
        verticalLayoutDirection: ListView.BottomToTop
        // The room under the newest one.
        header: Item {
            width: 1
            height: 12
        }
        boundsBehavior: Flickable.StopAtBounds
        cacheBuffer: 600
        reuseItems: false
        property bool padArrows: true

        ScrollBar.vertical: ScrollBar {}
        SmoothWheel { flickable: view }

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Messages with %1").arg(Chat.peerName)

        // A page of older ones when the first is near.
        onContentYChanged: {
            if (Chat.more && contentY < originY + 300)
                Chat.older()
            // The wheel moves it without a movement of its own.
            if (!moving)
                stick = atYEnd
            if (atYEnd && talk.below) {
                talk.below = false
                talk.look()
            }
        }
        onCountChanged: if (count > 0 && Chat.more && contentHeight < height + 300) Qt.callLater(Chat.older)

        add: Transition {
            // Only what comes in while somebody is looking, not the whole conversation when it opens.
            enabled: !Theme.reduceMotion && talk.settled
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.normal }
            NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: Theme.normal; easing.type: Easing.OutCubic }
        }

        delegate: ChatBubble {
            width: view.width
            onLinkRequested: address => talk.openLink(address)
            onMenuRequested: (anchor, x, y) => {
                wordsMenu.words = words
                wordsMenu.messageId = messageId
                wordsMenu.failed = failed
                wordsMenu.mine = mine
                wordsMenu.popup(anchor, x, y)
            }
        }

        // The very beginning, once there is nothing before it.
        footer: Item {
            visible: !Chat.more
            width: view.width
            height: visible ? begin.height + 40 : 0

            Column {
                id: begin
                x: 32
                y: 20
                width: parent.width - 64
                spacing: 8
                PersonFace {
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: 64
                    uuid: Chat.peer
                    name: Chat.peerName
                }
                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("This is the start of your messages with %1.").arg(Chat.peerName)
                    role: "strong"
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Never send a password or a sign-in code to anyone, friends included.")
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.25
                }
            }
        }

        Connections {
            target: Chat
            function onSpoken() {
                if (!view.stick)
                    talk.below = true
            }
        }
        // Whoever reads the newest stays with the newest; whoever went further up is left there.
        property bool stick: true
        // The field grew, or a note came up under it.
        onHeightChanged: if (stick) Qt.callLater(talk.toEnd)
        onMovementEnded: stick = atYEnd
        Connections {
            target: Chat.lines
            function onRowsInserted(parent, first) {
                if (first === 0 && (view.stick || view.atYEnd))
                    Qt.callLater(talk.toEnd)
            }
        }
    }

    // Down to what came in meanwhile.
    Button {
        id: down
        objectName: "chatDown"
        visible: opacity > 0
        opacity: talk.below ? 1 : 0
        anchors.horizontalCenter: view.horizontalCenter
        anchors.bottom: view.bottom
        anchors.bottomMargin: 10
        size: "sm"
        variant: "primary"
        iconName: "arrow-down"
        text: qsTr("New messages")
        onClicked: talk.toEnd()
        Behavior on opacity {
            NumberAnimation { duration: Theme.fast }
        }
    }

    Column {
        id: foot
        anchors.bottom: parent.bottom
        width: parent.width

        ChatNote {
            id: note
            objectName: "chatNote"
            visible: words.length > 0
            iconName: !Chat.up ? "wifi-off" : Chat.me === "nobody" ? "message-circle-off" : Chat.me === "muted" ? "shield-alert" : talk.standing === "yes" ? "moon" : "info"
            words: !Chat.up ? qsTr("You're offline. Messages go out when you're back.")
                 : Chat.me === "nobody" ? qsTr("You switched messages off.")
                 : Chat.me === "muted" ? qsTr("Portal staff turned off posting for this account.")
                 : talk.standing !== "yes" ? Chat.standingWords(Chat.peer)
                 : talk.away ? qsTr("%1 isn't on Portal right now. They get it when they're back, for up to %Ln days.", "", Chat.keptDays).arg(Chat.peerName) : ""
            button: Chat.up && Chat.me === "nobody" ? qsTr("Switch on") : ""
            onPressed: Chat.setMe(true)
        }

        Item {
            visible: talk.mayWrite
            width: parent.width
            height: visible ? box.height + 22 : 0

            Rectangle {
                id: box
                x: 16
                y: 6
                width: parent.width - 32
                height: Math.max(42, Math.min(field.contentHeight + 20, 140))
                radius: 12
                color: field.activeFocus ? Theme.window : boxHover.hovered ? Theme.hover : Theme.raised
                border.width: 1
                border.color: talk.tooLong ? Theme.danger : field.activeFocus ? Theme.accentLine : Theme.line
                Behavior on color {
                    ColorAnimation { duration: Theme.fast }
                }
                HoverHandler { id: boxHover }

                Flickable {
                    id: scroll
                    anchors.fill: parent
                    anchors.rightMargin: 80
                    contentWidth: width
                    contentHeight: field.height
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}

                    T.TextArea {
                        id: field
                        objectName: "chatField"
                        property string peer: ""

                        width: scroll.width
                        height: Math.max(scroll.height, contentHeight + topPadding + bottomPadding)
                        leftPadding: 13
                        rightPadding: 6
                        topPadding: 11
                        bottomPadding: 9
                        color: Theme.text
                        selectionColor: Theme.alpha(Theme.accent, 0.4)
                        selectedTextColor: Theme.text
                        placeholderText: qsTr("Message %1").arg(Chat.peerName)
                        placeholderTextColor: Theme.textDim
                        font.family: Theme.fontUi
                        font.pixelSize: 14
                        wrapMode: TextEdit.Wrap
                        textFormat: TextEdit.PlainText
                        selectByMouse: true
                        verticalAlignment: TextEdit.AlignTop

                        // What was half written is there the next time.
                        function keep() {
                            saver.stop()
                            if (peer.length > 0 && peer === Chat.peer)
                                Chat.setDraft(text)
                        }
                        onTextChanged: saver.restart()
                        Component.onCompleted: {
                            peer = Chat.peer
                            text = peer.length > 0 ? Chat.draft() : ""
                        }
                        onCursorRectangleChanged: {
                            if (cursorRectangle.y + cursorRectangle.height + bottomPadding > scroll.contentY + scroll.height)
                                scroll.contentY = cursorRectangle.y + cursorRectangle.height + bottomPadding - scroll.height
                            else if (cursorRectangle.y - topPadding < scroll.contentY)
                                scroll.contentY = Math.max(0, cursorRectangle.y - topPadding)
                        }

                        // Enter sends it, and with Shift it is a new line. What an input method is still putting together stays.
                        Keys.onPressed: event => {
                            const enter = event.key === Qt.Key_Return || event.key === Qt.Key_Enter
                            if (!enter || (event.modifiers & Qt.ShiftModifier) || preeditText.length > 0)
                                return
                            event.accepted = true
                            if (!event.isAutoRepeat)
                                talk.send()
                        }
                        Keys.onTabPressed: nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
                        Keys.onBacktabPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)

                        Accessible.role: Accessible.EditableText
                        Accessible.name: placeholderText

                        Timer {
                            id: saver
                            interval: 1200
                            onTriggered: field.keep()
                        }
                        Label {
                            visible: field.text.length === 0 && field.preeditText.length === 0
                            x: field.leftPadding
                            y: field.topPadding
                            width: field.width - 20
                            text: field.placeholderText
                            font.pixelSize: 14
                            color: Theme.textDim
                        }
                    }
                }
                // Only near the end does it matter how long it is.
                Label {
                    visible: talk.length > Chat.longest * 0.85
                    anchors.right: smile.left
                    anchors.rightMargin: 2
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 4
                    text: String(Chat.longest - talk.length)
                    role: "small"
                    tabular: true
                    color: talk.tooLong ? Theme.danger : Theme.textDim
                    Accessible.name: qsTr("%Ln characters left", "", Math.max(0, Chat.longest - talk.length))
                }
                IconButton {
                    id: smile
                    objectName: "chatSmile"
                    anchors.right: go.left
                    anchors.rightMargin: 2
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 4
                    iconName: "smile"
                    tip: qsTr("Emoji")
                    showTip: !emoji.visible
                    active: emoji.visible
                    quiet: true
                    onClicked: emoji.visible ? emoji.close() : emoji.open()

                    ChatEmoji {
                        id: emoji
                        x: smile.width - width
                        y: -height - 8
                        onPicked: one => talk.put(one)
                        onClosed: field.forceActiveFocus(Qt.OtherFocusReason)
                    }
                }
                IconButton {
                    id: go
                    objectName: "chatSend"
                    anchors.right: parent.right
                    anchors.rightMargin: 4
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 4
                    iconName: "send-horizontal"
                    tip: qsTr("Send")
                    enabled: talk.length > 0 && !talk.tooLong
                    iconColor: enabled ? Theme.accentText : Theme.textDisabled
                    onClicked: talk.send()
                }
            }
        }
    }

    Menu {
        id: more

        MenuItem {
            text: qsTr("View profile")
            iconName: "user-round"
            onTriggered: talk.profile()
        }
        MenuItem {
            objectName: "chatMute"
            visible: talk.friend !== null
            enabled: visible && Chat.up
            readonly property bool quiet: Chat.revision >= 0 && Chat.quiet(Chat.peer)
            text: quiet ? qsTr("Unmute") : qsTr("Mute")
            iconName: quiet ? "bell" : "bell-off"
            onTriggered: Chat.mute(Chat.peer, !quiet)
        }
        MenuSeparator {}
        MenuItem {
            objectName: "chatReport"
            text: qsTr("Report...")
            iconName: "flag"
            enabled: Chat.up && Chat.lines.count > 0
            onTriggered: talk.askReport([])
        }
        MenuItem {
            objectName: "chatBlock"
            visible: Friends.source === "portal" && !Together.blocked.some(b => b.userId === Chat.peer)
            enabled: visible && Chat.up
            text: qsTr("Block...")
            iconName: "ban"
            destructive: true
            onTriggered: blockAsk.open()
        }
        MenuItem {
            objectName: "chatClear"
            text: qsTr("Delete conversation...")
            iconName: "trash-2"
            destructive: true
            enabled: Chat.lines.count > 0
            onTriggered: clearAsk.open()
        }
    }
    Menu {
        id: wordsMenu
        property string words
        property string messageId
        property bool failed: false
        property bool mine: false

        MenuItem {
            text: qsTr("Copy")
            iconName: "copy"
            onTriggered: Chat.copy(wordsMenu.words)
        }
        MenuItem {
            visible: wordsMenu.failed
            enabled: visible
            text: qsTr("Try again")
            iconName: "refresh-cw"
            onTriggered: Chat.again(wordsMenu.messageId)
        }
        MenuItem {
            visible: wordsMenu.failed
            enabled: visible
            text: qsTr("Delete")
            iconName: "trash-2"
            destructive: true
            onTriggered: Chat.drop(wordsMenu.messageId)
        }
        MenuItem {
            visible: !wordsMenu.mine
            enabled: visible && Chat.up
            text: qsTr("Report...")
            iconName: "flag"
            onTriggered: talk.askReport([wordsMenu.messageId])
        }
    }

    LazyDialog {
        id: linkAsk
        property string address
        property string shown
        property string host
        dialog: Dialog {
            objectName: "chatLinkDialog"
            title: qsTr("Open this link?")
            subtitle: qsTr("It leads to %1, which isn't part of Portal.").arg(linkAsk.host)
            Label {
                width: parent.width
                text: linkAsk.shown
                color: Theme.textMuted
                wrapMode: Text.WrapAnywhere
                maximumLineCount: 4
            }
            actions: [
                Button {
                    text: qsTr("Cancel")
                    onClicked: linkAsk.close()
                },
                Button {
                    text: qsTr("Copy")
                    iconName: "copy"
                    onClicked: {
                        Chat.copy(linkAsk.shown)
                        linkAsk.close()
                    }
                },
                Button {
                    objectName: "chatLinkOpen"
                    variant: "primary"
                    iconName: "external-link"
                    text: qsTr("Open")
                    onClicked: {
                        linkAsk.close()
                        Chat.follow(linkAsk.address)
                    }
                }
            ]
        }
    }
    LazyDialog {
        id: secretAsk
        dialog: Dialog {
            objectName: "chatSecretDialog"
            title: qsTr("Send this?")
            subtitle: qsTr("It looks like a sign-in code or a key. Whoever has it could get into your account. Nobody from Portal ever asks for one.")
            onClosed: field.forceActiveFocus()
            actions: [
                Button {
                    objectName: "chatSecretSend"
                    variant: "dangerQuiet"
                    text: qsTr("Send anyway")
                    onClicked: {
                        secretAsk.close()
                        talk.send(true)
                    }
                },
                Button {
                    variant: "primary"
                    text: qsTr("Cancel")
                    onClicked: secretAsk.close()
                }
            ]
        }
    }
    LazyDialog {
        id: clearAsk
        dialog: Dialog {
            objectName: "chatClearDialog"
            title: qsTr("Delete this conversation?")
            subtitle: qsTr("It goes from this PC. %1 keeps their copy.").arg(Chat.peerName)
            actions: [
                Button {
                    text: qsTr("Cancel")
                    onClicked: clearAsk.close()
                },
                Button {
                    objectName: "chatClearConfirm"
                    variant: "danger"
                    iconName: "trash-2"
                    text: qsTr("Delete")
                    onClicked: {
                        clearAsk.close()
                        Chat.clear(Chat.peer)
                    }
                }
            ]
        }
    }
    LazyDialog {
        id: blockAsk
        dialog: Dialog {
            objectName: "chatBlockDialog"
            title: qsTr("Block %1?").arg(Chat.peerName)
            subtitle: qsTr("They're removed from your friends list, and you can't write to each other any more. They aren't told.")
            actions: [
                Button {
                    text: qsTr("Cancel")
                    onClicked: blockAsk.close()
                },
                Button {
                    // First: what was written goes out of sight with them.
                    text: qsTr("Report first")
                    iconName: "flag"
                    onClicked: {
                        blockAsk.close()
                        talk.askReport([])
                    }
                },
                Button {
                    objectName: "chatBlockConfirm"
                    variant: "danger"
                    iconName: "ban"
                    text: qsTr("Block")
                    onClicked: {
                        blockAsk.close()
                        Together.block(Chat.peer, talk.friend ? talk.friend.name : Chat.peerName)
                        Chat.show("")
                    }
                }
            ]
        }
    }
    LazyDialog {
        id: reportAsk
        dialog: ChatReport {}
    }
}
