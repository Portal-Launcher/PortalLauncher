import QtQuick
import Portal

// A short list of NAME = value pairs with a line to add one or change one: the
// variables set for the game. The owner says how a pair is saved and removed.
Column {
    id: pairs

    // [{ name, value }]
    property var entries: []
    // (name, value) => what is wrong with it, or "" once it is saved
    property var save: null
    // name => removes it
    property var drop: null
    property string namePlaceholder: qsTr("NAME")
    property string valuePlaceholder: qsTr("value")
    property string nameLabel: qsTr("Variable name")
    property string valueLabel: qsTr("Variable value")
    property string emptyText: ""
    property string prefix: "env"
    // The name of the pair that is being changed in the line below, or empty.
    property string editing: ""

    function add() {
        const name = nameField.text.trim()
        const problem = pairs.save ? pairs.save(name, valueField.text) : ""
        problemLabel.text = problem
        if (problem.length > 0)
            return
        // Under a new name it is still the same pair.
        if (editing.length > 0 && editing !== name && pairs.drop)
            pairs.drop(editing)
        stopEditing()
        nameField.forceActiveFocus()
    }

    function edit(entry) {
        editing = entry.name
        nameField.text = entry.name
        valueField.text = entry.value
        problemLabel.text = ""
        valueField.forceActiveFocus()
        valueField.selectAll()
    }

    function stopEditing() {
        editing = ""
        nameField.clear()
        valueField.clear()
        problemLabel.text = ""
    }

    spacing: 6

    Label {
        visible: pairs.entries.length === 0 && pairs.emptyText.length > 0
        width: parent.width
        text: pairs.emptyText
        role: "small"
        color: Theme.textDim
    }

    Repeater {
        model: pairs.entries

        Item {
            id: entry

            required property var modelData

            width: pairs.width
            height: 32

            Rectangle {
                anchors.fill: parent
                radius: Theme.radius
                color: Theme.raised
                border.width: pairs.editing === entry.modelData.name ? 1 : 0
                border.color: Theme.accentLine
            }
            Label {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 80
                text: entry.modelData.name + " = " + entry.modelData.value
                font.family: Theme.fontMono
                font.pixelSize: 12
                elide: Text.ElideMiddle
            }
            IconButton {
                objectName: pairs.prefix + "Edit"
                anchors.right: parent.right
                anchors.rightMargin: 32
                anchors.verticalCenter: parent.verticalCenter
                extent: 28
                iconSize: 14
                iconName: "pencil"
                tip: qsTr("Change %1").arg(entry.modelData.name)
                onClicked: pairs.edit(entry.modelData)
            }
            IconButton {
                anchors.right: parent.right
                anchors.rightMargin: 2
                anchors.verticalCenter: parent.verticalCenter
                extent: 28
                iconSize: 14
                iconName: "x"
                tip: qsTr("Remove %1").arg(entry.modelData.name)
                onClicked: {
                    const name = entry.modelData.name
                    // The line goes, and the keyboard with it: it goes on to the field for a new one.
                    const field = activeFocus ? nameField : null
                    if (pairs.editing === name)
                        pairs.stopEditing()
                    if (pairs.drop)
                        pairs.drop(name)
                    if (field)
                        field.forceActiveFocus(Qt.TabFocusReason)
                }
            }
        }
    }

    Row {
        width: parent.width
        spacing: 8

        TextField {
            id: nameField
            objectName: pairs.prefix + "Name"
            width: Math.round((parent.width - tail.width - 16) * 0.4)
            font.family: Theme.fontMono
            font.pixelSize: 12
            placeholderText: pairs.namePlaceholder
            invalid: problemLabel.text.length > 0
            onAccepted: valueField.forceActiveFocus()
            onTextEdited: problemLabel.text = ""
            Accessible.name: pairs.nameLabel
        }
        TextField {
            id: valueField
            objectName: pairs.prefix + "Value"
            width: parent.width - nameField.width - tail.width - 16
            font.family: Theme.fontMono
            font.pixelSize: 12
            placeholderText: pairs.valuePlaceholder
            onAccepted: pairs.add()
            Accessible.name: pairs.valueLabel
            Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Escape && pairs.editing.length > 0
            Keys.onEscapePressed: event => {
                event.accepted = pairs.editing.length > 0
                if (event.accepted)
                    pairs.stopEditing()
            }
        }
        Row {
            id: tail
            spacing: 8

            Button {
                id: addButton
                objectName: pairs.prefix + "Add"
                iconName: pairs.editing.length > 0 ? "check" : "plus"
                text: pairs.editing.length > 0 ? qsTr("Save") : qsTr("Add")
                enabled: nameField.text.trim().length > 0
                onClicked: pairs.add()
            }
            // Leaving a change is a button too, not only the Esc key.
            Button {
                objectName: pairs.prefix + "Cancel"
                visible: pairs.editing.length > 0
                text: qsTr("Cancel")
                onClicked: pairs.stopEditing()
            }
        }
    }
    Label {
        id: problemLabel
        visible: text.length > 0
        width: parent.width
        role: "small"
        color: Theme.danger
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }
}
