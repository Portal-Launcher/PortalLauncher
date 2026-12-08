import QtQuick
import Portal
import Portal.Backend

// The recycle bin would not take an instance, so deleting it cannot be undone.
// Nothing happens until this is answered; Cancel is where the keyboard starts.
Dialog {
    id: dialog

    property string instanceId: ""
    property string instanceName: ""
    // What the delete gives back, once worked out: mods other instances share stay on disk.
    property string freed: ""

    function ask(id, name) {
        instanceId = id
        instanceName = name
        freed = ""
        Storage.measureDelete(id)
        open()
    }

    function bytes(n) {
        if (n >= 1e9)
            return qsTr("%1 GB").arg((n / 1e9).toFixed(n >= 1e10 ? 0 : 1))
        if (n >= 1e6)
            return qsTr("%1 MB").arg((n / 1e6).toFixed(n >= 1e7 ? 0 : 1))
        return qsTr("%1 KB").arg(Math.max(1, Math.round(n / 1e3)))
    }

    Connections {
        target: Storage
        function onDeleteMeasured(instanceId, frees, sharedBytes, sharedFiles, others) {
            if (instanceId !== dialog.instanceId)
                return
            let text = qsTr("This frees %1.").arg(dialog.bytes(frees))
            if (sharedFiles > 0)
                text += " " + qsTr("%1 of its mods (%2) stay, since other instances use them too.").arg(sharedFiles).arg(dialog.bytes(sharedBytes))
            dialog.freed = text
        }
    }

    title: qsTr("Delete %1 for good?").arg(instanceName)
    subtitle: qsTr("The recycle bin could not take it, so this cannot be undone. Its worlds, mods and settings go with it.") + (freed.length > 0 ? " " + freed : "")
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
