import QtQuick
import Portal

// One question before something is thrown away for good.
Dialog {
    id: dialog

    property string actionLabel
    property var action: null
    // A way out that keeps everything, for a question that has one.
    property string otherLabel: ""
    property var other: null

    function ask(title, detail, label, run, otherLabel, other) {
        dialog.title = title
        dialog.subtitle = detail
        dialog.actionLabel = label
        dialog.action = run
        dialog.otherLabel = otherLabel || ""
        dialog.other = other || null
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
            objectName: "confirmOther"
            visible: dialog.other !== null
            text: dialog.otherLabel
            onClicked: {
                const run = dialog.other
                dialog.close()
                if (run)
                    run()
            }
        },
        Button {
            objectName: "confirmAction"
            variant: "danger"
            text: dialog.actionLabel
            onClicked: {
                dialog.close()
                if (dialog.action)
                    dialog.action()
            }
        }
    ]
}
