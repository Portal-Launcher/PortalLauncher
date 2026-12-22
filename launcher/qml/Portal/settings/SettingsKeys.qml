import QtQuick
import Portal

// A keyboard shortcut drawn as key caps: "Ctrl+K" becomes two caps.
// Several shortcuts for the same thing are separated by "or".
Row {
    id: keys

    // ["Ctrl+K", "Ctrl+P"]
    property var combos: []

    // The key names a translation may change ("Ctrl" is "Strg" on a German keyboard). Shown
    // through qsTranslate("KeyNames", ...), here and in MenuItem.
    readonly property var keyNames: [
        QT_TRANSLATE_NOOP("KeyNames", "Ctrl"), QT_TRANSLATE_NOOP("KeyNames", "Alt"), QT_TRANSLATE_NOOP("KeyNames", "Shift"),
        QT_TRANSLATE_NOOP("KeyNames", "Tab"), QT_TRANSLATE_NOOP("KeyNames", "Enter"), QT_TRANSLATE_NOOP("KeyNames", "Space"),
        QT_TRANSLATE_NOOP("KeyNames", "Esc"), QT_TRANSLATE_NOOP("KeyNames", "Del"), QT_TRANSLATE_NOOP("KeyNames", "Menu"),
        QT_TRANSLATE_NOOP("KeyNames", "Arrows"), QT_TRANSLATE_NOOP("KeyNames", "Left"), QT_TRANSLATE_NOOP("KeyNames", "Right")
    ]

    // As the keyboard in front of the player has it. On a Mac, Ctrl is Command and Alt is Option, shown by their signs.
    function keyName(key) {
        if (Qt.platform.os === "osx" && ["Ctrl", "Alt", "Shift"].includes(key))
            return key === "Ctrl" ? "\u2318" : key === "Alt" ? "\u2325" : "\u21e7"
        return qsTranslate("KeyNames", key)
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
