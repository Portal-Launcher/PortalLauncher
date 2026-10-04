import QtQuick
import Portal
import Portal.Backend

// The import panel on its own, as a dialog over the shell. This is what the
// Library's and Home's "bring in from another launcher" open. Closing it by
// any road ends it; a copy that is under way is stopped with its own button.
FocusScope {
    id: host

    // Scripted runs: press what the dialog's buttons would.
    function lab(c) {
        if (c.act === "primary")
            panel.primary()
        else if (c.act === "secondary")
            panel.secondary()
        else if (c.act === "close")
            dialog.close()
    }

    Dialog {
        id: dialog
        objectName: "importDialog"
        title: qsTr("Bring in from another launcher")
        subtitle: panel.lead
        width: Math.min(720, parent.width - 48)
        dismissable: panel.phase !== "running"
        onClosed: Setup.finish()

        ImportPanel {
            id: panel
            width: parent.width
            compact: true
            showActions: true
            // Room for a few open launchers on a tall window, never taller than the window allows.
            maxHeight: Math.max(400, Math.min(660, host.height - 210))
            doneLabel: qsTr("Done")
            skipLabel: qsTr("Cancel")
            onFinished: dialog.close()
            onCancelled: dialog.close()
        }
    }

    // After the shell has given this layer focus, so the dialog keeps it.
    Component.onCompleted: Qt.callLater(dialog.open)
}
