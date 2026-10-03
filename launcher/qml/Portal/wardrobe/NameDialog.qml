import QtQuick
import Portal

// Asks for one name: renaming a skin, naming an outfit, saving a copy.
Dialog {
    id: dialog

    property string confirmText: qsTr("Save")
    property string placeholder: qsTr("Name")
    property string initial: ""

    signal submitted(string name)

    function ask(startWith) {
        initial = startWith || ""
        field.text = initial
        open()
        field.forceActiveFocus()
        field.selectAll()
    }

    function submit() {
        const name = field.text.trim()
        if (name.length === 0)
            return
        close()
        submitted(name)
    }

    actions: [
        Button {
            text: qsTr("Cancel")
            onClicked: dialog.close()
        },
        Button {
            objectName: "nameDialogConfirm"
            variant: "primary"
            text: dialog.confirmText
            enabled: field.text.trim().length > 0
            onClicked: dialog.submit()
        }
    ]

    TextField {
        id: field
        objectName: "nameDialogField"
        width: parent.width
        placeholderText: dialog.placeholder
        maximumLength: 64
        onAccepted: dialog.submit()
    }
}
