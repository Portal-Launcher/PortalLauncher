import QtQuick
import Portal
import "DiscoverUtil.js" as Util

// A project's icon. Projects without one get a tinted tile with their first
// letter, so a list never has holes in it.
Item {
    id: tile

    property url source
    property string name
    property real size: 56
    property real corner: Math.round(size * 0.21)

    readonly property var tones: [Theme.accent, Theme.info, Theme.positive, Theme.warning, Theme.textMuted]
    readonly property color tone: tones[Theme.hash(name) % tones.length]
    readonly property bool loaded: image.status === Image.Ready

    width: size
    height: size

    Rectangle {
        anchors.fill: parent
        radius: tile.corner
        color: tile.loaded ? Theme.sunken : Theme.mix(Theme.raised, tile.tone, Theme.dark ? 0.2 : 0.16)
        border.width: 1
        border.color: Theme.line
    }
    Label {
        anchors.centerIn: parent
        visible: !tile.loaded
        text: Util.monogram(tile.name)
        font.pixelSize: Math.round(tile.size * 0.42)
        font.weight: Font.DemiBold
        color: Theme.mix(Theme.text, tile.tone, 0.6)
    }
    Image {
        id: image
        anchors.fill: parent
        anchors.margins: Math.round(tile.size * 0.13)
        visible: tile.loaded
        source: tile.source
        sourceSize: Qt.size(96, 96)
        fillMode: Image.PreserveAspectFit
        asynchronous: true
    }
}
