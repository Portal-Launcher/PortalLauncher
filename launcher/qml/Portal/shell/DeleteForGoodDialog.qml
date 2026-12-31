import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// The recycle bin would not take an instance, so deleting it cannot be undone.
// Nothing happens until this is answered; Cancel is where the keyboard starts.
// Several deleted together are asked about together: the bin turns each away on
// its own, a moment apart, and every one that comes back while this is up joins it.
Dialog {
    id: dialog

    property var ids: []
    property var names: []
    // What the delete gives back, once worked out for each: mods other instances share stay on disk.
    property var measured: ({})
    // What would be missed of each, in a sentence.
    property var inside: ({})

    readonly property string instanceId: ids.length > 0 ? ids[0] : ""
    readonly property string instanceName: names.length > 0 ? names[0] : ""
    readonly property string freed: {
        let frees = 0
        let sharedBytes = 0
        let sharedFiles = 0
        for (const id of ids) {
            const m = measured[id]
            if (!m)
                return ""
            frees += m.frees
            sharedBytes += m.sharedBytes
            sharedFiles += m.sharedFiles
        }
        if (ids.length === 0)
            return ""
        let text = qsTr("This frees %1.").arg(bytes(frees))
        if (sharedFiles > 0)
            text += " " + qsTr("%1 of the mods (%2) stay, since other instances use them too.").arg(sharedFiles).arg(bytes(sharedBytes))
        return text
    }

    function ask(id, name) {
        if (visible && ids.indexOf(id) < 0) {
            ids = ids.concat([id])
            names = names.concat([name])
        } else if (!visible) {
            ids = [id]
            names = [name]
            measured = {}
            inside = {}
            open()
        }
        Storage.measureDelete(id)
        Library.lookInside(id)
    }

    function bytes(n) {
        if (n >= 1e9)
            return qsTr("%1 GB").arg(Format.number(n / 1e9, n >= 1e10 ? 0 : 1))
        if (n >= 1e6)
            return qsTr("%1 MB").arg(Format.number(n / 1e6, n >= 1e7 ? 0 : 1))
        return qsTr("%1 KB").arg(Math.max(1, Math.round(n / 1e3)))
    }

    // Two named, the rest counted.
    function listed() {
        if (names.length <= 1)
            return ""
        if (names.length === 2)
            return qsTr("%1 and %2.").arg(names[0]).arg(names[1])
        return qsTr("%1, %2 and %3 more.").arg(names[0]).arg(names[1]).arg(names.length - 2)
    }

    Connections {
        target: Storage
        function onDeleteMeasured(instanceId, frees, sharedBytes, sharedFiles, others) {
            if (dialog.ids.indexOf(instanceId) < 0)
                return
            const next = Object.assign({}, dialog.measured)
            next[instanceId] = { frees: frees, sharedBytes: sharedBytes, sharedFiles: sharedFiles }
            dialog.measured = next
        }
    }

    Connections {
        target: Library
        function onLookedInside(instanceId, said) {
            if (dialog.ids.indexOf(instanceId) < 0 || said.length === 0)
                return
            const next = Object.assign({}, dialog.inside)
            next[instanceId] = said
            dialog.inside = next
        }
    }

    title: ids.length > 1 ? qsTr("Permanently delete %Ln instances?", "", ids.length) : qsTr("Permanently delete %1?").arg(instanceName)
    subtitle: (ids.length > 1 ? listed() + " " + (Qt.platform.os === "windows" ? qsTr("They couldn't be moved to the recycle bin, so this can't be undone. Their worlds, mods and settings are deleted too.") : qsTr("They couldn't be moved to the trash, so this can't be undone. Their worlds, mods and settings are deleted too."))
                              : (Qt.platform.os === "windows" ? qsTr("It couldn't be moved to the recycle bin, so this can't be undone. Its worlds, mods and settings are deleted too.") : qsTr("It couldn't be moved to the trash, so this can't be undone. Its worlds, mods and settings are deleted too.")))
              + (ids.length === 1 && inside[instanceId] ? " " + inside[instanceId] : "")
              + (freed.length > 0 ? " " + freed : "")
    width: Math.min(480, roomWide - 48)

    onOpened: cancel.forceActiveFocus()

    actions: [
        Button {
            id: cancel
            objectName: "deleteCancel"
            text: dialog.ids.length > 1 ? qsTr("Cancel") : qsTr("Cancel")
            onClicked: dialog.close()
        },
        Button {
            objectName: "deleteForGood"
            variant: "danger"
            iconName: "trash-2"
            text: qsTr("Delete permanently")
            onClicked: {
                const targets = dialog.ids.map(id => Library.byId(id)).filter(t => t)
                dialog.close()
                for (const target of targets)
                    Library.removeForGood(target)
            }
        }
    ]
}
