import QtQuick
import QtQuick.Templates as T
import Portal

T.TextField {
    id: field

    property string hint: ""

    implicitHeight: Theme.controlHeight
    implicitWidth: 260
    leftPadding: 34
    rightPadding: clearButton.visible ? 30 : hintLabel.visible ? hintLabel.width + 16 : 12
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
        border.color: field.activeFocus ? Theme.accentLine : Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
        Behavior on border.color {
            ColorAnimation { duration: Theme.fast }
        }
    }

    Icon {
        x: 11
        anchors.verticalCenter: parent.verticalCenter
        name: "search"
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

    Label {
        id: hintLabel
        visible: field.hint.length > 0 && field.text.length === 0
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        text: field.hint
        role: "meta"
        color: Theme.textDim
    }

    IconButton {
        id: clearButton
        visible: field.text.length > 0
        anchors.right: parent.right
        anchors.rightMargin: 4
        anchors.verticalCenter: parent.verticalCenter
        extent: 26
        iconName: "x"
        iconSize: 14
        tip: qsTr("Clear")
        focusPolicy: Qt.NoFocus
        onClicked: {
            field.clear()
            field.forceActiveFocus()
        }
    }

    Keys.onEscapePressed: event => {
        if (text.length > 0) {
            field.clear()
            event.accepted = true
        } else {
            event.accepted = false
        }
    }
}
