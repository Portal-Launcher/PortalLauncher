import QtQuick
import Portal

// What a page shows when it has nothing to list. Says why, and what to do next.
// There are two kinds, and they should not look alike. A place nobody has used
// yet gets a picture: a scene drawn for it, or else a small land with the
// place's icon over it. A filter or a search that found nothing sets `quiet`
// and gets words only, because nothing is wrong and nothing needs selling.
Item {
    id: empty

    property string iconName: "box"
    property string title
    property string detail
    property bool quiet: false
    // Optional pixel-art scene shown instead of the icon tile: a PNG that is
    // `sceneSize` art pixels across, drawn at the largest whole multiple that fits.
    property url scene
    property size sceneSize: Qt.size(128, 72)
    default property alias actions: actionRow.data

    readonly property int sceneScale: Math.max(1, Math.min(3, Math.floor(Math.min(width - 48, 420) / sceneSize.width)))

    implicitHeight: column.implicitHeight
    implicitWidth: 420

    Column {
        id: column
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 420)
        spacing: 0

        Cover {
            visible: empty.scene.toString().length > 0
            anchors.horizontalCenter: parent.horizontalCenter
            width: visible ? empty.sceneSize.width * empty.sceneScale : 0
            height: visible ? empty.sceneSize.height * empty.sceneScale : 0
            source: empty.scene
            pixelated: true
            radius: Theme.radiusLg
            decodeSize: empty.sceneSize
        }
        // The land: dark in both looks, like a cover, in the accent's own ink.
        Loader {
            active: !empty.quiet && empty.scene.toString().length === 0
            visible: active
            anchors.horizontalCenter: parent.horizontalCenter
            width: active ? 208 : 0
            height: active ? 96 : 0
            sourceComponent: Item {
                id: plot

                readonly property color ground: Theme.mix(Theme.obsidian, Theme.accent, 0.07)
                readonly property real seed: (Theme.hash(empty.iconName + empty.title) % 4096) / 13.0

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radiusLg
                    color: plot.ground
                }
                Land {
                    anchors.fill: parent
                    seed: plot.seed
                    horizon: 0.56
                    radius: Theme.radiusLg
                    ground: plot.ground
                }
                Icon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 20
                    name: empty.iconName
                    size: 28
                    color: Qt.lighter(Theme.accent, 1.18)
                }
                Land {
                    anchors.fill: parent
                    part: 1
                    seed: plot.seed
                    horizon: 0.56
                    radius: Theme.radiusLg
                    ground: plot.ground
                }
            }
        }
        Item { width: 1; height: empty.quiet ? 0 : 20 }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: empty.title
            role: empty.quiet ? "title" : "heading"
            color: empty.quiet ? Theme.textMuted : Theme.text
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        Item { width: 1; height: empty.quiet ? 4 : 8 }
        Label {
            visible: text.length > 0
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: empty.detail
            color: empty.quiet ? Theme.textDim : Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.35
        }
        Item { width: 1; height: actionRow.children.length > 0 ? (empty.quiet ? 14 : 22) : 0 }
        Row {
            id: actionRow
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 10
        }
    }
}
