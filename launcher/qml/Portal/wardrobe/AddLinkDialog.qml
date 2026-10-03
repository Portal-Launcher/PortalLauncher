import QtQuick
import Portal
import Portal.Backend

// Downloads a skin PNG from a web address.
Dialog {
    id: dialog

    property string problem: ""
    readonly property string link: field.text.trim()
    readonly property bool looksRight: /^https?:\/\/\S+\.\S+/i.test(link)

    title: qsTr("Add a skin from a link")
    subtitle: qsTr("Paste the address of a skin image. It has to be a PNG, 64 by 64 pixels.")
    dismissable: !Wardrobe.fetching

    onAboutToShow: {
        field.clear()
        problem = ""
    }
    onOpened: field.forceActiveFocus()

    function confirm() {
        if (!looksRight || Wardrobe.fetching)
            return
        problem = ""
        Wardrobe.addFromUrl(link)
    }

    Connections {
        target: Wardrobe
        enabled: dialog.opened
        function onSkinAdded(skin) {
            dialog.close()
        }
        function onAddFailed(what, reason) {
            dialog.problem = reason
            field.forceActiveFocus()
            field.selectAll()
        }
    }

    actions: [
        Button {
            text: qsTr("Cancel")
            enabled: !Wardrobe.fetching
            onClicked: dialog.close()
        },
        Button {
            objectName: "linkDialogConfirm"
            variant: "primary"
            iconName: "download"
            text: qsTr("Add skin")
            enabled: dialog.looksRight
            busy: Wardrobe.fetching
            onClicked: dialog.confirm()
        }
    ]

    TextField {
        id: field
        objectName: "linkDialogField"
        width: parent.width
        iconName: "link"
        placeholderText: qsTr("https://")
        enabled: !Wardrobe.fetching
        invalid: dialog.problem.length > 0
        onTextEdited: dialog.problem = ""
        onAccepted: dialog.confirm()
    }

    Row {
        width: parent.width
        spacing: 8
        visible: dialog.problem.length > 0

        Icon {
            name: "circle-alert"
            size: 15
            color: Theme.danger
        }
        Label {
            width: parent.width - 23
            text: dialog.problem
            color: Theme.text
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.25
        }
    }
}
