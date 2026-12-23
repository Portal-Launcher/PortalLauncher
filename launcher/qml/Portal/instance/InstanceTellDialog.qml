import QtQuick
import Portal
import Portal.Backend

// Tells whoever made the pack that it crashes. The sentences here are what they will read, and all that goes.
Dialog {
    id: dialog

    property string instanceId: ""
    property var owner: ({})
    property var ready: null
    property string problem: ""
    property bool working: false
    readonly property string failed: ready ? ready.failed || "" : ""

    function look(id, who) {
        instanceId = id
        owner = who
        ready = null
        problem = ""
        working = false
        open()
        HelpDesk.prepareCrash(id)
    }

    objectName: "crashTell"
    title: qsTr("Tell %1 that it crashes?").arg(owner.name || "")
    subtitle: qsTr("%1 made this pack and can fix it for everybody. This is all that is sent, no log and no files.").arg(owner.name || "")

    Connections {
        target: dialog.opened ? HelpDesk : null
        function onPrepared(instanceId, what) {
            if (instanceId === dialog.instanceId)
                dialog.ready = what
        }
        function onTold(what, problem) {
            if (what !== "tell")
                return
            dialog.working = false
            dialog.problem = problem
            if (problem.length > 0)
                return
            App.toast("success", qsTr("%1 knows about it now").arg(dialog.owner.name), "")
            dialog.close()
        }
    }

    Label {
        width: parent.width
        visible: dialog.ready === null
        text: qsTr("Looking at the crash")
        color: Theme.textMuted
    }
    Repeater {
        model: dialog.ready ? dialog.ready.lines : []
        delegate: Label {
            required property var modelData
            objectName: "crashTellLine"
            width: parent.width
            text: modelData.text
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
    }
    Label {
        objectName: "crashTellProblem"
        visible: text.length > 0
        width: parent.width
        text: dialog.problem.length > 0 ? dialog.problem : dialog.failed
        color: Theme.danger
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        onTextChanged: if (text.length > 0) Accessible.announce(text)
    }

    actions: [
        Button {
            variant: "ghost"
            text: qsTr("Cancel")
            onClicked: dialog.close()
        },
        Button {
            objectName: "crashTellSend"
            variant: "primary"
            iconName: "send"
            busy: dialog.working
            enabled: dialog.ready !== null && dialog.failed.length === 0 && !dialog.working
            text: qsTr("Tell %1").arg(dialog.owner.name || "")
            onClicked: {
                dialog.working = true
                HelpDesk.tellOwner(dialog.instanceId)
            }
        }
    ]
}
