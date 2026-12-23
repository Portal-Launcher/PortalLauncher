import QtQuick
import Portal
import Portal.Backend
import ".."

// Somebody whose work is worth following: who they are on the left, three of their projects beside.
Item {
    id: maker

    required property var section
    required property var front

    readonly property var who: section.creator
    readonly property bool wide: width >= 820
    readonly property real aboutWidth: wide ? Math.round(width * 0.3) : width
    readonly property real cardWidth: Math.floor((width - (wide ? aboutWidth + 32 : 0) - 2 * 16) / 3)

    function heightFor(w) {
        const wideNow = w >= 820
        const card = Math.floor((w - (wideNow ? Math.round(w * 0.3) + 32 : 0) - 32) / 3)
        return (wideNow ? 0 : 200) + Math.round(card * 9 / 16) + 78
    }

    Item {
        width: maker.aboutWidth
        height: maker.wide ? Math.max(176, maker.height - 78) : 184

        DiscoverIcon {
            id: face
            size: 64
            corner: 32
            source: maker.who.face
            name: maker.who.name
        }
        Column {
            x: 80
            width: parent.width - x
            y: 6
            spacing: 2
            Label {
                width: parent.width
                text: maker.section.title
                role: "small"
                color: Theme.textMuted
            }
            Label {
                width: parent.width
                text: maker.who.name
                role: "display"
                font.pixelSize: 28
            }
        }
        Label {
            y: 82
            width: parent.width
            text: maker.who.about
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            maximumLineCount: 3
            lineHeight: 1.25
        }
        Row {
            anchors.bottom: parent.bottom
            spacing: 8
            StoreFollow {
                creator: maker.who
            }
            Button {
                text: qsTr("All their work")
                variant: "ghost"
                onClicked: maker.front.creatorOpened(maker.who)
            }
        }
    }
    Row {
        x: maker.wide ? maker.aboutWidth + 32 : 0
        y: maker.wide ? 0 : 200
        spacing: 16

        Repeater {
            model: maker.section.items.slice(0, 3)

            StoreCard {
                id: card
                required property var modelData
                width: maker.cardWidth
                height: implicitHeight
                entry: modelData
                onOpened: maker.front.opened(hit, card)
                onInstallRequested: anchor => maker.front.installRequested(hit, anchor)
                onInstanceRequested: id => maker.front.instanceRequested(id)
            }
        }
    }
}
