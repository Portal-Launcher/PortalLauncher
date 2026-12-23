import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "Social.js" as Social

// A friend helps with a pack that crashes or runs badly. Three sides of one window: what is about to be sent, with every
// sentence there to be taken out; what a friend sent, with the likely causes beside it; and what they propose, which
// waits for a press each.
Dialog {
    id: dialog

    // "send", "read" or "cure"
    property string view: "send"
    property string letterId: ""
    property string instanceId: ""
    property string who: ""
    property var ready: null
    property var leftOut: []
    // Fixes the helper leaves out, as "cause/fix".
    property var skipped: []
    // Friends to ask how it runs for them, and the ones among those who answered whose answer is open.
    property var asking: []
    property bool choosing: false
    property string reading: ""
    // Something is taken back without the window going with it.
    property bool staying: false
    property string problem: ""
    property bool working: false

    readonly property var letter: letterId.length > 0 && HelpDesk.revision >= 0 ? HelpDesk.letter(letterId) : ({})
    readonly property var friends: opened && view === "send" && HelpDesk.revision >= 0 ? HelpDesk.friendsFor(instanceId) : []
    readonly property var seen: opened && view === "send" && letterId.length === 0 && HelpDesk.revision >= 0 ? HelpDesk.seenBy(instanceId) : []
    readonly property var comparable: opened && view === "read" && HelpDesk.revision >= 0 ? HelpDesk.comparable(letterId) : []
    readonly property var friend: letter.id !== undefined ? letter.who : (friends.find(f => f.id === who) || ({ id: "", name: "", uuid: "" }))
    readonly property var changes: opened && view === "changes" && HelpDesk.revision >= 0 ? HelpDesk.changesIn(instanceId) : []
    readonly property string packName: letter.name && letter.name.length > 0 ? letter.name : qsTr("the game")
    // What would be proposed: every fix of every cause that is not left out, each once.
    readonly property var chosen: {
        const out = []
        const causes = letter.causes || []
        for (let c = 0; c < causes.length; c++)
            for (let f = 0; f < causes[c].fixes.length; f++) {
                const fix = causes[c].fixes[f]
                if (skipped.indexOf(c + "/" + f) < 0 && !out.some(o => o.do === fix.do && o.to === fix.to))
                    out.push(fix)
            }
        return out
    }

    function reset() {
        ready = null
        leftOut = []
        skipped = []
        asking = []
        choosing = false
        reading = ""
        staying = false
        problem = ""
        working = false
    }
    // Asking for help with an instance. friendId may be empty: it is chosen here.
    function askFor(id, friendId) {
        reset()
        view = "send"
        letterId = ""
        instanceId = id
        who = friendId || ""
        open()
        HelpDesk.prepare(id)
    }
    function show(which) {
        let id = which
        let now = HelpDesk.letter(id)
        // Something to compare with is read beside what it is compared to.
        if (now.about && now.about.length > 0) {
            id = now.about
            now = HelpDesk.letter(id)
        }
        if (now.id === undefined)
            return
        reset()
        letterId = id
        instanceId = now.instanceId
        who = now.who.id
        view = now.mine ? (now.ask ? "send" : "cure") : "read"
        open()
        if (view === "send" && instanceId.length > 0)
            HelpDesk.prepare(instanceId)
        else if (view === "read")
            HelpDesk.look(id)
    }
    // What help has changed in an instance, whoever it came from and however long ago.
    function showChanges(id) {
        reset()
        letterId = ""
        who = ""
        instanceId = id
        view = "changes"
        open()
    }

    objectName: "helpDialog"
    width: Math.min(560, roomWide - 48)
    title: view === "changes" ? qsTr("What help changed here") : view === "send" ? (letter.compare === true ? qsTr("Show %1 how %2 runs").arg(friend.name).arg(packName) : letter.ask === true ? qsTr("Let %1 help").arg(friend.name) : qsTr("Ask a friend for help")) : view === "read" ? qsTr("Help %1 with %2").arg(friend.name).arg(packName) : qsTr("What %1 found").arg(friend.name)
    subtitle: view === "changes" ? qsTr("Play for a while. You can undo what didn't help.")
            : view === "send" ? qsTr("This is all they get to see. No files, no log, and nobody else's name.")
            : view === "read" ? (letter.ask === true ? "" : qsTr("Portal compared it with how it runs for you."))
            : letter.answered > 0 && letter.fixes.length > 0 ? qsTr("Nothing changes until you press it, and each can be undone, also after you played.") : ""

    // The last of them was undone.
    onChangesChanged: if (opened && view === "changes" && changes.length === 0) close()
    // Closed by the other one while it is up.
    onLetterChanged: if (opened && letterId.length > 0 && letter.id === undefined) close()

    Connections {
        target: HelpDesk
        enabled: dialog.opened
        function onPrepared(id, what) {
            if (id === dialog.instanceId)
                dialog.ready = what
        }
        function onTold(what, problem) {
            // Over with its answer, good or bad: the next one is about something else.
            const stays = what === "close" && dialog.staying
            if (stays)
                dialog.staying = false
            dialog.working = false
            dialog.problem = problem
            if (problem.length > 0 || stays)
                return
            if (what === "compare") {
                dialog.asking = []
                dialog.choosing = false
                return
            }
            if (what === "send")
                App.toast("success", qsTr("%1 has it now").arg(dialog.friend.name), dialog.letter.compare === true ? "" : qsTr("You hear about it here when they answer."))
            else if (what === "answer")
                App.toast("success", qsTr("Sent to %1").arg(dialog.friend.name), dialog.chosen.length > 0 ? qsTr("They decide what to change.") : "")
            dialog.close()
        }
    }

    Column {
        width: parent ? parent.width : 0
        spacing: 14

        // ---- Sending
        Column {
            visible: dialog.view === "send"
            width: parent.width
            spacing: 14

            // What is out there already, with the way to end it.
            Repeater {
                model: dialog.seen
                Item {
                    id: seenRow
                    required property var modelData
                    width: parent.width
                    height: Math.max(34, seenWords.height)

                    Label {
                        id: seenWords
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - seenBack.width - 12
                        text: qsTr("%1 sees how it ran here, from %2").arg(seenRow.modelData.name).arg(Social.ago(seenRow.modelData.at))
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                    }
                    Button {
                        id: seenBack
                        objectName: "helpBack-" + seenRow.modelData.id
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        variant: "ghost"
                        text: qsTr("Take it back")
                        onClicked: {
                            dialog.staying = true
                            HelpDesk.close(seenRow.modelData.id)
                        }
                    }
                }
            }
            Label {
                visible: dialog.instanceId.length === 0
                width: parent.width
                text: qsTr("This pack is not on this PC, so there is nothing to show.")
                color: Theme.textMuted
                wrapMode: Text.WordWrap
            }
            Label {
                visible: dialog.friends.length === 0 && dialog.letterId.length === 0
                width: parent.width
                text: qsTr("Help goes to a friend with a Portal account, and you have none yet. Add one on the Friends page.")
                color: Theme.textMuted
                wrapMode: Text.WordWrap
            }
            Flow {
                visible: dialog.letterId.length === 0 && dialog.friends.length > 0
                width: parent.width
                spacing: 8

                Repeater {
                    model: dialog.friends.slice(0, 12)
                    Rectangle {
                        id: choice
                        objectName: "helpFriend-" + modelData.id
                        required property var modelData
                        readonly property bool on: modelData.id === dialog.who
                        width: Math.min(face.width + nameLabel.implicitWidth + 30, 220)
                        height: 40
                        radius: Theme.radius
                        color: on ? Theme.accentWash : hover.hovered ? Theme.hover : Theme.raised
                        border.width: on ? 1 : 0
                        border.color: Theme.accent
                        activeFocusOnTab: true
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.name
                        Accessible.checked: on
                        Accessible.onPressAction: dialog.who = modelData.id
                        Keys.onSpacePressed: dialog.who = modelData.id
                        Keys.onReturnPressed: dialog.who = modelData.id

                        FriendAvatar {
                            id: face
                            x: 8
                            anchors.verticalCenter: parent.verticalCenter
                            size: 26
                            name: choice.modelData.name
                            minecraftUuid: choice.modelData.uuid
                            bust: choice.modelData.uuid.length > 0
                        }
                        Label {
                            id: nameLabel
                            anchors.left: face.right
                            anchors.leftMargin: 9
                            anchors.right: parent.right
                            anchors.rightMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: choice.modelData.owner ? qsTr("%1, made the pack").arg(choice.modelData.name) : choice.modelData.name
                            role: "strong"
                        }
                        HoverHandler {
                            id: hover
                            cursorShape: Qt.PointingHandCursor
                        }
                        TapHandler { onTapped: dialog.who = choice.modelData.id }
                        FocusRing { visible: choice.activeFocus }
                    }
                }
            }
            Row {
                visible: dialog.ready === null && dialog.instanceId.length > 0
                spacing: 8
                Spinner {
                    size: 16
                    running: parent.visible
                }
                Label {
                    text: qsTr("Looking at how it runs here")
                    color: Theme.textMuted
                }
            }
            Label {
                visible: dialog.ready !== null && dialog.ready.failed.length > 0
                width: parent.width
                text: dialog.ready ? dialog.ready.failed : ""
                color: Theme.danger
                wrapMode: Text.WordWrap
            }
            Column {
                width: parent.width
                spacing: 10
                Repeater {
                    model: dialog.ready ? dialog.ready.lines : []
                    CheckBox {
                        required property var modelData
                        objectName: "helpLine-" + modelData.group
                        width: parent.width
                        text: modelData.text
                        checked: dialog.leftOut.indexOf(modelData.group) < 0
                        onToggled: {
                            const group = modelData.group
                            dialog.leftOut = checked ? dialog.leftOut.filter(g => g !== group) : dialog.leftOut.concat([group])
                            checked = Qt.binding(() => dialog.leftOut.indexOf(group) < 0)
                        }
                    }
                }
            }
            Label {
                visible: dialog.leftOut.length > 0
                width: parent.width
                text: qsTr("They see which parts you left out, not what was in them.")
                role: "small"
                color: Theme.textDim
                wrapMode: Text.WordWrap
            }
        }

        // ---- What a friend sent
        Column {
            visible: dialog.view === "read"
            width: parent.width
            spacing: 14

            Label {
                visible: dialog.letter.ask === true
                width: parent.width
                text: qsTr("%1 hasn't answered yet.").arg(dialog.friend.name)
                color: Theme.textMuted
                wrapMode: Text.WordWrap
            }
            Repeater {
                model: dialog.view === "read" ? (dialog.letter.causes || []) : []
                Rectangle {
                    id: cause
                    required property var modelData
                    required property int index
                    width: parent.width
                    height: causeColumn.height + 26
                    radius: Theme.radiusLg
                    color: Theme.window
                    border.width: 1
                    border.color: Theme.line

                    Column {
                        id: causeColumn
                        x: 14
                        y: 13
                        width: parent.width - 28
                        spacing: 6

                        Label {
                            text: cause.modelData.likely ? qsTr("Likely") : qsTr("Maybe")
                            role: "small"
                            color: cause.modelData.likely ? Theme.accent : Theme.textDim
                        }
                        Label {
                            width: parent.width
                            text: cause.modelData.title
                            role: "strong"
                            wrapMode: Text.WordWrap
                        }
                        Label {
                            width: parent.width
                            text: cause.modelData.why
                            color: Theme.textMuted
                            wrapMode: Text.WordWrap
                        }
                        Repeater {
                            model: cause.modelData.fixes
                            CheckBox {
                                required property var modelData
                                required property int index
                                readonly property string key: cause.index + "/" + index
                                width: parent.width
                                text: modelData.text
                                checked: dialog.skipped.indexOf(key) < 0
                                onToggled: {
                                    dialog.skipped = checked ? dialog.skipped.filter(k => k !== key) : dialog.skipped.concat([key])
                                    checked = Qt.binding(() => dialog.skipped.indexOf(key) < 0)
                                }
                            }
                        }
                    }
                }
            }
            Label {
                visible: dialog.letter.ask === false && dialog.letter.compare !== true && dialog.letter.causes.length === 0
                width: parent.width
                text: qsTr("Portal sees nothing that explains it. What they sent is below, for the two of you to talk about.")
                color: Theme.textMuted
                wrapMode: Text.WordWrap
            }
            // Those for whom the same pack runs, asked one by one and shown only what they agree to.
            Column {
                visible: dialog.letter.ask === false && ((dialog.letter.others || []).length > 0 || dialog.comparable.length > 0)
                width: parent.width
                spacing: 6

                Label {
                    text: qsTr("How it runs for others")
                    role: "title"
                }
                Repeater {
                    model: dialog.view === "read" ? (dialog.letter.others || []) : []
                    Column {
                        id: other
                        required property var modelData
                        readonly property bool open: dialog.reading === modelData.id
                        width: parent.width
                        spacing: 4

                        Item {
                            width: parent.width
                            height: 38

                            FriendAvatar {
                                id: otherFace
                                anchors.verticalCenter: parent.verticalCenter
                                size: 26
                                name: other.modelData.name
                                minecraftUuid: other.modelData.uuid
                                bust: other.modelData.uuid.length > 0
                            }
                            Label {
                                id: otherName
                                anchors.left: otherFace.right
                                anchors.leftMargin: 10
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.min(implicitWidth, 160)
                                text: other.modelData.name
                                role: "strong"
                            }
                            Label {
                                anchors.left: otherName.right
                                anchors.leftMargin: 10
                                anchors.right: otherMore.visible ? otherMore.left : parent.right
                                anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                text: other.modelData.waiting ? qsTr("asked, no answer yet") : other.modelData.how === "well" ? qsTr("runs well") : other.modelData.how === "trouble" ? qsTr("has trouble too") : ""
                                color: other.modelData.waiting ? Theme.textDim : other.modelData.how === "well" ? Theme.positive : Theme.warning
                            }
                            Button {
                                id: otherMore
                                visible: !other.modelData.waiting
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                size: "sm"
                                variant: "ghost"
                                text: other.open ? qsTr("Hide") : qsTr("Show")
                                onClicked: dialog.reading = other.open ? "" : other.modelData.id
                            }
                        }
                        Repeater {
                            model: other.open ? other.modelData.lines : []
                            Label {
                                required property string modelData
                                x: 36
                                width: other.width - 36
                                text: modelData
                                role: "small"
                                color: Theme.textMuted
                                wrapMode: Text.WordWrap
                                elide: Text.ElideNone
                            }
                        }
                    }
                }
                Label {
                    visible: !dialog.choosing && (dialog.letter.others || []).length === 0
                    width: parent.width
                    text: qsTr("Ask friends who play the same pack. The more it runs well for, the clearer the difference.")
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                }
                Column {
                    visible: dialog.choosing
                    width: parent.width
                    Repeater {
                        model: dialog.choosing ? dialog.comparable.slice(0, 12) : []
                        CheckBox {
                            required property var modelData
                            objectName: "helpCompare-" + modelData.id
                            width: parent.width
                            text: modelData.name
                            checked: dialog.asking.indexOf(modelData.id) >= 0
                            onToggled: {
                                const id = modelData.id
                                dialog.asking = checked ? dialog.asking.concat([id]) : dialog.asking.filter(a => a !== id)
                                checked = Qt.binding(() => dialog.asking.indexOf(id) >= 0)
                            }
                        }
                    }
                }
                Button {
                    objectName: "helpCompare"
                    visible: dialog.comparable.length > 0
                    size: "sm"
                    busy: dialog.choosing && dialog.working
                    enabled: !dialog.choosing || dialog.asking.length > 0
                    text: !dialog.choosing ? qsTr("Ask others") : dialog.asking.length > 0 ? qsTr("Ask %Ln friends", "", dialog.asking.length) : qsTr("Choose who to ask")
                    onClicked: {
                        if (!dialog.choosing) {
                            dialog.choosing = true
                            return
                        }
                        dialog.working = true
                        HelpDesk.compare(dialog.letterId, dialog.asking)
                    }
                }
            }
            Column {
                visible: dialog.letter.ask === false
                width: parent.width
                spacing: 6

                Label {
                    text: qsTr("How it runs for %1").arg(dialog.friend.name)
                    role: "title"
                }
                Repeater {
                    model: dialog.view === "read" ? (dialog.letter.lines || []) : []
                    Label {
                        required property var modelData
                        width: parent.width
                        text: modelData.text
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                }
                Label {
                    visible: dialog.letter.partly === true
                    width: parent.width
                    text: qsTr("%1 left some of it out.").arg(dialog.friend.name)
                    role: "small"
                    color: Theme.textDim
                }
            }
        }

        // ---- What a friend proposes
        Column {
            visible: dialog.view === "cure" || dialog.view === "changes"
            width: parent.width
            spacing: 4

            Label {
                visible: dialog.view === "cure" && dialog.letter.answered === 0
                width: parent.width
                text: qsTr("%1 has not answered yet. You hear about it here when they do.").arg(dialog.friend.name)
                color: Theme.textMuted
                wrapMode: Text.WordWrap
            }
            Label {
                visible: dialog.view === "cure" && dialog.letter.answered > 0 && dialog.letter.fixes.length === 0
                width: parent.width
                text: qsTr("%1 found nothing Portal could change for you. Ask them what they think.").arg(dialog.friend.name)
                color: Theme.textMuted
                wrapMode: Text.WordWrap
            }
            Repeater {
                model: dialog.view === "cure" ? (dialog.letter.fixes || []) : dialog.view === "changes" ? dialog.changes : []
                Item {
                    id: fix
                    required property var modelData
                    width: parent.width
                    height: Math.max(46, fixWords.height + 16)

                    Column {
                        id: fixWords
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - fixButton.width - 14
                        spacing: 2

                        Label {
                            width: parent.width
                            text: fix.modelData.text
                            role: "strong"
                            wrapMode: Text.WordWrap
                        }
                        Label {
                            visible: text.length > 0
                            width: parent.width
                            text: fix.modelData.problem.length > 0 ? fix.modelData.problem : dialog.view === "changes" ? qsTr("%1's idea, %2").arg(fix.modelData.by).arg(Social.ago(fix.modelData.at)) : fix.modelData.state === "done" ? qsTr("Done. Play to see whether that was it.") : ""
                            role: "small"
                            color: fix.modelData.state === "already" ? Theme.textMuted : fix.modelData.problem.length > 0 ? Theme.warning : dialog.view === "changes" ? Theme.textMuted : Theme.positive
                            wrapMode: Text.WordWrap
                        }
                    }
                    Button {
                        id: fixButton
                        objectName: "helpFix-" + (dialog.view === "changes" ? fix.modelData.key : fix.modelData.index)
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        visible: fix.modelData.state !== "already" && (fix.modelData.state !== "done" || fix.modelData.back === true)
                        variant: fix.modelData.state === "done" ? "ghost" : "secondary"
                        busy: fix.modelData.state === "working"
                        text: fix.modelData.state === "done" ? qsTr("Undo") : fix.modelData.state === "failed" ? qsTr("Try again") : qsTr("Do it")
                        onClicked: fix.modelData.state === "done" ? HelpDesk.undo(dialog.instanceId, fix.modelData.key) : HelpDesk.apply(dialog.letterId, fix.modelData.index)
                    }
                }
            }
        }
    }

    foot: Label {
        visible: dialog.problem.length > 0
        width: parent ? parent.width : 0
        text: dialog.problem
        color: Theme.danger
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }

    actions: [
        Button {
            visible: dialog.letter.id !== undefined
            variant: "ghost"
            text: dialog.view === "send" ? qsTr("No, thanks") : dialog.view === "cure" && dialog.letter.answered > 0 ? qsTr("We are done") : dialog.view === "cure" ? qsTr("Take it back") : qsTr("Put it away")
            tip: dialog.view === "send" ? "" : qsTr("It disappears for both of you")
            onClicked: HelpDesk.close(dialog.letterId)
        },
        Button {
            objectName: "helpKeep"
            visible: dialog.view === "changes"
            variant: "ghost"
            text: dialog.changes.length === 1 ? qsTr("Keep it") : qsTr("Keep them all")
            tip: qsTr("They stay, and can't be undone here any more")
            onClicked: {
                HelpDesk.keep(dialog.instanceId)
                dialog.close()
            }
        },
        Button {
            text: qsTr("Close")
            onClicked: dialog.close()
        },
        Button {
            objectName: "helpSend"
            visible: dialog.view === "send" && dialog.instanceId.length > 0
            variant: "primary"
            busy: dialog.working
            enabled: dialog.ready !== null && dialog.ready.failed.length === 0 && dialog.friend.id.length > 0 && dialog.leftOut.length < dialog.ready.lines.length
            text: dialog.friend.id.length > 0 ? qsTr("Send to %1").arg(dialog.friend.name) : qsTr("Choose a friend")
            onClicked: {
                dialog.working = true
                HelpDesk.send(dialog.instanceId, dialog.friend.id, dialog.leftOut, dialog.letterId)
            }
        },
        Button {
            objectName: "helpAnswer"
            visible: dialog.view === "read" && dialog.letter.ask === false && dialog.letter.compare !== true
            variant: "primary"
            busy: dialog.working && !dialog.choosing
            text: dialog.chosen.length > 0 ? qsTr("Propose %Ln changes", "", dialog.chosen.length) : qsTr("Say you found nothing")
            onClicked: {
                dialog.working = true
                HelpDesk.answer(dialog.letterId, dialog.chosen.map(f => ({ do: f.do, to: f.to })))
            }
        }
    ]
}
