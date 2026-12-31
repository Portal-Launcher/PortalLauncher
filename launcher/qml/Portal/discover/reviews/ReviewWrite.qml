import QtQuick
import Portal
import Portal.Backend
import "../../friends"
import "ReviewWords.js" as Words

// The player's own answer about a project: two to choose from, then as much more as they like. What was begun stays
// while the launcher runs, and nothing is sent before Save.
Item {
    id: write

    property var hit: null
    // The review they already have, or an empty one.
    property var mine: ({})
    readonly property string key: hit ? hit.id : ""

    readonly property bool has: mine.id !== undefined
    readonly property var played: hit && Reviews.revision >= 0 && Library.count >= 0 ? Reviews.played(hit) : ({ minutes: 0, left: 30, instances: 0 })
    readonly property bool allowed: has || played.left === 0
    readonly property bool open: allowed && (editing || !has && answer > 0)
    property bool editing: false

    property int answer: 0
    property var tags: []
    property string audience: "friends"
    property alias words: field.text
    readonly property int most: 1000

    readonly property var offered: Words.tagsFor(hit ? hit.type : "mod")

    function begin(from) {
        filling = true
        answer = from.answer > 1 ? 3 : from.answer || 0
        tags = (from.tags || []).slice(0, 3)
        audience = from.audience || "friends"
        field.text = from.words || ""
        filling = false
    }
    property bool filling: false
    // Its field reports a change while the form is still being made. That is nobody's writing, and kept as a draft it
    // would wipe out the wish to edit that led here.
    property bool made: false
    function keep() {
        if (made && !filling && key !== "")
            Reviews.setDraft(key, open ? { answer: answer, tags: tags, audience: audience, words: field.text, editing: editing } : ({}))
    }
    function restart() {
        const draft = key !== "" ? Reviews.draft(key) : ({})
        about = has ? mine.id : undefined
        editing = draft.editing === true && has
        begin(draft.answer ? draft : has ? mine : ({}))
    }
    onKeyChanged: restart()
    // Their review can come in after this was made. What they are writing stays, and a change begun elsewhere opens.
    onHasChanged: if (!open || has && asked()) restart()
    // "Edit your review" on their profile leads here, and this may have been made before that was pressed.
    onVisibleChanged: if (visible && !editing && has && asked()) restart()
    function asked() {
        return key !== "" && Reviews.draft(key).editing === true
    }
    // The review this form is about, also once it is gone.
    property var about: undefined
    onMineChanged: if (mine.id !== undefined) about = mine.id
    Component.onCompleted: {
        made = true
        restart()
    }

    function choose(value) {
        answer = value
        keep()
        if (!has)
            Qt.callLater(() => field.forceActiveFocus(Qt.OtherFocusReason))
    }
    function toggleTag(tag) {
        const at = tags.indexOf(tag)
        if (at >= 0)
            tags = tags.filter(t => t !== tag)
        else if (tags.length < 3)
            tags = tags.concat([tag])
        keep()
    }
    function change() {
        begin(mine)
        editing = true
        keep()
    }
    function stop() {
        editing = false
        answer = has ? mine.answer : 0
        Reviews.setDraft(key, {})
        if (!has)
            begin({})
    }

    Connections {
        target: Reviews
        function onWritten(review) {
            if (!write.hit)
                return
            write.editing = false
            write.begin(review)
        }
        function onEditAsked(key) {
            if (key === write.key)
                write.restart()
        }
        function onRemoved(review) {
            // Another project's: nothing changes here.
            if (review.id !== write.about)
                return
            write.about = undefined
            write.editing = false
            write.begin({})
            Reviews.setDraft(write.key, {})
        }
    }

    implicitHeight: frame.height

    Rectangle {
        id: frame
        width: parent.width
        height: inside.height + 36
        radius: Theme.radiusLg
        color: Theme.surface
        border.width: 1
        border.color: write.open ? Theme.lineStrong : Theme.line

        Column {
            id: inside
            x: 18
            y: 18
            width: parent.width - 36
            spacing: 14

            // Not played, or not long enough yet
            Row {
                visible: !write.allowed
                width: parent.width
                spacing: 12

                Icon {
                    id: clock
                    anchors.verticalCenter: parent.verticalCenter
                    name: "clock"
                    size: 18
                    color: Theme.textMuted
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - clock.width - 12
                    text: write.played.instances === 0 ? qsTr("Play it for half an hour and you can rate it.")
                        : write.played.left === 1 ? qsTr("Play 1 more minute to rate it.") : qsTr("Play %1 more minutes to rate it.").arg(write.played.left)
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                }
            }

            // What they said, when they have
            Item {
                visible: write.has && !write.editing
                width: parent.width
                height: visible ? Math.max(ownWords.height, 34) : 0

                Column {
                    id: ownWords
                    width: parent.width - ownButtons.width - 16
                    spacing: 6

                    Row {
                        spacing: 8
                        Icon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: write.has ? Words.answer(write.mine.answer).icon : ""
                            size: 17
                            color: Theme.accentText
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: write.has ? qsTr("You said: %1").arg(Words.answer(write.mine.answer).label) : ""
                            role: "title"
                        }
                    }
                    Label {
                        visible: text !== ""
                        width: Math.min(parent.width, 720)
                        text: write.mine.words || ""
                        wrapMode: Text.Wrap
                        elide: Text.ElideNone
                        lineHeight: 1.4
                    }
                    Label {
                        width: parent.width
                        text: {
                            if (!write.has)
                                return ""
                            const out = (write.mine.tags || []).map(t => Words.tag(t)).filter(t => t !== "")
                            const who = write.mine.audience === "everyone" ? qsTr("Everyone can read it") : write.mine.audience === "nobody" ? qsTr("Only you see it") : qsTr("Your friends can read it")
                            return out.concat([who]).join("   ")
                        }
                        role: "small"
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                    }
                    // How it does. Views are only counted where everybody can read it.
                    Row {
                        objectName: "reviewSeen"
                        visible: write.has && write.mine.audience !== "nobody"
                        topPadding: 4
                        spacing: 18

                        Repeater {
                            model: !write.has ? [] : [
                                { icon: "eye", count: write.mine.seen, says: qsTr("%Ln views", "", write.mine.seen || 0) },
                                { icon: "thumbs-up", count: write.mine.helpful || 0, says: qsTr("%Ln likes", "", write.mine.helpful || 0) },
                                { icon: "thumbs-down", count: write.mine.nays || 0, says: qsTr("%Ln dislikes", "", write.mine.nays || 0) }
                            ].filter(one => one.count !== undefined)

                            Row {
                                required property var modelData
                                spacing: 7

                                Icon {
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: modelData.icon
                                    size: 15
                                    color: Theme.textMuted
                                }
                                Label {
                                    text: modelData.says
                                    role: "small"
                                }
                            }
                        }
                    }
                    Label {
                        visible: write.mine.hidden === true
                        width: Math.min(parent.width, 720)
                        text: qsTr("Your review is hidden while Portal staff check a report about it. Your rating still counts.")
                        role: "small"
                        color: Theme.warning
                        wrapMode: Text.WordWrap
                    }
                    Label {
                        visible: write.mine.reply !== undefined
                        width: Math.min(parent.width, 720)
                        text: write.mine.reply ? qsTr("The author replied: %1").arg(write.mine.reply.words) : ""
                        wrapMode: Text.Wrap
                        elide: Text.ElideNone
                        color: Theme.textMuted
                        lineHeight: 1.4
                    }
                }
                Row {
                    id: ownButtons
                    anchors.right: parent.right
                    spacing: 8
                    Button {
                        size: "sm"
                        iconName: "pencil"
                        text: qsTr("Change")
                        onClicked: write.change()
                    }
                    IconButton {
                        extent: Theme.controlHeightSm
                        iconName: "trash-2"
                        iconSize: 15
                        tip: qsTr("Remove your review")
                        onClicked: gone.open()
                    }
                }
            }

            // Only a thumb so far: a few words are one press each
            Column {
                visible: write.has && !write.editing && ((write.mine.tags || []).length === 0 || quick.used) && !(write.mine.words || "")
                width: parent.width
                spacing: 8

                Label {
                    width: parent.width
                    text: write.has && write.mine.answer > 1 ? qsTr("What is good about it?") : qsTr("What is wrong with it?")
                    color: Theme.textMuted
                }
                RateWords {
                    id: quick
                    // Once one is chosen here, the others stay to choose from until the page is left.
                    property bool used: false
                    onChosenChanged: if (chosen.length > 0 && visible) used = true
                    width: parent.width
                    hit: write.hit
                }
            }

            // The two answers, of the same weight until one is pressed
            Label {
                visible: write.allowed && (!write.has || write.editing)
                width: parent.width
                text: write.has ? qsTr("Edit your review") : qsTr("Would you recommend it?")
                role: "title"
            }
            Row {
                id: answers
                visible: write.allowed && (!write.has || write.editing)
                width: parent.width
                spacing: 10

                Repeater {
                    model: [3, 1]

                    Rectangle {
                        id: option
                        required property int modelData
                        readonly property var said: Words.choice(modelData)
                        readonly property bool on: write.answer > 0 && (write.answer > 1) === (modelData > 1)
                        readonly property bool hot: near.hovered || activeFocus

                        width: Math.min(230, (answers.width - 10) / 2)
                        height: 52
                        radius: Theme.radius
                        color: on ? Theme.accentWash : hot ? Theme.hover : Theme.raised
                        border.width: 1
                        border.color: on ? Theme.accentLine : Theme.line
                        activeFocusOnTab: true

                        Accessible.role: Accessible.RadioButton
                        Accessible.name: said.label
                        Accessible.checked: on
                        Accessible.onPressAction: write.choose(modelData)
                        Keys.onSpacePressed: write.choose(modelData)
                        Keys.onReturnPressed: write.choose(modelData)
                        Keys.onEnterPressed: write.choose(modelData)
                        Keys.onLeftPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
                        Keys.onRightPressed: nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)

                        Behavior on color {
                            ColorAnimation { duration: Theme.fast }
                        }
                        HoverHandler {
                            id: near
                            cursorShape: Qt.PointingHandCursor
                        }
                        TapHandler {
                            onTapped: write.choose(option.modelData)
                        }
                        Row {
                            anchors.centerIn: parent
                            spacing: 9
                            Icon {
                                anchors.verticalCenter: parent.verticalCenter
                                name: option.said.icon
                                size: 18
                                color: option.on ? Theme.accentText : Theme.textMuted
                            }
                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                text: option.said.label
                                role: "strong"
                            }
                        }
                        FocusRing {
                            visible: option.activeFocus
                            ringRadius: option.radius
                        }
                    }
                }
            }

            // Everything after the answer, only once there is one
            Column {
                visible: write.open
                width: parent.width
                spacing: 14

                Column {
                    width: parent.width
                    spacing: 8

                    Label {
                        text: qsTr("Choose up to three tags")
                        color: Theme.textMuted
                    }
                    Flow {
                        width: parent.width
                        spacing: 7

                        Repeater {
                            model: write.open ? write.offered : []
                            Chip {
                                required property string modelData
                                checkable: false
                                checked: write.tags.indexOf(modelData) >= 0
                                enabled: checked || write.tags.length < 3
                                text: Words.tag(modelData)
                                onClicked: write.toggleTag(modelData)
                            }
                        }
                    }
                }
                Item {
                    width: parent.width
                    height: field.height

                    ShareTextArea {
                        id: field
                        width: Math.min(parent.width, 760)
                        implicitHeight: Math.max(96, contentHeight + topPadding + bottomPadding + 16)
                        bottomPadding: 25
                        placeholderText: qsTr("Write a review (optional)")
                        onTextChanged: {
                            if (length > write.most)
                                remove(write.most, length)
                            write.keep()
                        }

                        Label {
                            visible: field.length > write.most * 0.8
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.margins: 9
                            text: qsTr("%1 left").arg(write.most - field.length)
                            role: "small"
                            color: field.length >= write.most ? Theme.warning : Theme.textDim
                        }
                    }
                }
                Column {
                    width: parent.width
                    spacing: 7

                    Segmented {
                        objectName: "reviewAudience"
                        value: write.audience
                        options: ["friends", "everyone", "nobody"].map(k => ({ value: k, icon: Words.audience(k).icon, label: Words.audience(k).label }))
                        onPicked: v => {
                            write.audience = v
                            write.keep()
                            value = Qt.binding(() => write.audience)
                        }
                    }
                    Label {
                        width: parent.width
                        text: Words.audience(write.audience).detail
                        role: "small"
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                    }
                }
                Label {
                    visible: write.played.minutes > 0
                    width: Math.min(parent.width, 760)
                    text: {
                        const with_ = write.played.version ? qsTr("version %1").arg(write.played.version) : ""
                        const game = write.played.game ? qsTr("Minecraft %1").arg(write.played.game) : ""
                        return (write.audience === "nobody" ? qsTr("Saved with your review: %1. Other players can't see it.") : qsTr("Shown with your review: %1. Your play time is only shown to people who can see it on your profile.")).arg([Words.time(write.played.minutes, write.hit ? write.hit.type : "mod"), with_, game].filter(t => t !== "").join(", "))
                    }
                    role: "small"
                    color: Theme.textDim
                    wrapMode: Text.WordWrap
                }
                Row {
                    spacing: 8
                    Button {
                        objectName: "reviewSave"
                        variant: "primary"
                        text: qsTr("Save")
                        busy: Reviews.sending
                        enabled: write.answer > 0 && !Reviews.sending
                        onClicked: Reviews.write(write.hit, { answer: write.answer, tags: write.tags, words: field.text.trim(), audience: write.audience })
                    }
                    Button {
                        variant: "ghost"
                        text: qsTr("Cancel")
                        onClicked: write.stop()
                    }
                }
            }
        }
    }

    Dialog {
        id: gone
        title: qsTr("Remove your review?")
        subtitle: write.mine.reply !== undefined ? qsTr("This deletes your rating, your review and the author's reply. This can't be undone.") : qsTr("This deletes your rating and your review. You can rate it again at any time.")
        actions: [
            Button {
                text: qsTr("Cancel")
                onClicked: gone.close()
            },
            Button {
                variant: "danger"
                text: qsTr("Remove")
                onClicked: {
                    gone.close()
                    Reviews.remove(write.mine)
                }
            }
        ]
    }
}
