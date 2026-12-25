import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "Capes.js" as Capes

// One cape somebody has: what it looks like, what it is called, and, where there is room, what it was given for.
// Pressing it shows it on their back.
T.AbstractButton {
    id: tile

    property string hash
    property string said: ""           // the name the service or the account gives it
    property bool on: false
    property bool large: false         // with the description beside the picture

    readonly property string name: Capes.name(hash, said)
    readonly property string about: Capes.about(hash)

    signal picked()

    readonly property url file: People.revision >= 0 ? People.cape(hash) : ""

    implicitWidth: large ? 270 : 84
    implicitHeight: large ? 100 : 126
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: Accessible.Button
    Accessible.name: tile.name
    Accessible.description: tile.about
    Accessible.checked: tile.on
    Accessible.onPressAction: tile.click()
    Keys.onReturnPressed: tile.click()
    Keys.onEnterPressed: tile.click()
    onClicked: tile.picked()

    background: Rectangle {
        radius: Theme.radiusLg
        color: tile.down ? Theme.pressed : tile.hovered ? Theme.hover : Theme.raised
        border.width: tile.on ? 2 : 1
        border.color: tile.on ? Theme.accent : Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.instant }
        }
        FocusRing {
            visible: tile.visualFocus
            ringRadius: Theme.radiusLg
        }
    }
    contentItem: Item {
        Image {
            id: picture
            x: tile.large ? 16 : Math.round((parent.width - width) / 2)
            y: tile.large ? Math.round((parent.height - height) / 2) : 12
            width: 40
            height: 64
            source: tile.file.toString().length > 0 ? "image://capeface/" + encodeURIComponent(tile.file) : ""
            smooth: false
            mipmap: false
            asynchronous: true
        }
        Label {
            visible: !tile.large
            x: 6
            width: parent.width - 12
            y: 84
            height: 34
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: tile.name
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            role: "caption"
            color: tile.on ? Theme.text : Theme.textMuted
        }
        Column {
            visible: tile.large
            anchors.left: picture.right
            anchors.leftMargin: 14
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 3
            Label {
                width: parent.width
                text: tile.name
                role: "strong"
            }
            Label {
                width: parent.width
                visible: text.length > 0
                text: tile.about
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                lineHeight: 1.2
            }
        }
    }
}
