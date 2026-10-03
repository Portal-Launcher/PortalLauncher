import QtQuick
import QtQuick.Templates as T
import Portal

// The big search field at the top of Discover. Same behaviour as the shared
// SearchField, one size up, and it shows when a search is in flight.
T.TextField {
    id: field

    property bool busy: false
    property string hint: "/"

    implicitHeight: 44
    implicitWidth: 420
    leftPadding: 44
    rightPadding: clearButton.visible ? 40 : keycap.visible ? keycap.width + 22 : 14
    verticalAlignment: TextInput.AlignVCenter
    color: Theme.text
    selectionColor: Theme.alpha(Theme.accent, 0.4)
    selectedTextColor: Theme.text
    placeholderTextColor: Theme.textDim
    font.family: Theme.fontUi
    font.pixelSize: 15
    selectByMouse: true
    hoverEnabled: true

    Accessible.role: Accessible.EditableText
    Accessible.name: placeholderText

    background: Rectangle {
        radius: 10
        color: field.activeFocus ? Theme.surface : field.hovered ? Theme.hover : Theme.raised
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
        x: 15
        anchors.verticalCenter: parent.verticalCenter
        visible: !field.busy
        name: "search"
        size: 18
        color: field.activeFocus ? Theme.text : Theme.textDim
    }
    Spinner {
        x: 15
        anchors.verticalCenter: parent.verticalCenter
        visible: field.busy
        running: field.busy
        size: 18
    }

    Label {
        visible: field.text.length === 0 && field.preeditText.length === 0
        x: field.leftPadding
        width: field.width - field.leftPadding - field.rightPadding
        anchors.verticalCenter: parent.verticalCenter
        text: field.placeholderText
        font.pixelSize: 15
        color: Theme.textDim
    }

    Rectangle {
        id: keycap
        visible: field.hint.length > 0 && field.text.length === 0 && !field.activeFocus
        anchors.right: parent.right
        anchors.rightMargin: 11
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(22, keyLabel.implicitWidth + 12)
        height: 22
        radius: 5
        color: Theme.surface
        border.width: 1
        border.color: Theme.line

        Label {
            id: keyLabel
            anchors.centerIn: parent
            text: field.hint
            role: "meta"
            color: Theme.textDim
        }
    }

    IconButton {
        id: clearButton
        visible: field.text.length > 0
        anchors.right: parent.right
        anchors.rightMargin: 7
        anchors.verticalCenter: parent.verticalCenter
        extent: 30
        iconName: "x"
        iconSize: 15
        tip: qsTr("Clear search")
        shortcut: "Esc"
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
