import QtQuick
import Portal

// Why something is reported, one reason of a few.
Dialog {
    id: dialog

    property var whys: ["rude", "sexual", "private", "other"]
    property string why: "rude"
    signal reported(string why)

    objectName: "whyDialog"
    function ask() {
        why = whys[0]
        open()
    }
    function words(key) {
        return key === "rude" ? qsTr("It is mean or hateful") : key === "sexual" ? qsTr("It is sexual") : key === "private" ? qsTr("It gives away something private")
            : key === "spam" ? qsTr("It is advertising") : key === "pretending" ? qsTr("It pretends to be somebody else") : qsTr("Something else")
    }

    Column {
        width: parent.width
        spacing: 2
        Repeater {
            model: dialog.whys
            Button {
                required property string modelData
                width: parent.width
                variant: dialog.why === modelData ? "secondary" : "ghost"
                iconName: dialog.why === modelData ? "check" : ""
                text: dialog.words(modelData)
                Accessible.checkable: true
                Accessible.checked: dialog.why === modelData
                onClicked: dialog.why = modelData
            }
        }
    }
    actions: [
        Button { text: qsTr("Cancel"); onClicked: dialog.close() },
        Button {
            objectName: "whyConfirm"
            variant: "danger"
            iconName: "flag"
            text: qsTr("Report")
            onClicked: {
                dialog.close()
                dialog.reported(dialog.why)
            }
        }
    ]
}
