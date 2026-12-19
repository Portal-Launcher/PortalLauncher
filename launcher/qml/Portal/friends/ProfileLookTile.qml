import QtQuick
import QtQuick.Templates as T
import Portal
import "Social.js" as Social

// One skin a friend has been seen in: the figure as a still picture (drawn once,
// off the GUI thread), and when. Selecting it puts it on the stage.
T.AbstractButton {
    id: tile

    property var skin: ({})          // a PlayerProfile skins entry
    property bool selected: false

    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: Accessible.Button
    Accessible.name: caption.text
    Accessible.description: when.text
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
        StillFigure {
            x: 6
            y: 6
            width: parent.width - 12
            height: parent.height - 64
            file: tile.skin.file || ""
            slim: tile.skin.slim === true
            shadow: false
            yaw: 24
        }
        StatusPill {
            visible: tile.skin.current === true
            x: 8
            y: 8
            text: qsTr("Now")
            tone: Theme.accentText
        }
        Column {
            x: 8
            width: parent.width - 16
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 8
            spacing: 1

            Label {
                id: caption
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: tile.skin.fallback ? (tile.skin.slim ? qsTr("Default, Alex") : qsTr("Default, Steve"))
                                         : tile.skin.slim ? qsTr("Slim arms") : tile.skin.legacy ? qsTr("Old 64 x 32") : qsTr("Classic arms")
                role: "caption"
                color: Theme.textMuted
            }
            Label {
                id: when
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                // "15 Oct to 14 Dec 2026" goes on two lines rather than losing its end.
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                text: tile.skin.how === "cache" && !tile.skin.current ? qsTr("By %1").arg(Social.day(tile.skin.last))
                                                                      : Social.stretch(tile.skin.first, tile.skin.last)
                role: "caption"
                tabular: true
                color: Theme.textDim
            }
        }
    }

    Tip {
        text: {
            const times = tile.skin.spells > 1 ? qsTr("Put on %1 times. ").arg(tile.skin.spells) : ""
            const where = tile.skin.how === "cache" ? qsTr("Kept from before Portal started its record; it was worn by then.") : qsTr("Seen by Portal.")
            return times + where
        }
        shown: (tile.hovered || tile.visualFocus) && !tile.down
    }
}
