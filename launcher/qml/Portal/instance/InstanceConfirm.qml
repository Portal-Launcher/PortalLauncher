import QtQuick
import Portal

// One question before something is thrown away for good.
Dialog {
    id: dialog

    property string actionLabel
    property var action: null
    property string look: "danger"

    // `look`: of the button, when what it does throws nothing away.
    function ask(title, detail, label, run, look) {
        dialog.look = look || "danger"
        dialog.title = title
        dialog.subtitle = detail
        dialog.actionLabel = label
        dialog.action = run
        open()
    }

    onOpened: cancel.forceActiveFocus()

    actions: [
        Button {
            id: cancel
            variant: "ghost"
            text: qsTr("Cancel")
            onClicked: dialog.close()
        },
        Button {
            objectName: "confirmAction"
            variant: dialog.look
            text: dialog.actionLabel
            onClicked: {
                dialog.close()
                if (dialog.action)
                    dialog.action()
            }
        }
    ]
}
