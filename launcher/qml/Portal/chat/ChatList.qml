import QtQuick
import Portal
import Portal.Backend
import "../people"

// Everybody the player has written with, the newest first, and under them the friends who can be written to.
FocusScope {
    id: page

    readonly property int rows: view.count
    // One list of both, so the arrow keys go through all of it.
    readonly property var entries: {
        const talks = Chat.talks
        const known = {}
        const out = []
        for (const one of talks) {
            known[one.id] = true
            out.push({ kind: "talk", id: one.id, name: one.name, words: one.words, mine: one.mine, failed: one.failed, when: one.when, unread: one.unread, quiet: one.quiet, draft: one.draft })
        }
        const more = Friends.all.filter(f => !known[f.userId] && Chat.revision >= 0 && Chat.standing(f.userId) === "yes")
        if (more.length > 0) {
            if (out.length > 0)
                out.push({ kind: "head", id: "", name: qsTr("Other friends") })
            for (const f of more)
                out.push({ kind: "friend", id: f.userId, name: f.nick || f.name, words: "", mine: false, failed: false, when: "", unread: 0, quiet: false, draft: "" })
        }
        return out
    }
    readonly property bool off: Chat.me === "nobody"

    function focusList() {
        if (view.count === 0) {
            shut.forceActiveFocus(Qt.OtherFocusReason)
            return
        }
        view.currentIndex = Math.max(0, Math.min(view.currentIndex, view.count - 1))
        view.forceActiveFocus(Qt.OtherFocusReason)
    }

    ChatHead {
        id: head
        Label {
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Messages")
            role: "title"
        }
        IconButton {
            id: shut
            objectName: "chatClose"
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            iconName: "x"
            tip: qsTr("Close")
            onClicked: Chat.close()
        }
    }

    // Said where it matters and not only in Settings: nobody can write to somebody who switched it off.
    ChatNote {
        id: offNote
        anchors.top: head.bottom
        visible: page.off || Chat.me === "muted" || !Chat.up
        iconName: !Chat.up ? "wifi-off" : page.off ? "message-circle-off" : "shield-alert"
        words: !Chat.up ? qsTr("You're offline. Messages go out when you're back.") : page.off ? qsTr("You switched messages off.") : qsTr("Portal staff turned off posting for this account.")
        button: Chat.up && page.off ? qsTr("Switch on") : ""
        onPressed: Chat.setMe(true)
    }

    ListView {
        id: view
        objectName: "chatList"
        anchors.top: offNote.visible ? offNote.bottom : head.bottom
        anchors.bottom: where.top
        width: parent.width
        topMargin: 8
        bottomMargin: 8
        clip: true
        model: page.entries
        reuseItems: true
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: true
        visible: count > 0
        property bool padArrows: true
        // Opened with a press of the mouse there is no ring until a key is used.
        property bool byKeys: false
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Up || event.key === Qt.Key_Down || event.key === Qt.Key_Tab)
                byKeys = true
            event.accepted = false
        }
        onActiveFocusChanged: if (!activeFocus) byKeys = false
        // Past the headline between the two kinds of rows.
        property int came: 0
        onCurrentIndexChanged: {
            const one = page.entries[currentIndex]
            const down = currentIndex >= came
            came = currentIndex
            if (one && one.kind === "head")
                currentIndex += down && currentIndex < count - 1 ? 1 : -1
        }

        ScrollBar.vertical: ScrollBar {}
        SmoothWheel { flickable: view }

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Messages")

        delegate: Item {
            id: row

            required property int index
            required property var modelData
            readonly property bool head: modelData.kind === "head"
            readonly property var friend: {
                const all = Friends.all
                return !head && all.length >= 0 ? Friends.byId(modelData.id) : null
            }
            readonly property bool current: ListView.isCurrentItem && view.activeFocus && (view.byKeys || Pad.active)
            readonly property bool second: under.text.length > 0

            width: view.width
            height: head ? 34 : 60
            function press() {
                if (!head)
                    Chat.open(modelData.id)
            }

            Accessible.role: head ? Accessible.Heading : Accessible.ListItem
            Accessible.name: head ? modelData.name : [modelData.name, modelData.unread > 0 ? qsTr("%Ln new messages", "", modelData.unread) : "", modelData.words, modelData.when].filter(s => s.length > 0).join(", ")
            Accessible.onPressAction: press()

            Keys.onReturnPressed: press()
            Keys.onEnterPressed: press()
            Keys.onSpacePressed: press()

            Label {
                visible: row.head
                x: 20
                y: 12
                text: row.modelData.name
                role: "small"
                color: Theme.textDim
            }
            Rectangle {
                visible: !row.head
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                radius: Theme.radius
                color: area.pressed ? Theme.pressed : area.containsMouse ? Theme.hover : "transparent"
                FocusRing { visible: row.current }
            }
            PersonFace {
                visible: !row.head
                x: 18
                anchors.verticalCenter: parent.verticalCenter
                size: 38
                uuid: row.head ? "" : row.modelData.id
                name: row.modelData.name
                presence: row.friend ? row.friend.presence : "offline"
            }
            // They are here now: the same dot as on the Friends page.
            Rectangle {
                visible: row.friend !== null && row.friend.presence !== "offline"
                x: 48
                y: 40
                width: 11
                height: 11
                radius: 6
                color: Theme.positive
                border.width: 2
                border.color: Theme.surface
            }
            Label {
                id: name
                visible: !row.head
                x: 68
                y: row.second ? 11 : 21
                width: when.x - x - 8
                text: row.modelData.name
                role: "strong"
                font.weight: row.modelData.unread > 0 && !row.modelData.quiet ? Font.Bold : Font.DemiBold
            }
            Label {
                id: when
                visible: !row.head
                anchors.right: parent.right
                anchors.rightMargin: 20
                anchors.baseline: name.baseline
                text: row.modelData.when || ""
                role: "small"
                tabular: true
                color: row.modelData.unread > 0 && !row.modelData.quiet ? Theme.accentText : Theme.textDim
            }
            Label {
                id: under
                visible: !row.head && text.length > 0
                x: 68
                y: 32
                width: marks.x - x - 8
                text: row.modelData.draft ? qsTr("Draft: %1").arg(row.modelData.draft) : row.modelData.failed ? qsTr("Not sent.") : row.modelData.mine && row.modelData.words ? qsTr("You: %1").arg(row.modelData.words) : row.modelData.words || ""
                color: row.modelData.failed && !row.modelData.draft ? Theme.danger : row.modelData.unread > 0 ? Theme.text : Theme.textMuted
            }
            Row {
                id: marks
                visible: !row.head
                anchors.right: parent.right
                anchors.rightMargin: 20
                y: 32
                spacing: 6
                Icon {
                    visible: row.modelData.quiet === true
                    name: "bell-off"
                    size: 13
                    color: Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
                Rectangle {
                    visible: row.modelData.unread > 0
                    width: Math.max(18, number.implicitWidth + 10)
                    height: 18
                    radius: 9
                    color: row.modelData.quiet ? Theme.pressed : Theme.button
                    Label {
                        id: number
                        anchors.centerIn: parent
                        text: row.modelData.unread > 99 ? "99+" : String(row.modelData.unread || "")
                        font.pixelSize: 11
                        font.weight: Font.Bold
                        tabular: true
                        color: row.modelData.quiet ? Theme.text : Theme.buttonInk
                    }
                }
            }
            MouseArea {
                id: area
                anchors.fill: parent
                enabled: !row.head
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    view.currentIndex = row.index
                    row.press()
                }
            }
        }
    }

    EmptyState {
        anchors.top: offNote.visible ? offNote.bottom : head.bottom
        anchors.bottom: where.top
        width: parent.width
        visible: view.count === 0
        iconName: "message-circle"
        title: qsTr("No messages yet")
        detail: Friends.count === 0 ? qsTr("Add a friend, and you can write to each other here.") : qsTr("None of your friends can get messages yet. They need a newer Portal.")
    }

    // Where it all is, for whoever wonders. True of every message there is.
    Item {
        id: where
        anchors.bottom: parent.bottom
        width: parent.width
        height: words.height + 24
        Rectangle {
            x: 1
            width: parent.width - 1
            height: 1
            color: Theme.line
        }
        Label {
            id: words
            x: 20
            y: 12
            width: parent.width - 40
            text: qsTr("Your messages are kept on your PC. Portal only holds one until the friend it's for gets it, for %Ln days at most.", "", Chat.keptDays)
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.25
        }
    }
}
