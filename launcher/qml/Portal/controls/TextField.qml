import QtQuick
import QtQuick.Templates as T
import Portal

T.TextField {
    id: field

    property string iconName: ""
    property bool invalid: false

    implicitHeight: Theme.controlHeight
    implicitWidth: 240
    leftPadding: iconName.length > 0 ? 34 : 11
    rightPadding: 11
    verticalAlignment: TextInput.AlignVCenter
    color: enabled ? Theme.text : Theme.textDisabled
    selectionColor: Theme.alpha(Theme.accent, 0.4)
    selectedTextColor: Theme.text
    placeholderTextColor: Theme.textDim
    font.family: Theme.fontUi
    font.pixelSize: 13
    selectByMouse: true
    hoverEnabled: true

    Accessible.role: Accessible.EditableText
    Accessible.name: placeholderText

    background: Rectangle {
        radius: Theme.radius
        color: !field.enabled ? Theme.window : field.activeFocus ? Theme.surface : field.hovered ? Theme.hover : Theme.raised
        border.width: 1
        border.color: field.invalid ? Theme.danger : field.activeFocus ? Theme.accentLine : Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
        Behavior on border.color {
            ColorAnimation { duration: Theme.fast }
        }
    }

    Icon {
        visible: field.iconName.length > 0
        x: 11
        anchors.verticalCenter: parent.verticalCenter
        name: field.iconName
        size: 15
        color: field.activeFocus ? Theme.text : Theme.textDim
    }

    Label {
        visible: field.text.length === 0 && field.preeditText.length === 0 && field.placeholderText.length > 0
        x: field.leftPadding
        width: field.width - field.leftPadding - field.rightPadding
        anchors.verticalCenter: parent.verticalCenter
        text: field.placeholderText
        color: Theme.textDim
    }
}
