import QtQuick
import Portal

// A keyboard shortcut drawn as key caps: "Ctrl+K" becomes two caps.
// Several shortcuts for the same thing are separated by "or".
Row {
    id: keys

    // ["Ctrl+K", "Ctrl+P"]
    property var combos: []

    // A Mac's keyboard: what is Ctrl elsewhere is Command, and Alt is Option.
    function keyName(key) {
        if (Qt.platform.os !== "osx")
            return key
        return key === "Ctrl" ? "\u2318" : key === "Alt" ? "\u2325" : key === "Shift" ? "\u21e7" : key
    }

    spacing: 8

    Repeater {
        model: keys.combos

        Row {
            id: combo

            required property string modelData
            required property int index

            spacing: 4

            Label {
                visible: combo.index > 0
                anchors.verticalCenter: parent.verticalCenter
                rightPadding: 4
                text: qsTr("or")
                role: "small"
                color: Theme.textDim
            }

            Repeater {
                model: combo.modelData.split("+")

                Rectangle {
                    required property string modelData

                    width: Math.max(24, cap.implicitWidth + 14)
                    height: 24
                    radius: 6
                    color: Theme.raised
                    border.width: 1
                    border.color: Theme.lineStrong

                    Label {
                        id: cap
                        anchors.centerIn: parent
                        text: keys.keyName(parent.modelData)
                        role: "meta"
                        color: Theme.textMuted
                    }
                }
            }
        }
    }
}
