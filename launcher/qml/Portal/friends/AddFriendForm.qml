import QtQuick
import Portal
import Portal.Backend

// A Modrinth username, a button, and one line that says what happened.
Item {
    id: form

    // What the last attempt came to: "", "good", "info", "bad".
    property string tone: ""
    property string message: ""
    property string acceptId: ""      // set when the person already asked you
    property bool waiting: false
    // Violet unless something else on the page matters more.
    property bool primary: true

    readonly property string typed: field.text.trim()
    readonly property string problem: {
        if (typed.length === 0)
            return ""
        if (Friends.source === "portal") {
            if (!/^[A-Za-z0-9_]*$/.test(typed))
                return qsTr("Minecraft names only use letters, numbers and _.")
            if (typed.length > 16)
                return qsTr("Minecraft names are 16 characters or shorter.")
            return ""
        }
        if (!/^[A-Za-z0-9_-]*$/.test(typed))
            return qsTr("Modrinth usernames only use letters, numbers, - and _.")
        if (typed.length > 39)
            return qsTr("Modrinth usernames are 39 characters or shorter.")
        return ""
    }

    implicitHeight: column.implicitHeight
    implicitWidth: 328

    function focusField() {
        field.forceActiveFocus()
        field.selectAll()
    }

    // The Minecraft id the filled-in name came with: asked for by id while the name is left as it was.
    property string fillId: ""
    property string fillName: ""

    function fill(name, id) {
        reset()
        field.text = name
        fillName = name
        fillId = id || ""
        focusField()
    }

    function reset() {
        field.clear()
        tone = ""
        message = ""
        acceptId = ""
        fillId = ""
        fillName = ""
    }

    function submit() {
        if (typed.length === 0 || problem.length > 0 || Friends.adding)
            return
        waiting = true
        Friends.add(typed, typed === fillName ? fillId : "")
    }

    Connections {
        target: Friends
        function onAddFinished(username, outcome, detail) {
            if (!form.waiting)
                return
            form.waiting = false
            form.acceptId = ""
            switch (outcome) {
            case "sent":
                form.tone = "good"
                form.message = Friends.source === "portal" ? qsTr("Request sent to %1. If they do not use Portal yet, it waits for them.").arg(username)
                                                            : qsTr("Request sent to %1. They show up in your list once they accept.").arg(username)
                field.clear()
                break
            case "already":
                form.tone = "info"
                form.message = qsTr("You and %1 are already friends.").arg(username)
                break
            case "pending":
                form.tone = "info"
                form.message = qsTr("You already asked %1. Waiting for them to accept.").arg(username)
                break
            case "incoming": {
                const req = Friends.requests.find(r => r.name.toLowerCase() === username.toLowerCase())
                form.tone = "info"
                form.message = qsTr("%1 already sent you a request.").arg(req ? req.name : username)
                form.acceptId = req ? req.userId : ""
                break
            }
            case "self":
                form.tone = "info"
                form.message = qsTr("That is your own account.")
                break
            case "limited":
                form.tone = "bad"
                form.message = Friends.source === "portal" ? (detail || qsTr("That was a lot of requests in a short time. Try %1 again later.").arg(username))
                                                            : qsTr("Modrinth is turning away requests for a moment. Try %1 again in a minute.").arg(username)
                break
            case "notFound":
                form.tone = "bad"
                form.message = Friends.source === "portal" ? qsTr("Minecraft has no player called \"%1\". Check the spelling.").arg(username)
                                                            : qsTr("Nobody on Modrinth is called \"%1\". Check the spelling.").arg(username)
                break
            case "said":
                form.tone = "bad"
                form.message = detail
                break
            default:
                form.tone = "bad"
                form.message = Friends.source === "portal" ? qsTr("Could not reach Portal. Try again in a moment.") : qsTr("Could not reach Modrinth. Try again in a moment.")
            }
            field.forceActiveFocus()
        }
    }

    Column {
        id: column
        width: parent.width
        spacing: 10

        Row {
            width: parent.width
            spacing: 8

            TextField {
                id: field
                objectName: "addFriendField"
                width: parent.width - send.width - 8
                // An @ belongs to a Modrinth handle; a Minecraft name is a person.
                iconName: Friends.source === "portal" ? "user-round" : "at-sign"
                placeholderText: Friends.source === "portal" ? qsTr("Minecraft name") : qsTr("Modrinth username")
                invalid: form.problem.length > 0 || (form.tone === "bad" && form.message.length > 0)
                maximumLength: 48
                onTextEdited: {
                    form.tone = ""
                    form.message = ""
                    form.acceptId = ""
                }
                onAccepted: form.submit()
            }
            Button {
                id: send
                objectName: "addFriendSend"
                variant: form.primary ? "primary" : "secondary"
                text: qsTr("Send request")
                busy: Friends.adding && form.waiting
                enabled: form.typed.length > 0 && form.problem.length === 0
                onClicked: form.submit()
            }
        }

        Row {
            id: note
            readonly property string text: form.problem.length > 0 ? form.problem : form.message
            readonly property string mood: form.problem.length > 0 ? "bad" : form.tone
            readonly property color ink: mood === "bad" ? Theme.danger : mood === "good" ? Theme.positive : Theme.textMuted

            visible: text.length > 0
            width: parent.width
            spacing: 8

            Icon {
                y: 1
                name: note.mood === "bad" ? "circle-alert" : note.mood === "good" ? "circle-check" : "info"
                size: 15
                color: note.ink
            }
            Label {
                width: parent.width - 23 - (acceptButton.visible ? acceptButton.width + 8 : 0)
                text: note.text
                role: "small"
                color: note.mood === "info" ? Theme.textMuted : note.ink
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.25

                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            Button {
                id: acceptButton
                visible: form.acceptId.length > 0
                size: "sm"
                text: qsTr("Accept")
                onClicked: {
                    const id = form.acceptId
                    form.reset()
                    Friends.accept(id)
                    form.tone = "good"
                    form.message = qsTr("You are friends now.")
                }
            }
        }
    }
}
