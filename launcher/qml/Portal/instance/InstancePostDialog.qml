import QtQuick
import QtQuick.Controls.Basic
import Portal
import Portal.Backend

// A crash written up for a forum, a Discord or a mod's issue page. What stands here is what gets copied; nothing is sent.
Dialog {
    id: dialog

    property var health: null
    property var log: null
    signal uploadRequested()

    property var post: ({})

    function refresh() {
        post = health ? health.post() : ({})
    }

    objectName: "crashPost"
    width: Math.min(620, roomWide - 48)
    title: qsTr("A post about this crash")
    subtitle: qsTr("For a forum, a Discord or the mod's own page. Your names are taken out.")
    onOpened: refresh()

    Connections {
        target: dialog.opened ? dialog.health : null
        // The files say more by now.
        function onCrashChanged() { dialog.refresh() }
        function onModCrashesChanged() { dialog.refresh() }
    }
    Connections {
        // The link came back.
        target: dialog.opened ? dialog.log : null
        function onUploadChanged() { dialog.refresh() }
    }

    Rectangle {
        width: parent.width
        height: Math.min(300, words.implicitHeight + 24)
        radius: Theme.radius
        color: Theme.surface
        border.width: 1
        border.color: words.activeFocus ? Theme.accent : Theme.line
        clip: true

        Flickable {
            id: flick
            anchors.fill: parent
            anchors.margins: 1
            contentWidth: width
            contentHeight: words.implicitHeight + 22
            boundsBehavior: Flickable.StopAtBounds
            clip: true

            ScrollBar.vertical: ScrollBar {}
            SmoothWheel {
                flickable: flick
            }

            TextEdit {
                id: words
                objectName: "crashPostText"
                x: 12
                y: 11
                width: flick.width - 24
                wrapMode: TextEdit.WrapAtWordBoundaryOrAnywhere
                textFormat: TextEdit.PlainText
                text: dialog.post.text || ""
                readOnly: true
                selectByMouse: true
                activeFocusOnTab: true
                color: Theme.text
                selectionColor: Theme.alpha(Theme.accent, 0.4)
                selectedTextColor: Theme.text
                font.family: Theme.fontUi
                font.pixelSize: 13
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
        }
    }

    Label {
        width: parent.width
        visible: !dialog.post.link
        text: dialog.log && dialog.log.uploadError.length > 0 ? qsTr("The log was not uploaded: %1").arg(dialog.log.uploadError)
                                                              : qsTr("Most people ask for the log too. Portal can upload it and put the link in.")
        role: "small"
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }

    actions: [
        Button {
            objectName: "crashPostUpload"
            visible: !dialog.post.link
            variant: "ghost"
            iconName: "upload"
            busy: dialog.log !== null && dialog.log.uploading
            enabled: dialog.log !== null && dialog.log.lines.count > 0
            text: qsTr("Add the log")
            onClicked: dialog.uploadRequested()
        },
        Button {
            objectName: "crashPostIssues"
            visible: (dialog.post.issues || "").length > 0
            variant: "secondary"
            iconName: "external-link"
            text: qsTr("Copy and open %1's page").arg(dialog.post.mod || "")
            onClicked: {
                dialog.health.copyPost()
                App.openExternal(dialog.post.issues)
            }
        },
        Button {
            objectName: "crashPostCopy"
            variant: "primary"
            iconName: "copy"
            text: qsTr("Copy")
            onClicked: {
                dialog.health.copyPost()
                dialog.close()
            }
        }
    ]
}
