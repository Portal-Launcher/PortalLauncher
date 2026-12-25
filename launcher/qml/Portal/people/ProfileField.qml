import QtQuick
import QtQuick.Templates as T
import Portal

// One line of your profile, written where it stands: in the letters it is shown in, on the picture.
T.TextField {
    id: field

    property string iconName: ""

    leftPadding: iconName.length > 0 ? 33 : 10
    rightPadding: 10
    implicitHeight: 34
    verticalAlignment: TextInput.AlignVCenter
    color: enabled ? Theme.onArt : Theme.onArtDim
    selectionColor: Theme.alpha(Theme.accent, 0.6)
    selectedTextColor: Theme.onArt
    placeholderTextColor: Theme.onArtMuted
    font.family: Theme.fontUi
    font.pixelSize: 15
    selectByMouse: true
    hoverEnabled: true

    Accessible.role: Accessible.EditableText
    Accessible.name: placeholderText

    background: Rectangle {
        radius: Theme.radius
        color: Theme.alpha(Theme.obsidian, field.activeFocus ? 0.78 : field.hovered ? 0.68 : 0.58)
        border.width: 1
        border.color: field.activeFocus ? Theme.accent : field.hovered ? Theme.onArtLineStrong : Theme.onArtLine

        Behavior on color { ColorAnimation { duration: Theme.fast } }
    }
    Icon {
        visible: field.iconName.length > 0
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        name: field.iconName
        size: 15
        color: Theme.onArtMuted
    }
    Label {
        visible: field.text.length === 0 && field.preeditText.length === 0
        x: field.leftPadding
        width: field.width - field.leftPadding - field.rightPadding
        anchors.verticalCenter: parent.verticalCenter
        text: field.placeholderText
        font.pixelSize: field.font.pixelSize
        color: Theme.onArtMuted
        Accessible.ignored: true
    }
}
