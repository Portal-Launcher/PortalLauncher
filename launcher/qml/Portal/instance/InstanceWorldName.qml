import QtQuick
import Portal

// The name of a world: another one for it, or one for its duplicate.
Dialog {
    id: dialog

    property var worlds: null
    property var world: null
    property bool copying: false
    readonly property string wanted: field.text.trim()
    // A second world of the same name is allowed, the game allows it as well; it is only hard to tell apart.
    readonly property bool taken: wanted.length > 0 && worlds !== null
                                  && worlds.all.some(w => (copying || w !== world) && w.name.toLowerCase() === wanted.toLowerCase())
    readonly property bool valid: wanted.length > 0 && (copying || (world !== null && wanted !== world.name))

    function ask(which, asCopy) {
        world = which
        copying = asCopy
        field.text = asCopy ? worlds.copyName(which) : which.name
        open()
        field.forceActiveFocus()
        field.selectAll()
    }
    function commit(name) {
        if (name !== undefined)
            field.text = name
        if (!valid)
            return
        if (copying)
            worlds.duplicate(world, wanted)
        else
            worlds.rename(world, wanted)
        close()
    }

    objectName: "worldNameDialog"
    title: copying ? qsTr("Duplicate \"%1\"").arg(world ? world.name : "") : qsTr("Rename this world")
    subtitle: copying ? qsTr("A second world with everything in this one. What you do in one does not touch the other.")
                      : qsTr("The game shows the new name too. Backups and statistics stay with the world.")

    Column {
        width: parent.width
        spacing: 6

        Label {
            text: qsTr("Name")
            role: "caption"
            color: Theme.textMuted
        }
        TextField {
            id: field
            objectName: "worldName"
            width: parent.width
            maximumLength: 100
            onAccepted: dialog.commit()
        }
        Label {
            width: parent.width
            text: dialog.taken ? qsTr("Another world here has this name already.") : ""
            role: "small"
            color: Theme.warning
        }
    }

    actions: [
        Button {
            variant: "ghost"
            text: qsTr("Cancel")
            onClicked: dialog.close()
        },
        Button {
            objectName: "worldNameSave"
            variant: "primary"
            text: dialog.copying ? qsTr("Duplicate") : qsTr("Rename")
            enabled: dialog.valid
            onClicked: dialog.commit()
        }
    ]
}
