import QtQuick
import Portal
import Portal.Backend

// What Portal's service holds about this account, a line for each kind of
// thing, under "What Portal has right now" (Settings, Portal account). It is
// asked of the service each time somebody looks and is not kept, so it is never
// an old answer. The website shows the same, and hands out all of it as a file.
Column {
    objectName: "portalHeldList"
    visible: Together.held.length > 0
    width: parent ? parent.width : 0
    spacing: 0

    Repeater {
        model: Together.held

        Item {
            id: line
            required property var modelData
            required property int index

            width: parent.width
            height: Math.max(kind.height, what.height) + 16

            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("%1: %2").arg(modelData.kind).arg(modelData.what)

            Rectangle {
                visible: line.index > 0
                width: parent.width
                height: 1
                color: Theme.line
            }
            Label {
                id: kind
                y: 8
                width: Math.round(parent.width * 0.34)
                text: line.modelData.kind
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Label {
                id: what
                y: 8
                x: kind.width + 16
                width: parent.width - x
                text: line.modelData.what
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
        }
    }
}
