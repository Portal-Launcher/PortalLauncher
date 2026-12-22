import QtQuick
import Portal
import Portal.Backend

// Your own name for a friend and the labels you put on them. Both are yours alone; the first line says so, because
// a field about another person makes one wonder who reads it.
Dialog {
    id: dialog

    property var friend: null
    property var chosen: []
    property var known: []

    function edit(person) {
        if (!person)
            return
        const notes = Friends.notes.of(person.userId)
        friend = person
        chosen = notes.labels.slice()
        known = Friends.notes.labels.slice()
        nick.text = notes.nick
        extra.text = ""
        open()
    }

    function toggle(label) {
        chosen = chosen.includes(label) ? chosen.filter(l => l !== label) : chosen.concat([label])
    }

    function addTyped() {
        const text = extra.text.replace(/\s+/g, " ").trim()
        if (text.length === 0)
            return
        const same = known.find(l => l.toLowerCase() === text.toLowerCase())
        if (!same)
            known = known.concat([text])
        const label = same || text
        if (!chosen.includes(label))
            chosen = chosen.concat([label])
        extra.text = ""
    }

    function save() {
        // Typed and not yet added: it was meant.
        addTyped()
        Friends.notes.setNick(friend.userId, nick.text)
        Friends.notes.setLabels(friend.userId, chosen)
        close()
    }

    title: friend ? qsTr("Your notes on %1").arg(friend.name) : ""
    subtitle: qsTr("Only you see these. They follow your Portal account to your other PCs.")
    onOpened: nick.forceActiveFocus()

    Column {
        width: parent.width
        spacing: 8

        Label {
            text: qsTr("What you call them")
            role: "small"
        }
        TextField {
            id: nick
            objectName: "friendNick"
            width: parent.width
            maximumLength: 32
            placeholderText: dialog.friend ? dialog.friend.name : ""
            Accessible.name: qsTr("What you call them")
            onAccepted: dialog.save()
        }
        Label {
            width: parent.width
            wrapMode: Text.Wrap
            text: nick.text.length >= nick.maximumLength ? qsTr("That is as long as it can be: %1 letters. Their Minecraft name stays next to it.").arg(nick.maximumLength)
                                                         : qsTr("Their Minecraft name stays next to it, and is the one shown when they ask to join your world.")
            role: "small"
            color: Theme.textDim
        }
        Item { width: 1; height: 6 }
        Label {
            text: qsTr("Labels")
            role: "small"
        }
        Flow {
            width: parent.width
            spacing: 6
            visible: dialog.known.length > 0

            Repeater {
                model: dialog.known

                Chip {
                    required property string modelData
                    objectName: "friendLabel-" + modelData
                    checkable: true
                    text: modelData
                    // A full person takes no more, but every one they have can still come off.
                    enabled: checked || dialog.chosen.length < 8
                    checked: dialog.chosen.includes(modelData)
                    onClicked: {
                        dialog.toggle(modelData)
                        // A click set it by hand; it goes on following the list.
                        checked = Qt.binding(() => dialog.chosen.includes(modelData))
                    }
                }
            }
        }
        Row {
            width: parent.width
            spacing: 8

            TextField {
                id: extra
                objectName: "friendLabelNew"
                width: parent.width - addLabel.width - 8
                maximumLength: 24
                enabled: dialog.chosen.length < 8
                placeholderText: enabled ? qsTr("New label, such as School") : qsTr("Eight labels are the most for one person")
                Accessible.name: qsTr("New label")
                onAccepted: text.trim().length > 0 ? dialog.addTyped() : dialog.save()
            }
            Button {
                id: addLabel
                text: qsTr("Add")
                enabled: extra.text.trim().length > 0
                onClicked: dialog.addTyped()
            }
        }
    }

    actions: [
        Button {
            text: qsTr("Cancel")
            onClicked: dialog.close()
        },
        Button {
            objectName: "friendNotesSave"
            variant: "primary"
            text: qsTr("Save")
            onClicked: dialog.save()
        }
    ]
}
