import QtQuick
import Portal
import Portal.Backend

// Which messages it is about, and why. Only those go to Portal's staff, each with Portal's own proof of who wrote it.
Dialog {
    id: dialog

    property var messages: []
    property var picked: ({})
    property string why: "rude"
    property bool sending: false
    // Why it did not go through. What was picked stays, and it can be sent again.
    property string problem: ""
    readonly property int count: Object.keys(picked).filter(id => picked[id]).length
    // The player's own words alone are nothing to report.
    readonly property bool enough: messages.some(m => !m.mine && picked[m.id] === true)

    objectName: "chatReportDialog"
    title: qsTr("Report messages")
    subtitle: qsTr("Portal staff see the messages you pick, and nothing else you wrote. %1 isn't told.").arg(Chat.peerName)

    function ask(ids) {
        messages = Chat.reportable()
        const start = {}
        for (const id of ids)
            start[id] = true
        picked = start
        why = "rude"
        sending = false
        problem = ""
        open()
    }
    function pick(id) {
        const next = Object.assign({}, picked)
        if (next[id])
            delete next[id]
        else if (count < 20)
            next[id] = true
        picked = next
    }

    Connections {
        target: Chat
        enabled: dialog.sending
        function onReportAnswered(sent, why) {
            dialog.sending = false
            dialog.problem = why
            if (sent)
                dialog.close()
            else if (!dialog.visible)
                App.toast("error", qsTr("The report was not sent"), why)
        }
    }

    Label {
        text: qsTr("Pick the messages it is about.")
        role: "strong"
    }
    Rectangle {
        width: parent.width
        height: Math.min(240, list.contentHeight + 8)
        radius: Theme.radius
        color: Theme.window
        border.width: 1
        border.color: Theme.line

        ListView {
            id: list
            anchors.fill: parent
            anchors.margins: 4
            clip: true
            model: dialog.messages
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { persistent: true }
            SmoothWheel { flickable: list }

            spacing: 2

            delegate: CheckBox {
                id: line
                required property var modelData
                required property int index
                objectName: "chatReportLine-" + index
                x: 6
                width: list.width - 20
                checked: dialog.picked[modelData.id] === true
                text: modelData.mine ? qsTr("You: %1").arg(modelData.words) : modelData.words
                Accessible.description: modelData.clock
                onClicked: {
                    dialog.pick(modelData.id)
                    checked = Qt.binding(() => dialog.picked[line.modelData.id] === true)
                }
            }
        }
    }
    Column {
        width: parent.width
        spacing: 2
        Repeater {
            model: ["rude", "sexual", "private", "pretending", "other"]
            Button {
                required property string modelData
                width: parent.width
                fromLeft: true
                variant: dialog.why === modelData ? "secondary" : "ghost"
                iconName: dialog.why === modelData ? "circle-check" : "circle"
                text: modelData === "rude" ? qsTr("It is mean or hateful") : modelData === "sexual" ? qsTr("It is sexual") : modelData === "private" ? qsTr("It gives away something private")
                    : modelData === "pretending" ? qsTr("It pretends to be someone else") : qsTr("Something else")
                Accessible.checkable: true
                Accessible.checked: dialog.why === modelData
                onClicked: dialog.why = modelData
            }
        }
    }

    Label {
        objectName: "chatReportProblem"
        width: parent.width
        visible: dialog.problem.length > 0
        text: qsTr("The report was not sent. %1").arg(dialog.problem)
        color: Theme.danger
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }

    actions: [
        Button {
            text: qsTr("Cancel")
            onClicked: dialog.close()
        },
        Button {
            objectName: "chatReportConfirm"
            variant: "danger"
            iconName: "flag"
            enabled: dialog.enough && !dialog.sending
            busy: dialog.sending
            text: dialog.problem.length > 0 ? qsTr("Try again") : qsTr("Report")
            onClicked: {
                dialog.sending = true
                dialog.problem = ""
                Chat.report(Chat.peer, dialog.messages.filter(m => dialog.picked[m.id]).map(m => m.id), dialog.why)
            }
        }
    ]
}
