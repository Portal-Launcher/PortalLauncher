import QtQuick
import Portal
import Portal.Backend

// What others put into a test since: which mods, and from whom, to be seen before they go into this instance.
Dialog {
    id: dialog

    property string instanceId: ""
    // As it was when the window opened: what comes in while it is read is shown the next time.
    property var test: ({})
    readonly property var from: test.from || []

    function look(id) {
        instanceId = id
        test = Crew.testOf(id)
        if (from.length > 0)
            open()
    }

    objectName: "testNewsDialog"
    title: qsTr("New in the test %1").arg(test.name || "")
    subtitle: qsTr("Only this instance changes. The pack stays as it is.")

    Column {
        width: parent ? parent.width : 0
        spacing: 16

        Repeater {
            model: dialog.from
            Column {
                id: one
                required property var modelData
                width: parent.width
                spacing: 4

                Label {
                    width: parent.width
                    text: one.modelData.me ? qsTr("From you") : one.modelData.by.length > 0 ? qsTr("From %1").arg(one.modelData.by) : qsTr("From somebody you don't know")
                    role: "title"
                }
                Label {
                    visible: one.modelData.why.length > 0
                    width: parent.width
                    text: one.modelData.why
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
                Repeater {
                    model: one.modelData.items
                    PackChangeRow {
                        required property var modelData
                        width: parent.width
                        change: modelData
                    }
                }
            }
        }
    }

    actions: [
        Button {
            text: qsTr("Not now")
            onClicked: dialog.close()
        },
        Button {
            objectName: "testNewsGet"
            variant: "primary"
            iconName: "download"
            text: qsTr("Get them")
            onClicked: {
                Crew.bring(dialog.instanceId, dialog.test.newest)
                dialog.close()
            }
        }
    ]
}
