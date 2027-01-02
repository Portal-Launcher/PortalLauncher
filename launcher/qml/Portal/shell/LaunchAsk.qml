import QtQuick
import Portal
import Portal.Backend

// Everything a press of Play has to ask, in the window: who is playing, a pack update
// that is waiting, memory that is short, files in a shared pack nobody has checked, and
// stopping a game that is up. A start that cannot happen says why here once, with the
// one thing that fixes it. The shell mounts one and hands it each question.
Dialog {
    id: dialog

    // { id, instanceId, instanceName, accountId, what, title, detail, items, choices, blocked }
    property var question: null
    readonly property var choices: question ? question.choices : []
    readonly property var items: question ? question.items : []
    // Beside each of them, why it is the player's to see to. Empty for one Portal can put right.
    readonly property var notes: question && question.notes ? question.notes : []
    readonly property bool picking: question !== null && question.what === "chooseAccount"
    readonly property var people: picking ? choices.filter(c => c.tone === "account") : []
    readonly property var buttons: picking ? choices.filter(c => c.tone !== "account") : choices
    // The answer was given by a button, so closing is not a cancel.
    property bool answered: false
    // Asked while another one was on screen: each start gets its answer from the player, one
    // question after the other, and none of them answers for another.
    property var waiting: []

    signal fixRequested(string fix, var question)

    function show(q) {
        // Asked again under the same name (stopping one game twice): it is up, or in the queue, already.
        if ((visible && !answered && question.id === q.id) || waiting.some(w => w.id === q.id))
            return
        waiting = waiting.concat([q])
        next()
    }

    // Not before the last one is gone from the screen: a dialog that is fading out closes whatever is put in it.
    function next() {
        if (visible || waiting.length === 0)
            return
        answered = false
        question = waiting[0]
        waiting = waiting.slice(1)
        open()
    }

    function retract(id) {
        waiting = waiting.filter(w => w.id !== id)
        if (visible && question && question.id === id) {
            answered = true
            close()
        }
    }

    function choose(c) {
        if (!question)
            return
        const q = question
        answered = true
        close()
        if (c.fix === true) {
            // Something to open rather than an answer; a start that was still waiting stops.
            if (!q.blocked)
                Library.answerLaunch(q.id, "cancel")
            dialog.fixRequested(c.key, q)
        } else if (!q.blocked) {
            Library.answerLaunch(q.id, c.key)
        }
    }

    // For scripted runs: presses the choice with this key.
    function pick(key) {
        const c = choices.find(x => x.key === key)
        if (c)
            choose(c)
    }

    title: question ? question.title : ""
    subtitle: question ? question.detail : ""
    width: Math.min(picking ? 460 : Math.max(520, actionsRow.implicitWidth + 48), roomWide - 48)

    onOpened: {
        const first = picking ? peopleColumn.children[0] : actionsRow.primary
        if (first)
            first.forceActiveFocus()
    }
    onClosed: {
        if (question && !answered && !question.blocked)
            Library.answerLaunch(question.id, "cancel")
        answered = false
        Qt.callLater(next)
    }

    // The instance it is about, for when the press came from somewhere that does not name it.
    // A name, so it is set as one: in its own case, and cut at the dialog's edge rather than past it.
    Row {
        visible: dialog.question !== null && dialog.question.instanceName !== undefined && dialog.question.instanceName.length > 0
        width: parent.width
        spacing: 8

        Icon {
            id: askIcon
            anchors.verticalCenter: parent.verticalCenter
            name: dialog.question && dialog.question.blocked ? "circle-alert" : dialog.question && dialog.question.what === "stopGame" ? "stop" : "play"
            size: 14
            color: dialog.question && dialog.question.blocked ? Theme.danger : dialog.question && dialog.question.what === "stopGame" ? Theme.warning : Theme.accentText
        }
        Label {
            id: askName
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, parent.width - askIcon.width - 8)
            text: dialog.question ? dialog.question.instanceName : ""
            role: "strong"
            color: Theme.textMuted

            HoverHandler {
                id: askNameHover
            }
            Tip {
                text: askName.truncated ? askName.text : ""
                shown: askNameHover.hovered
            }
        }
    }

    // Files or changes the question is about, one per line.
    Rectangle {
        visible: dialog.items.length > 0
        width: parent.width
        height: Math.min(itemsColumn.height + 16, 168)
        radius: Theme.radius
        color: Theme.sunken
        border.width: 1
        border.color: Theme.line
        clip: true

        Flickable {
            id: itemsFlick
            anchors.fill: parent
            anchors.margins: 8
            contentHeight: itemsColumn.height
            interactive: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds

            ScrollBar.vertical: ScrollBar {}

            Column {
                id: itemsColumn
                width: itemsFlick.width - 10
                spacing: 2

                Repeater {
                    model: dialog.items

                    Item {
                        id: item
                        required property string modelData
                        required property int index
                        readonly property bool sorted: dialog.notes.length > index
                        readonly property string note: sorted ? dialog.notes[index] : ""
                        readonly property bool fixable: sorted && note.length === 0
                        readonly property bool unverified: dialog.question ? dialog.question.what === "unverified" : false
                        readonly property bool marked: unverified || sorted

                        width: itemsColumn.width
                        height: note.length > 0 ? 24 + noteLabel.height + 4 : 24
                        Accessible.role: Accessible.ListItem
                        Accessible.name: modelData + (fixable ? ". " + qsTr("Portal can fix this") : note.length > 0 ? ". " + note : "")

                        Icon {
                            y: 5
                            visible: item.marked
                            name: item.unverified ? "file-warning" : item.fixable ? "wrench" : "hand"
                            size: 13
                            color: item.fixable && !item.unverified ? Theme.accentText : Theme.warning
                        }
                        Label {
                            id: noteLabel
                            visible: item.note.length > 0
                            x: item.marked ? 21 : 0
                            y: 24
                            width: parent.width - x
                            text: item.note
                            role: "small"
                            color: Theme.textMuted
                            wrapMode: Text.WordWrap
                            elide: Text.ElideNone
                        }
                        Label {
                            x: item.marked ? 21 : 0
                            y: (24 - height) / 2
                            width: parent.width - x
                            text: item.modelData
                            // File names stand in the type for file names; sentences do not.
                            readonly property bool words: dialog.question !== null && dialog.question.what === "mods"
                            font.family: words ? Theme.fontUi : Theme.fontMono
                            font.pixelSize: words ? 13 : 12
                            color: Theme.text
                            elide: words ? Text.ElideRight : Text.ElideMiddle
                        }
                    }
                }
            }
        }
    }

    // Who is playing: one row per account.
    Column {
        id: peopleColumn
        visible: dialog.picking
        width: parent.width
        spacing: 6

        Repeater {
            model: dialog.people

            Button {
                required property var modelData
                required property int index
                objectName: "launchAsk_" + modelData.key
                width: peopleColumn.width
                size: "lg"
                iconName: "user-round"
                text: modelData.label
                variant: index === 0 ? "primary" : "secondary"
                onClicked: dialog.choose(modelData)
            }
        }
    }

    actions: Row {
        id: actionsRow
        property Item primary: null
        spacing: 8

        Repeater {
            model: dialog.buttons

            Button {
                id: choiceButton
                required property var modelData
                objectName: "launchAsk_" + modelData.key
                text: modelData.label
                variant: modelData.tone === "primary" ? "primary" : modelData.tone === "danger" ? "danger" : "secondary"
                iconName: modelData.key === "signIn" || modelData.key === "signInAgain" ? "log-in"
                        : modelData.key === "update" ? "arrow-up"
                        : modelData.key === "stop" ? "stop"
                        : modelData.key === "again" ? "rotate-ccw"
                        : modelData.key === "aside" ? "pause"
                        : modelData.key === "java" ? "coffee"
                        : modelData.key === "mods" ? "package"
                        : ""
                Component.onCompleted: {
                    if (modelData.tone === "primary" || modelData.tone === "danger")
                        actionsRow.primary = choiceButton
                }
                onClicked: dialog.choose(modelData)
            }
        }
    }
}
