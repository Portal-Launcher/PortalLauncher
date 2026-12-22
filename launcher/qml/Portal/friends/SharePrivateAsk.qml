import QtQuick
import Portal
import Portal.Backend

// Asked before someone is let into a shared pack that may still list a server kept private since it was last sent.
Dialog {
    id: dialog

    property var pack: null
    property string server: ""
    property var run: null

    // Goes on at once when there is nothing to ask.
    function ask(pack, run) {
        const name = Sharing.privateServerIn(pack)
        if (name.length === 0) {
            run()
            return
        }
        dialog.pack = pack
        dialog.server = name
        dialog.run = run
        open()
    }

    objectName: "sharePrivateAsk"
    title: qsTr("Your pack may still list a private server")
    subtitle: qsTr("You keep %1 private now, but it was not yet when you last sent %2. Send your changes first and it is left out.").arg(server).arg(pack ? pack.name : "")
    onOpened: first.forceActiveFocus()
    onClosed: run = null

    actions: [
        Button {
            variant: "ghost"
            text: qsTr("Cancel")
            onClicked: dialog.close()
        },
        Button {
            objectName: "sharePrivateAnyway"
            text: qsTr("Continue anyway")
            onClicked: {
                const go = dialog.run
                dialog.close()
                if (go)
                    go()
            }
        },
        Button {
            id: first
            objectName: "sharePrivatePush"
            variant: "primary"
            text: qsTr("Send changes")
            enabled: dialog.pack !== null && dialog.pack.busy.length === 0
            onClicked: {
                Sharing.push(dialog.pack)
                dialog.close()
            }
        }
    ]
}
