import QtQuick
import Portal
import "PeopleWords.js" as PeopleWords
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
    // Both are worked out in syncAll, before the list is put in order by them.
    property var byId: ({})
    property var under: ({})            // the numbers of the answers under each comment, the oldest first
    // The comments by their number, the one with the newest line by somebody else first, so what is new is never behind
    // "Show more". While something is being written each keeps its place, and only a new comment goes on top. A list that
    // is made anew would take the cursor out of that, so it is changed line by line.
    property var order: []
    ListModel { id: threads }   // as many of them as are shown
    onShownChanged: sync(threads, order.slice(0, shown))
    function sync(model, ids) {
        for (let i = 0; i < ids.length; ++i) {
            let at = i
            while (at < model.count && model.get(at).key !== ids[i])
                ++at
            if (at === model.count)
                model.insert(i, { key: ids[i] })
            else if (at !== i)
                model.move(at, i, 1)
        }
        if (model.count > ids.length)
            model.remove(ids.length, model.count - ids.length)
    }
    function syncAll() {
        // The next person's comments are here before the page has turned to them: turnTo comes back to this.
        if (whose !== page.personId)
            return
        const all = {}
        const answers = {}
        const newest = {}
        for (const line of lines) {
            const top = line.to > 0 ? line.to : line.id
            all[line.id] = line
            if (line.to > 0)
                (answers[top] = answers[top] || []).unshift(line.id)
            if (!(line.to > 0) || line.by.id !== People.myId)
                newest[top] = Math.max(newest[top] || 0, line.id)
        }
        byId = all
        under = answers
        const place = {}
        if (answering !== null || field.text.length > 0)
            for (let i = 0; i < order.length; ++i)
                place[order[i]] = i + 1
        const ids = lines.filter(line => !(line.to > 0)).map(line => line.id)
        ids.sort((a, b) => place[a] && place[b] ? place[a] - place[b] : place[a] ? 1 : place[b] ? -1 : newest[b] - newest[a])
        order = ids
        // Neither what is being answered nor what came in meanwhile stays behind "Show more".
        let far = answering !== null ? ids.indexOf(answering.under) + 1 : 0
        if (knownTo > 0)
            ids.forEach((id, i) => { if (newest[id] > knownTo) far = Math.max(far, i + 1) })
        shown = Math.max(shown, far)
        sync(threads, ids.slice(0, shown))
        knownTo = Math.max(knownTo, ...lines.map(line => line.id))
        if (said.state !== "ready")
            return
        if (answering !== null && !byId[answering.under])
            answering = null
        if (sought > 0)
            find()
        Qt.callLater(() => book.settled = true)
    }
    // Once the first ones stand there, one that comes in eases into its place.
    property bool settled: false
    property int knownTo: 0             // the newest line that was here already
    onLinesChanged: syncAll()
    // The answer somebody came for: its comment is unfolded, and it lights up once.
    property int sought: 0
    property Item target: null
    signal brought(Item item)
    // Where something new stands is known once the window has drawn it.
    property Item toBring: null
    property int drawn: 0
    function bringSoon(item) {
        drawn = 0
        toBring = item
        Window.window.update()
    }
    Connections {
        target: book.toBring ? book.Window.window : null
        function onFrameSwapped() {
            if (++book.drawn < 2)
                return book.Window.window.update()
            const item = book.toBring
            book.toBring = null
            if (item)
                book.brought(item)
        }
    }
    property bool ownWords: false       // what was just posted here is only brought into view
    function seek(id, own) {
        ownWords = own === true
        sought = id
        find()
    }
    function find() {
        const line = byId[sought]
        if (!line)
            return
        const top = line.to > 0 ? line.to : line.id
        shown = Math.max(shown, order.indexOf(top) + 1)
        if (line.to > 0)
            unfold(top)
    }
    function unfold(id) {
        unfolded = Object.assign({}, unfolded, { [id]: true })
    }
    // Looked at as somebody else, it is only looked at.
    readonly property bool mayWrite: said.mayWrite === true && page.seenAs === "self"
    // A service from before replies would post an answer as a comment of its own.
    readonly property bool mayAnswer: mayWrite && said.replies === true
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
            drafts[whose] = { own: field.text, answering: answering, answer: answerText }
        whose = page.personId
        sending = ""
        problem = ""
        answerProblem = ""
        shown = 6
        unfolded = ({})
        sought = 0
        target = null
        settled = false
        knownTo = 0
        order = []
        threads.clear()
        const left = drafts[whose] || { own: "", answering: null, answer: "" }
        answerText = left.answer
        answering = left.answering
        field.text = left.own
        Qt.callLater(syncAll)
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
        if (mayAnswer && answering !== null) {
            wants = true
            wanted()
        } else if (mayWrite)
            field.forceActiveFocus(Qt.OtherFocusReason)
    }
    // Another line of the same conversation keeps what is written already.
    signal wanted()
    property bool wants: false
    function answer(under, line) {
        answerProblem = ""
        if (answering === null || answering.under !== under)
            answerText = ""
        wants = true
        answering = { under: under, to: line.id, name: line.by.id === People.myId ? "" : line.by.name }
        wanted()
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
                if (book.answering)
                    book.unfold(book.answering.under)
                book.answering = null
                book.answerText = ""
                Qt.callLater(() => book.seek(Math.max(0, ...book.lines.filter(line => line.by.id === People.myId).map(line => line.id)), true))
            } else {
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
        readonly property int number: said.id
        readonly property real face: said.to > 0 ? 30 : 38
        signal replied()
        signal moreAsked(var from)
        width: parent ? parent.width : 0
        property real room: 1           // how far the place for a line that just came in has opened
        height: (words.y + words.height + (back.visible ? back.height : 0)) * room

        function here() {
            if (guests.sought !== number || number === 0)
                return
            guests.sought = 0
            if (guests.ownWords)
                return guests.bringSoon(line)
            guests.target = line
            if (!Theme.reduceMotion)
                shine.start()
        }
        Component.onCompleted: {
            here()
            if (!guests.settled || Theme.reduceMotion)
                return
            come.start()
            if (number > guests.knownTo && said.by.id !== People.myId)
                opens.start()
        }
        NumberAnimation on room { id: opens; running: false; from: 0; to: 1; duration: 260; easing.type: Easing.OutCubic }
        NumberAnimation on opacity { id: come; running: false; from: 0; to: 1; duration: 260; easing.type: Easing.OutCubic }
        Component.onDestruction: if (guests.target === line) guests.target = null
        Connections {
            target: line.guests
            function onSoughtChanged() { line.here() }
        }
        Rectangle {
            id: light
            anchors { fill: parent; leftMargin: -8; topMargin: -6 }
            radius: Theme.radius
            color: Theme.accent
            opacity: 0
            SequentialAnimation on opacity {
                id: shine
                running: false
                PauseAnimation { duration: 350 }
                NumberAnimation { to: 0.16; duration: 260; easing.type: Easing.OutCubic }
                PauseAnimation { duration: 900 }
                NumberAnimation { to: 0; duration: 1200; easing.type: Easing.InOutQuad }
            }
        }
        HoverHandler { id: over }
        PersonCard {
            face: line.face
            width: Math.min(implicitWidth, parent.width - 48)
            uuid: line.said.by.id
            name: line.said.by.name
            badges: line.said.by.badges || []
            // Of what others wrote on somebody else's page only the day is told: midnight, in the time of Greenwich.
            line: line.said.at % 86400000 === 0 ? PeopleWords.dayAgo(line.said.at) : Format.agoInside(line.said.at)
        }
        Label {
            id: words
            x: line.face + 12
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
            visible: line.guests.mayAnswer
            x: words.x - 10
            y: words.y + words.height
            quiet: true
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
            model: threads

            Item {
                id: thread
                required property int key
                required property int index
                // While it goes, it is gone from the comments already.
                readonly property var line: book.byId[key] || ({ id: 0, words: "", at: 0, by: { id: "", name: "" } })
                readonly property var answers: book.under[key] || []
                readonly property bool whole: book.unfolded[key] === true || answers.length <= book.fewAnswers
                readonly property bool answering: book.answering !== null && book.answering.under === key && book.mayAnswer
                readonly property var seen: whole ? answers : answers.slice(-2)
                onSeenChanged: book.sync(replies, seen)
                Component.onCompleted: book.sync(replies, seen)
                ListModel { id: replies }
                objectName: "guestLine-" + index
                width: parent.width
                height: parts.height + (book.mayAnswer ? 20 : 26)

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
                        said: thread.line
                        mark: String(thread.index)
                        onReplied: book.answer(thread.key, said)
                        onMoreAsked: from => book.ask(said, from)
                    }
                    // The answers hang from the comment by a line of their own.
                    Item {
                        visible: thread.answers.length > 0 || thread.answering
                        width: parent.width
                        height: visible ? stack.height + 14 : 0

                        Rectangle {
                            x: 18
                            y: 14
                            width: 2
                            height: stack.height
                            color: Theme.line
                        }
                        Column {
                            id: stack
                            x: 50
                            y: 14
                            width: parent.width - x
                            spacing: 14

                            Button {
                                objectName: "guestAnswers-" + thread.index
                                visible: !thread.whole
                                x: -10
                                quiet: true
                                size: "sm"
                                variant: "ghost"
                                text: qsTr("Show all %Ln replies", "", thread.answers.length)
                                onClicked: book.unfold(thread.key)
                            }
                            Repeater {
                                model: replies

                                Said {
                                    required property int key
                                    required property int index
                                    guests: book
                                    said: book.byId[key] || ({ id: 0, to: 1, words: "", at: 0, by: { id: "", name: "" } })
                                    mark: thread.index + "-" + index
                                    onReplied: book.answer(thread.key, said)
                                    onMoreAsked: from => book.ask(said, from)
                                }
                            }
                            Loader {
                                active: thread.answering
                                visible: active
                                width: parent.width
                                sourceComponent: Row {
                                    id: writer
                                    spacing: 12

                                    function take() {
                                        if (!book.wants)
                                            return
                                        book.wants = false
                                        answerField.forceActiveFocus(Qt.OtherFocusReason)
                                        book.bringSoon(writer)
                                    }
                                    Component.onCompleted: take()
                                    Connections {
                                        target: book
                                        function onWanted() { writer.take() }
                                    }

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
                                            text: book.answerText
                                            onTextChanged: {
                                                if (length > book.most * 2)
                                                    remove(book.most * 2, length)
                                                book.answerText = text
                                            }
                                            Component.onCompleted: cursorPosition = length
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
            visible: book.order.length > book.shown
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
