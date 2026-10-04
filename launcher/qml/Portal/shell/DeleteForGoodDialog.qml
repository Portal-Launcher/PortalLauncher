import QtQuick
import Portal
import Portal.Backend

// The recycle bin would not take an instance, so deleting it cannot be undone.
// Nothing happens until this is answered; Cancel is where the keyboard starts.
Dialog {
    id: dialog

    property string instanceId: ""
    property string instanceName: ""

    function ask(id, name) {
        instanceId = id
        instanceName = name
        open()
    }

    title: qsTr("Delete %1 for good?").arg(instanceName)
    subtitle: qsTr("The recycle bin could not take it, so this cannot be undone. Its worlds, mods and settings go with it.")
    width: Math.min(480, parent.width - 48)

    onOpened: cancel.forceActiveFocus()

    actions: [
        Button {
            id: cancel
            objectName: "deleteCancel"
            text: qsTr("Keep it")
            onClicked: dialog.close()
        },
        Button {
            objectName: "deleteForGood"
            variant: "danger"
            iconName: "trash-2"
            text: qsTr("Delete for good")
            onClicked: {
                const target = Library.byId(dialog.instanceId)
                dialog.close()
                if (target)
                    Library.removeForGood(target)
            }
        }
    ]
}
