import QtQuick
import Portal
import Portal.Backend
import "../friends"
import "../Format.js" as Format
import "PeopleLinks.js" as PeopleLinks

// The comments on a profile, by friends and by whose page it is, the newest first. An answer stands under its comment,
// the oldest first. Whose page it is deletes any of them; whoever wrote one deletes their own.
ProfileSection {
    id: book

    required property var page
    readonly property var said: page.facts.guests === true || page.own ? (People.revision >= 0 ? People.guests(page.personId) : ({})) : ({})
    readonly property var lines: said.lines || []
    // The comments, each with its answers.
    readonly property var threads: {
        const under = {}
        for (const line of lines)
            if (line.to > 0)
                (under[line.to] = under[line.to] || []).unshift(line)
        return lines.filter(line => !(line.to > 0)).map(line => ({ line: line, answers: under[line.id] || [] }))
    }
    // Looked at as somebody else, it is only looked at.
    readonly property bool mayWrite: said.mayWrite === true && page.seenAs === "self"
    readonly property bool open: said.open === true
    readonly property int most: 200
    readonly property int fewAnswers: 3
    // What is on its way: "" for nothing, "own" for a comment, "answer" for an answer.
    property string sending: ""
    property string problem: ""
    property string answerProblem: ""
    property int shown: 6
    // The comments whose answers are all shown, and the one that is being answered: { under, to, name }.
    property var unfolded: ({})
    property var answering: null
    property string answerText: ""

    // A comment begun for one person is never left standing on the page of the next; it waits on theirs.
    property var drafts: ({})
    property string whose: ""
    function turnTo() {
        if (whose === page.personId)
            return
        if (whose.length > 0)
            drafts[whose] = field.text
        whose = page.personId
        sending = ""
        problem = ""
        shown = 6
        unfolded = ({})
        answering = null
        field.text = drafts[whose] || ""
    }
    Component.onCompleted: turnTo()
    Connections {
        target: book.page
        function onPersonIdChanged() { book.turnTo() }
    }

    visible: said.state === "ready" && open && (lines.length > 0 || mayWrite || page.own)
    title: qsTr("Comments")

    // Seen is seen when it was on the screen, not when the page was opened.
    readonly property bool fresh: page.own && page.seenAs === "self" && (page.mine.newLines || 0) > 0 && visible && inSight
    property bool inSight: false
    onFreshChanged: if (fresh) Qt.callLater(People.readGuests)
    // The same for an answer to what you wrote on somebody else's.
    readonly property bool answered: !page.own && visible && inSight && ((People.mine || {}).newAnswers || []).some(one => one.page.id === page.personId)
    onAnsweredChanged: if (answered) Qt.callLater(People.readAnswers, page.personId)

    // Whoever came to answer can type at once.
    function write() {
        if (mayWrite)
            field.forceActiveFocus(Qt.OtherFocusReason)
    }
    function answer(under, line) {
        answerProblem = ""
        answerText = ""
        answering = { under: under, to: line.id, name: line.by.id === People.myId ? "" : line.by.name }
    }
    function ask(line, from) {
        lineMenu.build().line = line
        lineMenu.popup(from, 0, from.height + 4)
    }
    function send(words, to) {
        sending = to > 0 ? "answer" : "own"
        problem = ""
        answerProblem = ""
        People.writeGuest(page.personId, words, to)
    }

    Connections {
        target: People
        function onGuestWritten(id) {
            if (id !== book.whose) {
                delete book.drafts[id]
                return
            }
            if (book.sending === "answer") {
                book.unfolded = Object.assign({}, book.unfolded, { [book.answering ? book.answering.under : 0]: true })
                book.answering = null
            } else {
                delete book.drafts[id]
                field.clear()
            }
            book.sending = ""
        }
        function onGuestRefused(id, message) {
            if (id !== book.whose)
                return
            if (book.sending === "answer")
                book.answerProblem = message
            else
                book.problem = message
            book.sending = ""
        }
    }

    // What is under a field that is written in: who reads it or what went wrong, and the button that posts it.
    component Foot: Item {
        id: foot
        // The comments it is in (ProfileGuests): a part like this one reaches nothing outside itself.
        required property var guests
        property string text
        property alias send: send
        property string problem
        property bool busy: false
        property bool cancels: false
        readonly property int letters: PeopleLinks.letters(text.trim()).length
        readonly property bool ready: letters > 0 && letters <= foot.guests.most && foot.guests.sending === ""
        signal posted()
        signal cancelled()

        // An answer has two buttons and stands further in: what is said has a line of its own there, and only when
        // something is wrong.
        readonly property bool wrong: problem.length > 0 || letters > guests.most
        width: parent ? parent.width : 0
        height: !visible ? 0 : cancels ? 34 + (says.visible ? says.height + 6 : 0) : Math.max(34, says.height)

        Label {
            id: says
            visible: !foot.cancels || foot.wrong
            anchors.top: foot.cancels ? parent.top : undefined
            anchors.verticalCenter: foot.cancels ? undefined : parent.verticalCenter
            width: parent.width - (foot.cancels ? 0 : send.width + 12)
            wrapMode: Text.WordWrap
            text: foot.problem.length > 0 ? foot.problem
                : foot.letters > foot.guests.most ? qsTr("Too long by %1").arg(foot.letters - foot.guests.most)
                : foot.guests.page.own ? qsTr("You and your friends can see it.")
                : qsTr("%1 and their friends can see it.").arg(foot.guests.page.name)
            role: "small"
            color: foot.wrong ? Theme.warning : Theme.textDim
        }
        Button {
            id: cancel
            visible: foot.cancels
            anchors.right: send.left
            anchors.rightMargin: 8
            anchors.bottom: parent.bottom
            size: "sm"
            variant: "ghost"
            text: qsTr("Cancel")
            onClicked: foot.cancelled()
        }
        Button {
            id: send
            anchors.right: parent.right
            anchors.bottom: foot.cancels ? parent.bottom : undefined
            anchors.verticalCenter: foot.cancels ? undefined : parent.verticalCenter
            size: "sm"
            variant: "primary"
            busy: foot.busy
            enabled: foot.ready
            text: qsTr("Post")
            onClicked: foot.posted()
        }
    }

    // One comment or one answer.
    component Said: Item {
        id: line
        required property var guests
        required property var said
        property string mark
        signal replied()
        signal moreAsked(var from)
        width: parent ? parent.width : 0
        height: words.y + words.height + (back.visible ? back.height + 2 : 0)

        HoverHandler { id: over }
        PersonCard {
            width: Math.min(implicitWidth, parent.width - 48)
            uuid: line.said.by.id
            name: line.said.by.name
            badges: line.said.by.badges || []
            line: Format.agoInside(line.said.at)
        }
        Label {
            id: words
            x: 50
            y: 46
            width: parent.width - x
            text: line.said.words
            textFormat: Text.PlainText
            font.pixelSize: 15
            wrapMode: Text.Wrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
        Button {
            id: back
            objectName: "guestBack-" + line.mark
            visible: line.guests.mayWrite
            x: words.x - 10
            y: words.y + words.height + 2
            size: "sm"
            variant: "ghost"
            text: qsTr("Reply")
            Accessible.name: line.said.by.id === People.myId ? text : qsTr("Reply to %1").arg(line.said.by.name)
            onClicked: line.replied()
        }
        IconButton {
            id: more
            objectName: "guestMore-" + line.mark
            anchors.right: parent.right
            y: 5
            extent: 30
            visible: line.guests.page.seenAs === "self"
            iconName: "ellipsis"
            opacity: over.hovered || activeFocus ? 1 : 0.45
            tip: qsTr("More")
            onClicked: line.moreAsked(more)
        }
    }

    Column {
        width: Math.min(parent.width, 820)
        spacing: 0

        Item {
            visible: book.mayWrite
            width: parent.width
            height: visible ? writing.height + 14 : 0

            Row {
                id: writing
                width: parent.width
                spacing: 12

                PersonFace {
                    id: ownFace
                    size: 38
                    uuid: People.myId
                    name: People.myName
                }
                Column {
                    width: parent.width - ownFace.width - 12
                    spacing: 8

                    ShareTextArea {
                        id: field
                        objectName: "guestField"
                        width: parent.width
                        implicitHeight: Math.max(44, contentHeight + topPadding + bottomPadding)
                        placeholderText: qsTr("Write a comment")
                        Accessible.name: placeholderText
                        onTextChanged: if (length > book.most * 2) remove(book.most * 2, length)
                    }
                    Foot {
                        guests: book
                        visible: field.length > 0 || book.problem.length > 0
                        text: field.text
                        problem: book.problem
                        busy: book.sending === "own"
                        send.objectName: "guestSend"
                        onPosted: book.send(field.text.trim(), 0)
                    }
                }
            }
        }

        Label {
            visible: book.lines.length === 0 && book.page.own && book.page.seenAs === "self"
            width: parent.width
            text: book.mayWrite ? qsTr("No comments yet. You and your friends can write one here.") : qsTr("No comments yet. Your friends can write one here.")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
        }
        Repeater {
            model: book.threads.slice(0, book.shown)

            Item {
                id: thread
                required property var modelData
                required property int index
                readonly property int under: modelData.line.id
                readonly property bool whole: book.unfolded[under] === true || modelData.answers.length <= book.fewAnswers
                readonly property bool answering: book.answering !== null && book.answering.under === under
                objectName: "guestLine-" + index
                width: parent.width
                height: parts.height + (book.mayWrite ? 20 : 26)

                Rectangle {
                    visible: thread.index > 0 || book.mayWrite
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
                Column {
                    id: parts
                    y: 13
                    width: parent.width

                    Said {
                        guests: book
                        said: thread.modelData.line
                        mark: String(thread.index)
                        onReplied: book.answer(thread.under, said)
                        onMoreAsked: from => book.ask(said, from)
                    }
                    // The answers hang from the comment by a line of their own.
                    Item {
                        visible: thread.modelData.answers.length > 0 || thread.answering
                        width: parent.width
                        height: visible ? answers.height + 14 : 0

                        Rectangle {
                            x: 18
                            y: 14
                            width: 2
                            height: answers.height
                            color: Theme.line
                        }
                        Column {
                            id: answers
                            x: 50
                            y: 14
                            width: parent.width - x
                            spacing: 14

                            Button {
                                objectName: "guestAnswers-" + thread.index
                                visible: !thread.whole
                                x: -10
                                size: "sm"
                                variant: "ghost"
                                text: qsTr("Show all %Ln replies", "", thread.modelData.answers.length)
                                onClicked: book.unfolded = Object.assign({}, book.unfolded, { [thread.under]: true })
                            }
                            Repeater {
                                model: thread.whole ? thread.modelData.answers : thread.modelData.answers.slice(-2)

                                Said {
                                    required property var modelData
                                    required property int index
                                    guests: book
                                    said: modelData
                                    mark: thread.index + "-" + index
                                    onReplied: book.answer(thread.under, said)
                                    onMoreAsked: from => book.ask(said, from)
                                }
                            }
                            Loader {
                                active: thread.answering
                                visible: active
                                width: parent.width
                                sourceComponent: Row {
                                    spacing: 12

                                    PersonFace {
                                        id: answerFace
                                        size: 30
                                        uuid: People.myId
                                        name: People.myName
                                    }
                                    Column {
                                        width: parent.width - answerFace.width - 12
                                        spacing: 8

                                        ShareTextArea {
                                            id: answerField
                                            objectName: "guestAnswerField"
                                            width: parent.width
                                            implicitHeight: Math.max(44, contentHeight + topPadding + bottomPadding)
                                            placeholderText: book.answering && book.answering.name.length > 0 ? qsTr("Reply to %1").arg(book.answering.name) : qsTr("Write a reply")
                                            Accessible.name: placeholderText
                                            // Kept outside: a new list of comments builds this anew.
                                            text: book.answerText
                                            onTextChanged: {
                                                if (length > book.most * 2)
                                                    remove(book.most * 2, length)
                                                book.answerText = text
                                            }
                                            Component.onCompleted: {
                                                cursorPosition = length
                                                forceActiveFocus(Qt.OtherFocusReason)
                                            }
                                        }
                                        Foot {
                                            guests: book
                                            text: answerField.text
                                            problem: book.answerProblem
                                            busy: book.sending === "answer"
                                            cancels: true
                                            send.objectName: "guestAnswerSend"
                                            onCancelled: book.answering = null
                                            onPosted: book.send(answerField.text.trim(), book.answering.to)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        Button {
            visible: book.threads.length > book.shown
            x: -10
            variant: "ghost"
            text: qsTr("Show more")
            onClicked: book.shown += 20
        }
    }

    LazyMenu {
        id: lineMenu
        menu: Menu {
            id: menu
            property var line: null
            readonly property bool mine: line !== null && line.by.id === People.myId
            MenuItem {
                objectName: "guestRemove"
                visible: menu.line !== null && menu.line.mayRemove === true
                height: visible ? implicitHeight : 0
                text: qsTr("Delete")
                iconName: "trash-2"
                onTriggered: People.removeGuest(book.page.personId, menu.line.id)
            }
            MenuItem {
                objectName: "guestReport"
                visible: !menu.mine && !(menu.line !== null && (menu.line.by.badges || []).some(b => (b.id || b) === "staff"))
                height: visible ? implicitHeight : 0
                text: qsTr("Report")
                iconName: "flag"
                onTriggered: {
                    reportAsk.line = menu.line
                    reportAsk.build().ask()
                }
            }
        }
    }
    LazyDialog {
        id: reportAsk
        property var line: null
        dialog: ReportDialog {
            title: qsTr("Report this comment?")
            subtitle: reportAsk.line ? "\"" + reportAsk.line.words + "\"" : ""
            onReported: why => People.reportGuest(book.page.personId, reportAsk.line.id, why)
        }
    }
}
