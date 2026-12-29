import QtQuick
import Portal

// One line about how things stand: offline, switched off, a friend who cannot be written to.
Item {
    id: note

    property string iconName: "info"
    property string words
    property string button: ""
    property color tint: Theme.textMuted

    signal pressed()

    width: parent ? parent.width : 0
    height: visible ? Math.max(said.height, act.visible ? act.height : 0) + 20 : 0

    Icon {
        x: 20
        y: 11
        name: note.iconName
        size: 15
        color: note.tint
    }
    Label {
        id: said
        x: 45
        y: act.visible ? Math.max(10, (parent.height - height) / 2) : 10
        width: (act.visible ? act.x - 10 : parent.width - 20) - x
        text: note.words
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        lineHeight: 1.2
        Accessible.role: Accessible.StaticText
        Accessible.name: note.words
    }
    Button {
        id: act
        visible: note.button.length > 0
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        size: "sm"
        text: note.button
        onClicked: note.pressed()
    }
}
