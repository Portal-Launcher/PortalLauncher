import QtQuick
import Portal
import "../IconMap.js" as IconMap

// A Lucide glyph by name. Drawn as text, so it tints and scales for free.
Text {
    id: icon

    property string name
    property real size: 16

    width: size
    height: size
    text: solid ? "" : IconMap.glyph(name)
    textFormat: Text.PlainText
    color: Theme.textMuted
    font.family: Theme.fontIcons
    font.pixelSize: size
    horizontalAlignment: Text.AlignHCenter
    verticalAlignment: Text.AlignVCenter
    renderType: Text.CurveRendering

    // Play, pause and stop are filled in wherever they are asked for.
    readonly property bool solid: name === "play" || name === "pause" || name === "stop"

    Loader {
        active: icon.solid
        source: active ? "SolidMark.qml" : ""
        onLoaded: item.icon = icon
    }
}
