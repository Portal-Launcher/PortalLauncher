import QtQuick
import Portal

// A project's icon. Projects without one get a pixel pattern made from their
// name, so a list never has holes in it and never reads as a column of letters.
Item {
    id: tile

    property url source
    property string name
    property real size: 56
    property real corner: Math.round(size * 0.21)

    readonly property bool hasSource: source.toString() !== ""
    // A picture that could not be had arrives as a single clear pixel.
    readonly property bool blank: image.status === Image.Ready && image.implicitWidth <= 1
    readonly property bool glyph: !hasSource || image.status === Image.Error || blank
    readonly property bool loaded: hasSource && image.status === Image.Ready && !blank

    width: size
    height: size

    Accessible.role: Accessible.Graphic
    Accessible.name: name

    Rectangle {
        anchors.fill: parent
        visible: !tile.glyph
        radius: tile.corner
        // Icons are drawn for a dark ground, in either theme.
        color: Qt.rgba(0, 0, 0, Theme.dark ? 0.55 : 0.86)
        border.width: 1
        border.color: Theme.line
    }
    Loader {
        anchors.fill: parent
        active: tile.glyph
        sourceComponent: PixelGlyph {
            name: tile.name
            cornerRadius: tile.corner
        }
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
