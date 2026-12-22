import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// What one changed in a test version by hand, to go into the test for everybody who tries it.
Dialog {
    id: dialog

    property string instanceId: ""
    property var found: null
    property var leftOut: []
    property bool working: false
    property string problem: ""

    readonly property var test: instanceId.length > 0 && Crew.revision >= 0 ? Crew.testOf(instanceId) : ({})
    readonly property var chosen: {
        const out = []
        if (found)
            for (let i = 0; i < found.changes.length; i++)
                if (leftOut.indexOf(i) < 0)
                    out.push(i)
        return out
    }

    function look(id) {
        instanceId = id
        found = null
        leftOut = []
        working = false
        problem = ""
        open()
        Crew.compare(id)
    }

    objectName: "testAddDialog"
    title: test.name ? qsTr("Add to the test %1").arg(test.name) : ""
    subtitle: qsTr("Everybody who tries it gets these. The pack stays as it is.")

    Connections {
        target: Crew
        enabled: dialog.visible
        function onCompared(id, what) {
            if (id === dialog.instanceId) {
                dialog.found = what
                dialog.leftOut = []
            }
        }
        function onTold(share, what, problem) {
            if (what !== "suggest" || share !== dialog.test.share)
                return
            dialog.working = false
            dialog.problem = problem
            if (problem.length === 0)
                dialog.close()
        }
    }

    Column {
        width: parent ? parent.width : 0
        spacing: 8

        Row {
            visible: dialog.found === null
            spacing: 8
            Spinner {
                size: 16
                running: parent.visible
            }
            Label {
                text: qsTr("Looking at your files")
                color: Theme.textMuted
            }
        }
        Label {
            visible: dialog.found !== null && dialog.found.changes.length === 0
            width: parent.width
            text: dialog.found && dialog.found.failed ? dialog.found.failed : qsTr("Nothing is different here from the test. Add, update or switch off a mod in this instance, then come back.")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        Repeater {
            model: dialog.found ? dialog.found.changes : []
            PackChangeRow {
                required property var modelData
                required property int index
                width: parent.width
                change: modelData
                pickable: true
                picked: dialog.leftOut.indexOf(index) < 0
                onPickRequested: on => dialog.leftOut = on ? dialog.leftOut.filter(i => i !== index) : dialog.leftOut.concat([index])
            }
        }
        Label {
            visible: dialog.found !== null && dialog.found.unlisted.length > 0
            width: parent.width
            text: dialog.found ? qsTr("Not on Modrinth, so it can't come along: %1").arg(dialog.found.unlisted.slice(0, 6).join(", ")) : ""
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
    }

    foot: Label {
        visible: dialog.problem.length > 0
        width: parent ? parent.width : 0
        text: dialog.problem
        color: Theme.danger
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }

    actions: [
        Button {
            text: qsTr("Close")
            onClicked: dialog.close()
        },
        Button {
            variant: "primary"
            visible: dialog.found !== null && dialog.found.changes.length > 0
            enabled: dialog.chosen.length > 0
            busy: dialog.working
            text: Format.count(dialog.chosen.length, qsTr("Add 1 change"), qsTr("Add %1 changes"))
            onClicked: {
                dialog.working = true
                Crew.suggest(dialog.instanceId, dialog.chosen, "")
            }
        }
    ]
}
