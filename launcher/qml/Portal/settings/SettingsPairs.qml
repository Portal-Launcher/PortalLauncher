import QtQuick
import Portal

// A short list of NAME = value pairs with a line to add one: the variables set
// for the game. The owner says how a pair is saved and removed.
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

    function add() {
        const problem = pairs.save ? pairs.save(nameField.text, valueField.text) : ""
        problemLabel.text = problem
        if (problem.length > 0)
            return
        nameField.clear()
        valueField.clear()
        nameField.forceActiveFocus()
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
            }
            Label {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 50
                text: entry.modelData.name + " = " + entry.modelData.value
                font.family: Theme.fontMono
                font.pixelSize: 12
                elide: Text.ElideMiddle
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
                    if (pairs.drop)
                        pairs.drop(entry.modelData.name)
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
            width: Math.round((parent.width - addButton.width - 16) * 0.4)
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
            width: parent.width - nameField.width - addButton.width - 16
            font.family: Theme.fontMono
            font.pixelSize: 12
            placeholderText: pairs.valuePlaceholder
            onAccepted: pairs.add()
            Accessible.name: pairs.valueLabel
        }
        Button {
            id: addButton
            objectName: pairs.prefix + "Add"
            iconName: "plus"
            text: qsTr("Add")
            enabled: nameField.text.trim().length > 0
            onClicked: pairs.add()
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
