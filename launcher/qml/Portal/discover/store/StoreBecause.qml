import QtQuick
import Portal
import Portal.Backend
import "../../Format.js" as Format

// Things that go with one of your own instances. The instance is there itself, with its own
// picture, so the reason needs no explaining.
Item {
    id: because

    required property var section
    required property var front

    readonly property var instance: section.instanceId ? Library.byId(section.instanceId) : null
    readonly property var items: section.items
    // The picture from the pack's own page often has its name across it, and a card this tall would cut that in half.
    // A screenshot, or a picture somebody chose, fills it.
    readonly property string poster: instance && String(instance.cover).startsWith("image://discover/") ? String(instance.cover) : ""
    readonly property bool wide: width >= 820
    readonly property real gap: 16
    readonly property real mineWidth: wide ? Math.round(Math.max(230, Math.min(300, width * 0.22))) : 0
    readonly property real room: width - 40 - (wide ? mineWidth + 28 : 0)
    readonly property int across: Math.max(2, Math.min(5, Math.floor((room + gap) / (230 + gap))))
    readonly property real cardWidth: Math.floor((room - (across - 1) * gap) / across)

    function heightFor(w) {
        const mine = w >= 820 ? Math.round(Math.max(230, Math.min(300, w * 0.22))) + 28 : 0
        const r = w - 40 - mine
        const n = Math.max(2, Math.min(5, Math.floor((r + gap) / (230 + gap))))
        return 40 + 46 + 16 + Math.round(Math.floor((r - (n - 1) * gap) / n) * 9 / 16) + 94
    }

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusXl
        color: Theme.surface
        border.width: 1
        border.color: Theme.line
    }
    Item {
        visible: because.wide
        x: 20
        y: 20
        width: because.mineWidth
        height: parent.height - 40

        Loader {
            anchors.fill: parent
            active: because.wide
            sourceComponent: because.poster !== "" ? whole : filling
        }
        Component {
            id: filling
            InstanceArt {
                instance: because.instance
                decodeSize: Qt.size(640, 640)
                scrim: 0.92
                scrimFrom: 0.35
                scrimTone: Theme.obsidian
            }
        }
        Component {
            id: whole
            StoreArt {
                hit: ({ id: because.section.instanceId || "", title: "", cover: because.poster })
                scrim: 0.92
                scrimFrom: 0.35
                wordsTop: words.y
            }
        }
        Column {
            id: words
            x: 16
            width: parent.width - 32
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 16
            spacing: 4

            Label {
                width: parent.width
                text: because.instance ? because.instance.name : ""
                role: "display"
                font.pixelSize: 26
                color: Theme.onArt
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                lineHeightMode: Text.FixedHeight
                lineHeight: Math.round(font.pixelSize * 1.14)
            }
            Label {
                width: parent.width
                text: because.instance ? qsTr("You have played it %1").arg(Format.playtime(because.instance.playtime)) : ""
                role: "small"
                color: Theme.onArtMuted
                visible: because.instance !== null && because.instance.playtime >= 60
            }
        }
    }
    StoreHeading {
        x: because.wide ? 20 + because.mineWidth + 28 : 20
        y: 20
        width: because.room
        title: because.instance ? because.section.title.arg(because.instance.name) : ""
        reason: because.section.reason
        paged: rail.contentWidth > rail.width + 1
        canBack: rail.contentX > 1
        canOn: rail.contentX < rail.contentWidth - rail.width - 1
        onTurned: by => rail.turn(by)
    }
    StoreRail {
        id: rail
        x: (because.wide ? 20 + because.mineWidth + 28 : 20) - bleed
        y: 82 - bleed
        width: because.room + bleed * 2
        height: parent.height - y - 20
        front: because.front
        items: because.items
        cardWidth: because.cardWidth
        across: because.across
        spacing: because.gap
    }
}
