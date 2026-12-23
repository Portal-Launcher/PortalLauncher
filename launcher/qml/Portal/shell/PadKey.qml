import QtQuick
import Portal

// One key of the on-screen keyboard. The key the controller is on wears the accent; the
// marker moves at once, the way focus does.
Rectangle {
    id: key

    required property var board
    required property int r
    required property int c
    property string text: ""
    property string iconName: ""
    property string label: text
    // Shift or symbols, while on.
    property bool lit: false

    readonly property bool current: board.row === r && board.col === c
    readonly property bool down: press.pressed || (current && board.flashing)

    signal hit()

    width: board.keySize
    height: board.keySize
    radius: Theme.radius
    color: current ? (down ? Theme.buttonPressed : Theme.button) : press.pressed ? Theme.pressed : press.containsMouse ? Theme.hover : lit ? Theme.accentWash : Theme.raised
    border.width: 1
    border.color: current ? Theme.button : lit ? Theme.accentLine : Theme.line
    scale: down ? Theme.pressScaleSmall : 1

    Behavior on scale {
        NumberAnimation { duration: Theme.instant }
    }

    Accessible.role: Accessible.Button
    Accessible.name: key.label
    Accessible.onPressAction: key.hit()

    Row {
        anchors.centerIn: parent
        spacing: 6

        Icon {
            visible: key.iconName.length > 0
            anchors.verticalCenter: parent.verticalCenter
            name: key.iconName
            size: 18
            color: key.current ? Theme.buttonInk : key.lit ? Theme.accentText : Theme.text
        }
        Label {
            visible: key.text.length > 0
            anchors.verticalCenter: parent.verticalCenter
            text: key.text
            font.pixelSize: key.text.length > 1 ? 14 : 18
            font.weight: Font.Medium
            color: key.current ? Theme.buttonInk : Theme.text
        }
    }

    MouseArea {
        id: press
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: {
            key.board.row = key.r
            key.board.col = key.c
            key.hit()
        }
    }
}
