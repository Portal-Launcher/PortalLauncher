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
    text: name === "play" ? "" : IconMap.glyph(name)
    textFormat: Text.PlainText
    color: Theme.textMuted
    font.family: Theme.fontIcons
    font.pixelSize: size
    horizontalAlignment: Text.AlignHCenter
    verticalAlignment: Text.AlignVCenter
    renderType: Text.CurveRendering

    // Play is a solid mark wherever it is asked for, never the hollow one of the set.
    // Loaded by address: the mark itself uses icons.
    Loader {
        id: solid
        active: icon.name === "play"
        source: active ? "PlayMark.qml" : ""

        Binding { target: solid.item; property: "size"; value: icon.size; when: solid.item !== null }
        Binding { target: solid.item; property: "color"; value: icon.color; when: solid.item !== null }
    }
}
