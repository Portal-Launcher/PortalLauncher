import QtQuick
import Portal
import Portal.Backend
import "../../Format.js" as Format
import "ReviewWords.js" as Words

// One player's review: who, what they thought, how long they had played and on which version, their words, and the
// maker's answer. With `project` set it stands on a profile instead, and names the project rather than the person.
Item {
    id: card

    required property var review
    property string type: review.kind || "mod"
    // The project's versions as its page knows them, newest first, to say how old the reviewed one is.
    property var versions: []
    // The reader makes this project and may answer.
    property bool maker: false
    property bool ownProject: false

    signal reportRequested(string what)
    signal answerRequested()

    readonly property var said: Words.answer(review.answer)
    readonly property int behind: {
        const at = versions.findIndex(v => v.number === review.version)
        return at > 0 ? at : 0
    }
    readonly property bool own: review.by !== undefined && review.by.relation === "self"
    readonly property bool mayReportReply: review.reply !== undefined && review.reply.staff !== true
    readonly property bool byStaff: review.by !== undefined && (review.by.badges || []).some(b => (b.id || b) === "staff")
    readonly property var tags: (review.tags || []).map(t => Words.tag(t)).filter(t => t !== "")
    readonly property bool friends: review.by !== undefined && review.by.relation === "friend"
    property bool unfolded: false
    readonly property string facts: {
        const out = [Words.time(review.minutes, type)]
        if (review.version)
            out.push(qsTr("version %1").arg(review.version) + (behind > 0 ? " (" + Format.count(behind, qsTr("1 version ago"), qsTr("%1 versions ago")) + ")" : ""))
        out.push(Format.agoInside(review.changed || review.at))
        return out.join(", ")
    }

    implicitHeight: column.height + 32

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: Theme.surface
        border.width: 1
        border.color: Theme.line
    }

    Column {
        id: column
        x: 18
        y: 16
        width: parent.width - 36
        spacing: 12

        Item {
            width: parent.width
            height: 40

            ReviewPerson {
                width: parent.width - (more.visible ? more.width + 8 : 0) - verdict.width - 16
                height: parent.height
                by: card.review.by || ({})
                about: card.facts
            }
            Row {
                id: verdict
                anchors.right: more.visible ? more.left : parent.right
                anchors.rightMargin: more.visible ? 8 : 0
                anchors.verticalCenter: parent.verticalCenter
                spacing: 7

                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: card.said.icon
                    size: 16
                    color: card.review.answer > 1 ? Theme.accentText : Theme.textMuted
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: card.said.label
                    role: "strong"
                    color: card.review.answer === 1 ? Theme.textMuted : Theme.text
                }
            }
            IconButton {
                id: more
                visible: !card.own && (card.review.words || "") !== "" && (!card.byStaff || card.mayReportReply)
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                extent: 30
                iconName: "ellipsis"
                iconSize: 16
                tip: qsTr("More")
                onClicked: menu.popup(more, 0, more.height + 4)
            }
        }

        Column {
            visible: (card.review.words || "") !== ""
            width: parent.width
            spacing: 6

            Label {
                id: body
                width: Math.min(parent.width, 720)
                text: card.review.words || ""
                color: Theme.text
                wrapMode: Text.Wrap
                elide: card.unfolded ? Text.ElideNone : Text.ElideRight
                maximumLineCount: card.unfolded ? 1000 : 6
                lineHeight: 1.4
            }
            Button {
                visible: body.truncated || card.unfolded
                x: -10
                variant: "ghost"
                size: "sm"
                text: card.unfolded ? qsTr("Show less") : qsTr("Read more")
                onClicked: card.unfolded = !card.unfolded
            }
        }
        Label {
            visible: card.tags.length > 0
            width: parent.width
            text: card.tags.join("   ")
            role: "small"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
        }

        // The maker's answer
        Item {
            visible: card.review.reply !== undefined
            width: parent.width
            height: visible ? answer.height : 0

            Rectangle {
                width: 2
                height: parent.height
                radius: 1
                color: Theme.accentLine
            }
            Column {
                id: answer
                x: 16
                width: Math.min(parent.width - x, 720)
                spacing: 4

                Label {
                    width: parent.width
                    text: card.review.reply ? qsTr("The author replied %1").arg(Format.agoInside(card.review.reply.at)) : ""
                    role: "small"
                    color: Theme.textMuted
                }
                Label {
                    width: parent.width
                    text: card.review.reply ? card.review.reply.words : ""
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                    lineHeight: 1.4
                }
                Label {
                    visible: card.review.reply !== undefined && card.review.reply.hidden === true
                    width: parent.width
                    text: qsTr("Your reply is hidden while Portal staff check a report about it.")
                    role: "small"
                    color: Theme.warning
                    wrapMode: Text.WordWrap
                }
            }
        }

        Row {
            visible: (card.review.words || "") !== "" && !card.own || card.maker
            spacing: 8

            Button {
                objectName: "reviewLike"
                visible: !card.own && (card.review.words || "") !== ""
                size: "sm"
                variant: card.review.marked ? "secondary" : "ghost"
                iconName: "thumbs-up"
                iconInk: card.review.marked ? Theme.accentText : ink
                text: qsTr("Like") + (card.review.helpful > 0 ? "  " + card.review.helpful.toLocaleString(Qt.locale(), "f", 0) : "")
                tip: card.review.marked ? qsTr("You like this review. Press to undo") : qsTr("Like this review")
                Accessible.name: qsTr("Like this review")
                Accessible.description: qsTr("%Ln likes", "", card.review.helpful || 0)
                Accessible.checkable: true
                Accessible.checked: card.review.marked === true
                onClicked: Reviews.vote(card.review, card.review.marked === true ? 0 : 1)
            }
            Button {
                objectName: "reviewDislike"
                visible: !card.own && (card.review.words || "") !== ""
                size: "sm"
                variant: card.review.disliked ? "secondary" : "ghost"
                iconName: "thumbs-down"
                iconInk: card.review.disliked ? Theme.accentText : ink
                text: qsTr("Dislike") + (card.review.nays > 0 ? "  " + card.review.nays.toLocaleString(Qt.locale(), "f", 0) : "")
                tip: card.review.disliked ? qsTr("You dislike this review. Press to undo") : qsTr("Dislike this review")
                Accessible.name: qsTr("Dislike this review")
                Accessible.description: qsTr("%Ln dislikes", "", card.review.nays || 0)
                Accessible.checkable: true
                Accessible.checked: card.review.disliked === true
                onClicked: Reviews.vote(card.review, card.review.disliked === true ? 0 : -1)
            }
            Button {
                visible: card.maker && card.review.by !== undefined && !card.own
                size: "sm"
                variant: "ghost"
                iconName: "reply"
                text: card.review.reply ? qsTr("Edit your reply") : qsTr("Reply as the author")
                onClicked: card.answerRequested()
            }
        }
    }

    LazyMenu {
        id: menu
        prebuild: false
        menu: Menu {
            MenuItem {
                // Nobody reports Portal's own staff.
                visible: !card.byStaff
                height: visible ? implicitHeight : 0
                text: qsTr("Report this review")
                iconName: "flag"
                onTriggered: card.reportRequested("words")
            }
            MenuItem {
                text: qsTr("Report the author's reply")
                iconName: "flag"
                visible: card.mayReportReply
                height: visible ? implicitHeight : 0
                onTriggered: card.reportRequested("reply")
            }
        }
    }
}
