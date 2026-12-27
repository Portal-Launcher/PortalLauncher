import QtQuick
import Portal

// The names of the columns of figures over a list of StatsPlaceRow, in the small capitals of a
// table's header. `roomy` as the rows have it: wide, three columns; narrow, time alone.
Item {
    id: head

    property bool roomy: true

    implicitHeight: 22
    Accessible.ignored: true

    Label {
        x: 56
        anchors.verticalCenter: parent.verticalCenter
        text: qsTranslate("LibraryPage", "Name")
        role: "meta"
        color: Theme.textDim
    }
    Row {
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter

        Repeater {
            model: head.roomy ? [qsTranslate("StatsPlay", "Play time"), qsTr("Mined"), qsTr("Advancements")] : [qsTranslate("StatsPlay", "Play time")]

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
