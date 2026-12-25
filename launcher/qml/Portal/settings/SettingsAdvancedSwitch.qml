import QtQuick
import QtQuick.Templates as T
import Portal

// The one switch for Advanced settings. It sits under the section list in
// Settings and at the head of an instance's Settings tab, and both are the
// same switch: it is stored once for the whole launcher.
T.AbstractButton {
    id: control

    // A line under the name saying what the switch brings.
    property bool explain: true

    objectName: "advancedSwitch"
    implicitHeight: explain ? words.height + 20 : 40
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    onClicked: SettingsUi.setAdvanced(!SettingsUi.advanced)

    Accessible.role: Accessible.CheckBox
    Accessible.name: qsTr("Advanced settings")
    Accessible.description: note.text
    Accessible.checked: SettingsUi.advanced

    Keys.onReturnPressed: control.click()
    Keys.onEnterPressed: control.click()

    HoverHandler {
        cursorShape: Qt.PointingHandCursor
    }

    background: Rectangle {
        radius: Theme.radius
        color: control.down ? Theme.hover : control.hovered ? Theme.raised : "transparent"

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        FocusRing {
            visible: control.visualFocus
        }
    }

    contentItem: Item {
        Icon {
            id: glyph
            x: 10
            y: control.explain ? words.y + 2 : Math.round((parent.height - height) / 2)
            name: "wrench"
            size: 15
            color: SettingsUi.advanced ? Theme.accentText : Theme.textDim

            Behavior on color {
                ColorAnimation { duration: Theme.fast }
            }
        }
        Column {
            id: words
            x: 35
            y: control.explain ? 10 : Math.round((parent.height - height) / 2)
            width: parent.width - x - 10
            spacing: 2

            // The whole name where it fits, the short one where it would be cut off.
            TextMetrics {
                id: wholeName
                font: title.font
                text: qsTr("Advanced settings")
            }
            Label {
                id: title
                width: parent.width - knob.width - 10
                text: wholeName.advanceWidth + 2 <= width ? wholeName.text : qsTr("Advanced")
                role: "strong"
                color: SettingsUi.advanced || control.hovered ? Theme.text : Theme.textMuted
            }
            Label {
                id: note
                visible: control.explain
                width: parent.width
                text: SettingsUi.advanced ? qsTr("Showing the settings that guides and pack authors ask you to change.")
                                          : qsTr("Settings that guides and pack authors ask you to change.")
                role: "small"
                color: Theme.textDim
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.25
            }
        }
        // Drawn here and not a Switch of its own: the whole block is the control.
        Rectangle {
            id: knob
            anchors.right: parent.right
            anchors.rightMargin: 10
            y: control.explain ? words.y : Math.round((parent.height - height) / 2)
            width: 34
            height: 20
            radius: 10
            color: SettingsUi.advanced ? Theme.accent : control.hovered ? Theme.pressed : Theme.hover
            border.width: SettingsUi.advanced ? 0 : 1
            border.color: Theme.lineStrong

            Behavior on color {
                ColorAnimation { duration: Theme.fast }
            }

            Rectangle {
                x: SettingsUi.advanced ? parent.width - width - 3 : 3
                anchors.verticalCenter: parent.verticalCenter
                width: 14
                height: 14
                radius: 7
                color: SettingsUi.advanced ? Theme.accentInk : Theme.textMuted

                Behavior on x {
                    NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic }
                }
            }
        }
    }
}
