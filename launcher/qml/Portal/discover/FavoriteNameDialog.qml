import QtQuick
import Portal
import Portal.Backend

// Names a new list, or a list again. Enter keeps the name; an empty one keeps nothing.
Dialog {
    id: dialog

    property string listId: ""
    readonly property string wanted: field.text.trim()
    readonly property bool clash: wanted !== "" && Favorites.lists.some(l => l.id !== listId && l.name.toLowerCase() === wanted.toLowerCase())

    signal named(string listId, string name)

    title: listId === "" ? qsTr("New list") : qsTr("Rename list")
    width: Math.min(400, parent ? parent.width - 48 : 400)

    function ask(id, current) {
        listId = id
        field.text = current
        open()
        field.forceActiveFocus()
        field.selectAll()
    }

    function keep() {
        if (wanted === "")
            return
        named(listId, wanted)
        close()
    }

    TextField {
        id: field
        objectName: "favoriteListName"
        width: parent.width
        placeholderText: qsTr("Every instance, To try, Tech packs")
        maximumLength: 60
        onAccepted: dialog.keep()
    }
    Label {
        visible: dialog.clash
        width: parent.width
        text: qsTr("You already have a list with that name. This one will be called %1.").arg(dialog.wanted + " (2)")
        role: "small"
        color: Theme.textMuted
        wrapMode: Text.WordWrap
    }

    actions: [
        Button {
            text: qsTr("Cancel")
            variant: "ghost"
            onClicked: dialog.close()
        },
        Button {
            text: dialog.listId === "" ? qsTr("Make list") : qsTr("Rename")
            variant: "primary"
            enabled: dialog.wanted !== ""
            onClicked: dialog.keep()
        }
    ]
}
