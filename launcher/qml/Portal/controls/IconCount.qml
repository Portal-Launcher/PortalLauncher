import QtQuick
import Portal

// How many things wait behind an icon button, set small beside the icon's shoulder like a power.
// The icon itself takes the same colour, so the two read as one sign.
Label {
    property int count: 0

    visible: count > 0
    x: parent.width / 2 + 9
    y: 3
    text: count > 9 ? "9+" : String(count)
    font.pixelSize: 11
    font.weight: Font.Bold
    tabular: true
    color: Theme.accentText
    Accessible.ignored: true
}
