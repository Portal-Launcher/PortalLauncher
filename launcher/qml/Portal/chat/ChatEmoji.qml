import QtQuick
import QtQuick.Templates as T
import Portal

// A handful of emoji to put into a message. It stays open while more than one is wanted.
T.Popup {
    id: picker

    signal picked(string emoji)

    readonly property var all: ["😀", "😂", "🤣", "😊", "😍", "😎", "🤔", "😅", "😭", "😡", "🥳", "😴", "🙃", "😱", "🤯", "🫡",
                                "👍", "👎", "👋", "👏", "🙏", "💪", "🤝", "👀", "❤️", "💜", "🔥", "✨", "💀", "🎉", "💯", "✅",
                                "⛏️", "🗡️", "🛡️", "🏹", "🧱", "💎", "🪵", "🔨", "🧨", "💣", "🏠", "🏰", "🌲", "🌵", "🌋", "🌙",
                                "🐷", "🐄", "🐑", "🐔", "🐺", "🐱", "🐝", "🐉", "🍎", "🍞", "🥕", "🍰", "🎮", "🎧", "🚀", "⏰"]

    objectName: "chatEmoji"
    width: 8 * 36 + 16
    height: grid.height + 16
    padding: 8
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent
    enter: PopupEnter {}
    exit: PopupExit {}
    onOpened: grid.forceActiveFocus(Qt.PopupFocusReason)

    background: Item {
        SoftShadow {
            anchors.fill: panel
            offset.y: 8
            radius: panel.radius
            blur: 28
            color: Theme.shadow
        }
        Rectangle {
            id: panel
            anchors.fill: parent
            radius: Theme.radiusLg
            color: Theme.raised
            border.width: 1
            border.color: Theme.lineStrong
        }
    }

    contentItem: GridView {
        id: grid
        implicitHeight: Math.ceil(picker.all.length / 8) * 36
        height: implicitHeight
        cellWidth: 36
        cellHeight: 36
        interactive: false
        keyNavigationEnabled: true
        model: picker.all
        property bool byKeys: false
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                picker.picked(picker.all[currentIndex])
                event.accepted = true
                return
            }
            byKeys = true
            event.accepted = false
        }

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Emoji")

        delegate: Item {
            id: cell
            required property string modelData
            required property int index
            width: 36
            height: 36
            Accessible.role: Accessible.Button
            Accessible.name: modelData
            Accessible.onPressAction: picker.picked(modelData)

            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                radius: Theme.radius
                color: area.pressed ? Theme.pressed : area.containsMouse ? Theme.hover : "transparent"
                FocusRing { visible: grid.byKeys && grid.activeFocus && cell.GridView.isCurrentItem }
            }
            Text {
                anchors.centerIn: parent
                text: cell.modelData
                textFormat: Text.PlainText
                font.family: Theme.fontUi
                font.pixelSize: 20
            }
            MouseArea {
                id: area
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    grid.currentIndex = cell.index
                    picker.picked(cell.modelData)
                }
            }
        }
    }
}
