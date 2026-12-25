import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../wardrobe"

// One skin somebody wore, standing with air over the head, and when. Pressing it puts it on the stage; pointing at it
// turns it a little.
T.AbstractButton {
    id: tile

    property var look: ({})            // an entry of Looks.list
    property bool on: false

    implicitWidth: 128
    implicitHeight: 214
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Skin, %1").arg(tile.look.title || "")
    Accessible.description: tile.look.hidden ? qsTr("Hidden") : ""
    Accessible.checked: tile.on
    Accessible.onPressAction: tile.click()
    Keys.onReturnPressed: tile.click()
    Keys.onEnterPressed: tile.click()

    background: Rectangle {
        radius: Theme.radiusLg
        color: tile.on ? Theme.accentWash : tile.down ? Theme.pressed : tile.hovered ? Theme.hover : Theme.surface
        border.width: tile.on ? 2 : 1
        border.color: tile.on ? Theme.accent : Theme.line
        Behavior on color { ColorAnimation { duration: Theme.instant } }
        FocusRing { visible: tile.visualFocus; ringRadius: Theme.radiusLg }
    }
    contentItem: Item {
        StillFigure {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 16
            width: Math.min(parent.width - 16, 112)
            height: parent.height - 62
            opacity: tile.look.hidden ? 0.4 : 1
            file: tile.look.file || ""
            slim: tile.look.slim === true
            shadow: false
            yaw: 24
            turnedYaw: -24
            turned: (tile.hovered || tile.visualFocus) && !Theme.reduceMotion
        }
        // Only on your own page: nobody else gets this one.
        Icon {
            visible: tile.look.hidden === true
            anchors.right: parent.right
            anchors.rightMargin: 10
            y: 10
            name: "eye-off"
            size: 16
            color: Theme.textMuted
        }
        Label {
            x: 8
            width: parent.width - 16
            y: parent.height - 38
            height: 32
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: tile.look.title || ""
            role: "small"
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            color: tile.on || tile.look.now ? Theme.text : Theme.textMuted
        }
    }
}
