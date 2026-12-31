import QtQuick
import Portal
import Portal.Backend
import "../people"

// Everybody the player has written with, the newest first, and under them the friends who can be written to: those who
// are here now before the others.
FocusScope {
    id: page

    // It stands beside the conversation, and shows which one is open.
    property bool wide: false
    readonly property int rows: entries.length
    readonly property string wanted: find.text.trim().toLowerCase()
    readonly property bool off: Chat.me === "nobody"

    readonly property var entries: {
        const match = (...names) => wanted.length === 0 || names.some(n => String(n || "").toLowerCase().includes(wanted))
        const known = {}
        const out = []
        for (const one of Chat.talks) {
            known[one.id] = true
            const friend = Friends.byId(one.id)
            if (match(one.name, friend ? friend.name : ""))
                out.push({ kind: "talk", id: one.id, name: one.name, words: one.words, mine: one.mine, failed: one.failed, when: one.when, unread: one.unread, quiet: one.quiet, draft: one.draft })
        }
        const more = Friends.all.filter(f => !known[f.userId] && Chat.revision >= 0 && Chat.standing(f.userId) === "yes" && match(f.nick, f.name))
        const here = more.filter(f => Friends.presenceKnown && f.presence !== "offline")
        const away = more.filter(f => !Friends.presenceKnown || f.presence === "offline")
        const add = (title, people) => {
            if (people.length === 0)
                return
            if (out.length > 0 || Friends.presenceKnown)
                out.push({ kind: "head", id: title, name: title })
            people.sort((a, b) => (a.nick || a.name).localeCompare(b.nick || b.name))
            for (const f of people)
                out.push({ kind: "friend", id: f.userId, name: f.nick || f.name, words: "", mine: false, failed: false, when: "", unread: 0, quiet: false, draft: "" })
        }
        add(qsTr("Online"), here)
        add(Friends.presenceKnown ? qsTr("Offline") : qsTr("Other friends"), away)
        return out
    }
    // Rows keep their place and their scroll when something in them changes, and one that got a new message moves up.
    onEntriesChanged: sync()
    Component.onCompleted: sync()
    function sync() {
        for (let i = 0; i < entries.length; i++) {
            const key = entries[i].kind + ":" + entries[i].id
            let at = i
            while (at < keys.count && keys.get(at).key !== key)
                at++
            if (at === keys.count)
                keys.insert(i, { key: key })
            else if (at !== i)
                keys.move(at, i, 1)
        }
        if (keys.count > entries.length)
            keys.remove(entries.length, keys.count - entries.length)
    }
    ListModel { id: keys }

    function focusList() {
        if (view.count === 0) {
            focusSearch()
            return
        }
        view.currentIndex = Math.max(0, Math.min(view.currentIndex, view.count - 1))
        view.forceActiveFocus(Qt.OtherFocusReason)
    }
    function focusSearch() {
        find.forceActiveFocus(Qt.ShortcutFocusReason)
        find.selectAll()
    }
    // The conversation before or after one, round and round.
    function beside(id, by) {
        const people = entries.filter(e => e.kind === "talk")
        if (people.length === 0)
            return ""
        const at = people.findIndex(e => e.id === id)
        return people[at < 0 ? 0 : (at + by + people.length) % people.length].id
    }

    ChatHead {
        id: head
        ruled: false
        SearchField {
            id: find
            objectName: "chatFind"
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            placeholderText: qsTr("Find a friend")
            KeyNavigation.down: view
            Keys.onReturnPressed: {
                const first = page.entries.find(e => e.kind !== "head")
                if (first) {
                    Chat.show(first.id)
                    clear()
                }
            }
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
        topMargin: 2
        bottomMargin: 8
        clip: true
        model: keys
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
        // Past the headline between two kinds of rows.
        property int came: 0
        onCurrentIndexChanged: {
            const one = page.entries[currentIndex]
            const down = currentIndex >= came
            came = currentIndex
            if (one && one.kind === "head")
                currentIndex += (down || currentIndex === 0) && currentIndex < count - 1 ? 1 : -1
        }

        ScrollBar.vertical: ScrollBar {}
        SmoothWheel { flickable: view }

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Messages")

        move: Transition {
            enabled: !Theme.reduceMotion
            NumberAnimation { property: "y"; duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
        displaced: Transition {
            enabled: !Theme.reduceMotion
            NumberAnimation { property: "y"; duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }

        delegate: Item {
            id: row

            required property int index
            readonly property var one: page.entries[index] || ({ kind: "head", id: "", name: "", words: "", mine: false, failed: false, when: "", unread: 0, quiet: false, draft: "" })
            readonly property bool head: one.kind === "head"
            readonly property var friend: {
                const all = Friends.all
                return !head && all.length >= 0 ? Friends.byId(one.id) : null
            }
            readonly property bool online: friend !== null && Friends.presenceKnown && friend.presence !== "offline"
            readonly property bool open: page.wide && !head && one.id === Chat.peer
            readonly property bool current: ListView.isCurrentItem && view.activeFocus && (view.byKeys || Pad.active)
            readonly property bool loud: one.unread > 0 && !one.quiet
            // What a friend is doing, where there is nothing they wrote.
            readonly property string doing: !friend || !Friends.presenceKnown ? "" : friend.presence === "playing" ? (friend.playing ? qsTr("Playing %1").arg(friend.playing) : qsTr("In a game"))
                                          : friend.presence === "offline" ? "" : friend.idle ? qsTr("Away") : qsTr("Online")

            width: view.width
            height: head ? 34 : 58
            function press() {
                if (!head)
                    Chat.show(one.id)
            }

            Accessible.role: head ? Accessible.Heading : Accessible.ListItem
            Accessible.name: head ? one.name : [one.name, one.unread > 0 ? qsTr("%Ln new messages", "", one.unread) : "", under.text, one.when].filter(s => s && s.length > 0).join(", ")
            Accessible.selected: open
            Accessible.onPressAction: press()

            Keys.onReturnPressed: press()
            Keys.onEnterPressed: press()
            Keys.onSpacePressed: press()

            Label {
                visible: row.head
                x: 18
                y: 13
                text: row.one.name
                role: "small"
                font.weight: Font.DemiBold
                color: Theme.textDim
            }
            Rectangle {
                id: plate
                visible: !row.head
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                anchors.topMargin: 1
                anchors.bottomMargin: 1
                radius: Theme.radius
                color: area.pressed ? Theme.pressed : row.open ? Theme.accentWash : area.containsMouse ? Theme.hover : "transparent"
                Behavior on color {
                    ColorAnimation { duration: Theme.fast }
                }
                FocusRing { visible: row.current }
            }
            PersonFace {
                visible: !row.head
                x: 18
                anchors.verticalCenter: parent.verticalCenter
                size: 36
                uuid: row.head ? "" : row.one.id
                name: row.one.name
                presence: row.friend ? row.friend.presence : "offline"
            }
            // They are here now: the same dot as on the Friends page.
            Rectangle {
                visible: row.online
                x: 46
                y: 39
                width: 11
                height: 11
                radius: 6
                color: row.friend && row.friend.idle ? Theme.warning : Theme.positive
                border.width: 2
                border.color: Theme.sunken
            }
            Label {
                id: name
                visible: !row.head
                x: 66
                y: under.visible ? 11 : 20
                width: when.x - x - 8
                text: row.one.name
                role: "strong"
                font.weight: row.loud ? Font.Bold : Font.DemiBold
            }
            Label {
                id: when
                visible: !row.head
                anchors.right: parent.right
                anchors.rightMargin: 18
                anchors.baseline: name.baseline
                text: row.one.when || ""
                role: "small"
                tabular: true
                color: row.loud ? Theme.accentText : Theme.textDim
            }
            Label {
                id: under
                visible: !row.head && text.length > 0
                x: 66
                y: 31
                width: marks.x - x - 8
                text: row.one.draft ? qsTr("Draft: %1").arg(row.one.draft) : row.one.failed ? qsTr("Not sent.") : row.one.mine && row.one.words ? qsTr("You: %1").arg(row.one.words) : row.one.words || row.doing
                color: row.one.failed && !row.one.draft ? Theme.danger : row.one.unread > 0 ? Theme.text : row.one.kind === "friend" && row.friend && row.friend.presence === "playing" ? Theme.positive : Theme.textMuted
            }
            Row {
                id: marks
                visible: !row.head
                anchors.right: parent.right
                anchors.rightMargin: 18
                y: 31
                spacing: 6
                Icon {
                    visible: row.one.quiet === true
                    name: "bell-off"
                    size: 13
                    color: Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
                Rectangle {
                    visible: row.one.unread > 0
                    width: Math.max(18, number.implicitWidth + 10)
                    height: 18
                    radius: 9
                    color: row.one.quiet ? Theme.pressed : Theme.button
                    Label {
                        id: number
                        anchors.centerIn: parent
                        text: row.one.unread > 99 ? "99+" : String(row.one.unread || "")
                        font.pixelSize: 11
                        font.weight: Font.Bold
                        tabular: true
                        color: row.one.quiet ? Theme.text : Theme.buttonInk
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
        visible: view.count === 0 && (page.wanted.length > 0 || !page.wide)
        quiet: page.wanted.length > 0
        iconName: "message-circle"
        title: page.wanted.length > 0 ? qsTr("Nobody by that name") : qsTr("No messages yet")
        detail: page.wanted.length > 0 ? qsTr("Only friends who can get messages are here.") : Friends.count === 0 ? qsTr("Add a friend, and you can write to each other here.") : qsTr("None of your friends can get messages yet. They need a newer Portal.")
    }

    // Where it all is, for whoever wonders. True of every message there is.
    Item {
        id: where
        anchors.bottom: parent.bottom
        width: parent.width
        height: words.height + 24
        Rectangle {
            x: 18
            width: parent.width - 36
            height: 1
            color: Theme.line
        }
        Icon {
            x: 18
            y: 12
            name: "lock"
            size: 13
            color: Theme.textDim
        }
        Label {
            id: words
            x: 40
            y: 11
            width: parent.width - 58
            text: qsTr("Your messages are kept on your PC. Portal only holds one until the friend it's for gets it, for %Ln days at most.", "", Chat.keptDays)
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.25
        }
    }
}
