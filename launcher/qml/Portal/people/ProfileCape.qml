import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// One cape somebody has worn, as Mojang's own profile service signed it. Pressing it hangs it on the figure.
T.AbstractButton {
    id: tile

    property string hash
    property string name
    property bool on: false
    property bool large: false

    signal picked()

    readonly property url file: People.revision >= 0 ? People.cape(hash) : ""

    implicitWidth: 84
    implicitHeight: 126
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: Accessible.Button
    Accessible.name: tile.name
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
            anchors.horizontalCenter: parent.horizontalCenter
            y: tile.large ? 16 : 12
            width: tile.large ? 60 : 40
            height: tile.large ? 96 : 64
            source: tile.file.toString().length > 0 ? "image://capeface/" + encodeURIComponent(tile.file) : ""
            smooth: false
            mipmap: false
            asynchronous: true
        }
        Label {
            x: 6
            width: parent.width - 12
            y: tile.large ? 122 : 84
            height: 34
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: tile.name
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            role: "caption"
            color: tile.on ? Theme.text : Theme.textMuted
        }
    }
}
