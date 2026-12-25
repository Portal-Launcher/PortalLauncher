import QtQuick
import Portal
import Portal.Backend
import "../friends"
import "../Format.js" as Format
import "PeopleLinks.js" as PeopleLinks

// The comments on a profile, by friends, the newest first. Whose page it is deletes any of them; whoever wrote one
// deletes their own.
ProfileSection {
    id: book

    required property var page
    readonly property var said: page.facts.guests === true || page.own ? (People.revision >= 0 ? People.guests(page.personId) : ({})) : ({})
    readonly property var lines: said.lines || []
    readonly property bool mayWrite: said.mayWrite === true && !page.own
    readonly property bool open: said.open === true
    readonly property int most: 200
    property bool sending: false
    property string problem: ""
    property int shown: 6

    // A comment begun for one person is never left standing on the page of the next; it waits on theirs.
    property var drafts: ({})
    property string whose: ""
    function turnTo() {
        if (whose === page.personId)
            return
        if (whose.length > 0)
            drafts[whose] = field.text
        whose = page.personId
        sending = false
        problem = ""
        shown = 6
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

    // Whoever came to answer can type at once.
    function write() {
        if (mayWrite)
            field.forceActiveFocus(Qt.OtherFocusReason)
    }

    Connections {
        target: People
        function onGuestWritten(id) {
            delete book.drafts[id]
            if (id !== book.whose)
                return
            book.sending = false
            book.problem = ""
            field.clear()
        }
        function onGuestRefused(id, message) {
            if (id !== book.whose)
                return
            book.sending = false
            book.problem = message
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
                    Item {
                        visible: field.length > 0 || book.problem.length > 0
                        width: parent.width
                        height: visible ? 34 : 0
                        readonly property int letters: PeopleLinks.letters(field.text.trim()).length

                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - send.width - 12
                            text: book.problem.length > 0 ? book.problem : parent.letters > book.most ? qsTr("Too long by %1").arg(parent.letters - book.most) : qsTr("%1 and their friends can see it.").arg(book.page.name)
                            role: "small"
                            color: book.problem.length > 0 || parent.letters > book.most ? Theme.warning : Theme.textDim
                        }
                        Button {
                            id: send
                            objectName: "guestSend"
                            anchors.right: parent.right
                            size: "sm"
                            variant: "primary"
                            busy: book.sending
                            enabled: parent.letters > 0 && parent.letters <= book.most && !book.sending
                            text: qsTr("Post")
                            onClicked: {
                                book.sending = true
                                book.problem = ""
                                People.writeGuest(book.page.personId, field.text.trim())
                            }
                        }
                    }
                }
            }
        }

        Label {
            visible: book.lines.length === 0 && book.page.own && book.page.seenAs === "self"
            width: parent.width
            text: qsTr("No comments yet. Your friends can write one here.")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
        }
        Repeater {
            model: book.lines.slice(0, book.shown)

            Item {
                id: line
                required property var modelData
                required property int index
                objectName: "guestLine-" + index
                width: parent.width
                height: words.height + 26

                HoverHandler { id: over }
                Rectangle {
                    visible: line.index > 0 || book.mayWrite
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
                PersonCard {
                    id: who
                    y: 13
                    width: Math.min(implicitWidth, parent.width - (back.visible ? back.width + 70 : 60))
                    uuid: line.modelData.by.id
                    name: line.modelData.by.name
                    badges: line.modelData.by.badges || []
                    line: Format.agoInside(line.modelData.at)
                }
                Column {
                    id: words
                    x: 50
                    y: 13
                    width: parent.width - x - 44
                    Item { width: 1; height: 46 }
                    Label {
                        width: parent.width
                        text: line.modelData.words
                        textFormat: Text.PlainText
                        font.pixelSize: 15
                        wrapMode: Text.Wrap
                        elide: Text.ElideNone
                        lineHeight: 1.3
                    }
                }
                // A comment is answered where its writer reads it: on their own profile.
                Button {
                    id: back
                    objectName: "guestBack-" + line.index
                    visible: book.page.own && book.page.seenAs === "self" && line.modelData.by.id !== People.myId
                    anchors.right: lineMore.left
                    anchors.rightMargin: 4
                    y: 17
                    size: "sm"
                    variant: "ghost"
                    text: qsTr("Reply")
                    tip: qsTr("Comment on their profile")
                    onClicked: App.go("person", { id: line.modelData.by.id, name: line.modelData.by.name, book: true })
                }
                IconButton {
                    id: lineMore
                    objectName: "guestMore-" + line.index
                    anchors.right: parent.right
                    y: 18
                    extent: 30
                    visible: book.page.seenAs === "self"
                    iconName: "ellipsis"
                    opacity: over.hovered || activeFocus ? 1 : 0.45
                    tip: qsTr("More")
                    onClicked: {
                        lineMenu.build().line = line.modelData
                        lineMenu.popup(lineMore, 0, lineMore.height + 4)
                    }
                }
            }
        }
        Button {
            visible: book.lines.length > book.shown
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
