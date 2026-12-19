import QtQuick
import QtQuick.Templates as T
import Portal
import "Social.js" as Social

// One cape a friend has been seen wearing: its outside face, kept blocky at
// whatever size it was drawn, and when. Selecting it puts it on the figure.
T.AbstractButton {
    id: tile

    property var cape: ({})          // a PlayerProfile capes entry
    property bool selected: false

    implicitWidth: 96
    implicitHeight: 132
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: Accessible.Button
    Accessible.name: tile.cape.current ? qsTr("The cape they wear now") : qsTr("Cape seen %1").arg(when.text)
    Accessible.onPressAction: tile.click()

    Keys.onReturnPressed: tile.click()
    Keys.onEnterPressed: tile.click()

    background: Rectangle {
        radius: Theme.radiusLg
        color: tile.down ? Theme.pressed : tile.hovered ? Theme.hover : Theme.raised
        border.width: tile.selected ? 2 : 1
        border.color: tile.selected ? Theme.accent : Theme.line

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
            y: 12
            width: 40
            height: 64
            source: tile.cape.file ? "image://capeface/" + encodeURIComponent(tile.cape.file) : ""
            smooth: false
            mipmap: false
            asynchronous: true
        }
        StatusPill {
            visible: tile.cape.current === true
            x: 6
            y: 6
            text: qsTr("Now")
            tone: Theme.accentText
        }
        Label {
            id: when
            x: 6
            width: parent.width - 12
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 8
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            text: Social.stretch(tile.cape.first, tile.cape.last)
            role: "caption"
            tabular: true
            color: Theme.textDim
        }
    }

    Tip {
        // An animated cape is its frames stacked; a big one was drawn at more than the usual 64 by 32.
        text: [tile.cape.frames > 1 ? qsTr("Animated, %1 frames").arg(tile.cape.frames) : "",
               tile.cape.scale > 1 ? qsTr("Drawn at %1 times the usual size").arg(tile.cape.scale) : "",
               tile.cape.spells > 1 ? qsTr("Put on %1 times").arg(tile.cape.spells) : ""].filter(s => s.length > 0).join(". ")
        shown: (tile.hovered || tile.visualFocus) && !tile.down && text.length > 0
    }
}
