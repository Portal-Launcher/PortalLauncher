import QtQuick
import QtQuick.Templates as T
import Portal

T.TextField {
    id: field

    // The field a page is worked from, beside its title: one size up.
    property bool large: false

    implicitHeight: large ? 44 : Theme.controlHeight
    implicitWidth: 260
    leftPadding: large ? 44 : 34
    rightPadding: clearButton.visible ? (large ? 40 : 30) : 12
    verticalAlignment: TextInput.AlignVCenter
    color: enabled ? Theme.text : Theme.textDisabled
    selectionColor: Theme.alpha(Theme.accent, 0.4)
    selectedTextColor: Theme.text
    placeholderTextColor: Theme.textDim
    font.family: Theme.fontUi
    font.pixelSize: large ? 15 : 13
    selectByMouse: true
    hoverEnabled: true

    Accessible.role: Accessible.EditableText
    Accessible.name: placeholderText

    background: Rectangle {
        radius: field.large ? 10 : Theme.radius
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
        x: field.large ? 15 : 11
        anchors.verticalCenter: parent.verticalCenter
        name: "search"
        size: field.large ? 18 : 15
        color: field.activeFocus ? Theme.text : Theme.textDim
    }

    Label {
        visible: field.text.length === 0 && field.preeditText.length === 0 && field.placeholderText.length > 0
        x: field.leftPadding
        width: field.width - field.leftPadding - field.rightPadding
        anchors.verticalCenter: parent.verticalCenter
        text: field.placeholderText
        font.pixelSize: field.font.pixelSize
        color: Theme.textDim
    }

    IconButton {
        id: clearButton
        visible: field.text.length > 0
        anchors.right: parent.right
        anchors.rightMargin: field.large ? 8 : 4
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
