import QtQuick
import Portal

// The names of the columns of figures over a list of StatsPlaceRow, in the small capitals of a
// table's header. `roomy` as the rows have it: wide, three columns; narrow, time alone.
Item {
    id: head

    property bool roomy: true

    implicitHeight: 22
    Accessible.ignored: true

    Row {
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter

        Repeater {
            model: head.roomy ? [qsTr("In the game"), qsTr("Mined"), qsTr("Advancements")] : [qsTr("In the game")]

            Label {
                required property var modelData
                width: 128
                horizontalAlignment: Text.AlignRight
                text: modelData
                role: "meta"
                color: Theme.textDim
            }
        }
    }
}
