import QtQuick
import Portal

// Where you are in the three steps of sharing an instance.
Item {
    id: bar

    property int step: 0
    readonly property var labels: [qsTr("What gets shared"), qsTr("Upload"), qsTr("Invite friends")]

    implicitHeight: 24
    implicitWidth: row.implicitWidth

    Accessible.role: Accessible.StaticText
    Accessible.name: qsTr("Step %1 of 3: %2").arg(step + 1).arg(labels[Math.max(0, Math.min(2, step))])

    Row {
        id: row
        height: parent.height
        spacing: 12

        Repeater {
            model: 3

            Row {
                id: part

                required property int index
                readonly property bool done: index < bar.step
                readonly property bool now: index === bar.step

                height: row.height
                spacing: 12

                Rectangle {
                    width: 20
                    height: 20
                    radius: 6
                    anchors.verticalCenter: parent.verticalCenter
                    color: part.done ? Theme.accent : part.now ? Theme.accentWash : "transparent"
                    border.width: part.done ? 0 : 1
                    border.color: part.now ? Theme.accent : Theme.lineStrong

                    Behavior on color {
                        ColorAnimation { duration: Theme.normal }
                    }

                    Icon {
                        anchors.centerIn: parent
                        visible: part.done
                        name: "check"
                        size: 12
                        color: Theme.accentInk
                    }
                    Label {
                        anchors.centerIn: parent
                        visible: !part.done
                        text: part.index + 1
                        role: "caption"
                        tabular: true
                        color: part.now ? Theme.accentText : Theme.textDim
                    }
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: bar.labels[part.index]
                    role: "strong"
                    font.weight: part.now ? Font.DemiBold : Font.Medium
                    color: part.now ? Theme.text : part.done ? Theme.textMuted : Theme.textDim
                }
                Rectangle {
                    visible: part.index < 2
                    anchors.verticalCenter: parent.verticalCenter
                    width: 32
                    height: 1
                    color: part.done ? Theme.accentLine : Theme.lineStrong
                }
            }
        }
    }
}
