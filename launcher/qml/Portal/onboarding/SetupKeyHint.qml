import QtQuick
import Portal

// Keycaps naming the keys that do something here. The large size is for
// teaching a shortcut; the small one sits next to a button.
Row {
    id: hint

    property var keys: []
    property bool large: false

    spacing: large ? 8 : 4

    Repeater {
        model: hint.keys

        Item {
            id: key

            required property string modelData

            width: Math.max(height, cap.implicitWidth + (hint.large ? 30 : 12))
            height: hint.large ? 52 : 20

            // the key's side, showing under the face like a real cap
            Rectangle {
                visible: hint.large
                anchors.fill: parent
                radius: 11
                color: Theme.sunken
                border.width: 1
                border.color: Theme.lineStrong
            }
            Rectangle {
                width: parent.width
                height: parent.height - (hint.large ? 5 : 0)
                radius: hint.large ? 11 : 5
                color: hint.large ? Theme.raised : Theme.surface
                border.width: 1
                border.color: hint.large ? Theme.lineStrong : Theme.line

                Label {
                    id: cap
                    anchors.centerIn: parent
                    text: key.modelData
                    role: hint.large ? "heading" : "meta"
                    color: hint.large ? Theme.text : Theme.textDim
                }
            }
        }
    }
}
