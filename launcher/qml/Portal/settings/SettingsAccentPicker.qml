import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "SettingsText.js" as SettingsText

// Accent color: the ready-made choices, and a custom color typed as hex.
// Picking applies at once, so the whole app re-tints under the cursor.
Column {
    id: picker

    property bool customOpen: false

    readonly property int presetIndex: {
        for (let i = 0; i < Settings.accentChoices.length; i++) {
            if (Qt.colorEqual(Settings.accentChoices[i].color, Settings.accent))
                return i
        }
        return -1
    }
    readonly property bool custom: presetIndex < 0
    readonly property string currentName: custom ? qsTr("Custom") : Settings.accentChoices[presetIndex].name
    readonly property string currentHex: String(Settings.accent).toLowerCase()
    // Changed somewhere else (an Undo, a theme with its own accent): the field says the new one.
    onCurrentHexChanged: {
        if (!hexField.activeFocus)
            hexField.text = currentHex.substring(1)
    }
    readonly property bool tooDark: SettingsText.luminance(Settings.accent.r, Settings.accent.g, Settings.accent.b) < 0.2

    width: parent ? parent.width : 0
    spacing: 12

    component Swatch: T.AbstractButton {
        id: swatch

        property color tone
        property bool selected: false
        property string tip: ""
        property string glyph: ""

        implicitWidth: 34
        implicitHeight: 34
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus

        Accessible.role: Accessible.RadioButton
        Accessible.name: tip
        Accessible.checked: selected

        // Space works on its own; Enter should too.
        Keys.onReturnPressed: swatch.click()
        Keys.onEnterPressed: swatch.click()

        background: Item {
            // Selection ring, with a gap so it reads on any color.
            Rectangle {
                anchors.fill: parent
                anchors.margins: -4
                radius: 13
                color: "transparent"
                border.width: 2
                border.color: Theme.text
                opacity: swatch.selected ? 1 : 0

                Behavior on opacity {
                    NumberAnimation { duration: Theme.fast }
                }
            }
            Rectangle {
                anchors.fill: parent
                radius: 9
                color: swatch.tone
                border.width: swatch.glyph.length > 0 && !swatch.selected ? 1 : 0
                border.color: Theme.lineStrong
                scale: swatch.down ? Theme.pressScaleSmall : 1

                Behavior on scale {
                    NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
                }
            }
            FocusRing {
                visible: swatch.visualFocus
                anchors.margins: -7
                ringRadius: 13
            }
        }

        contentItem: Item {
            Icon {
                anchors.centerIn: parent
                visible: swatch.selected || swatch.glyph.length > 0
                name: swatch.selected ? "check" : swatch.glyph
                size: 15
                color: swatch.selected ? Theme.accentInk : Theme.textMuted
            }
        }

        Tip {
            text: swatch.tip
            // The color's name: with a controller there is no pointer, so the swatch it is on says it.
            shown: (swatch.hovered || (Pad.active && swatch.activeFocus)) && !swatch.down
        }
    }

    Row {
        spacing: 14

        Repeater {
            model: Settings.accentChoices

            Swatch {
                required property var modelData
                required property int index

                objectName: "accent-" + modelData.key
                tone: modelData.color
                tip: modelData.name
                selected: picker.presetIndex === index
                onClicked: {
                    picker.customOpen = false
                    Settings.accent = modelData.color
                }
            }
        }

        Rectangle {
            width: 1
            height: 22
            anchors.verticalCenter: parent.verticalCenter
            color: Theme.line
        }

        Swatch {
            objectName: "accent-custom"
            tone: picker.custom ? Settings.accent : Theme.raised
            glyph: "pipette"
            tip: qsTr("Custom color")
            selected: picker.custom
            onClicked: {
                picker.customOpen = true
                hexField.text = picker.currentHex.substring(1)
                hexField.forceActiveFocus()
                hexField.selectAll()
            }
        }
    }

    Row {
        visible: picker.customOpen || picker.custom
        spacing: 12

        TextField {
            id: hexField
            objectName: "accentHex"
            width: 124
            iconName: "hash"
            placeholderText: "b46cff"
            maximumLength: 7
            invalid: text.length > 0 && !SettingsText.validHex(text)
            Accessible.name: qsTr("Custom accent color as hex")
            onTextEdited: {
                if (SettingsText.validHex(text))
                    Settings.accent = (text.trim().charAt(0) === "#" ? "" : "#") + text.trim()
            }
            Component.onCompleted: text = picker.custom ? picker.currentHex.substring(1) : ""
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            width: picker.width - hexField.width - 20
            text: hexField.invalid ? qsTr("Six letters or digits, like 5ccbf5.")
                : picker.tooDark ? qsTr("This is dark for an accent. Text on buttons may be hard to read; a lighter shade works better.")
                : qsTr("Type a hex color. It applies as soon as it is complete.")
            role: "small"
            color: hexField.invalid ? Theme.danger : picker.tooDark ? Theme.warning : Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
    }
}
