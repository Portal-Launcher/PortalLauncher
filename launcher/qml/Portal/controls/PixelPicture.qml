import QtQuick
import Portal
import "../PixelPictures.js" as PixelPictures

// A flat picture made of squares, in the accent. A square is about four pixels, and always a
// whole number of them on this screen, so every one comes out the same size.
Item {
    id: picture

    property string name
    readonly property real cell: Math.max(1, Math.round(4 * Screen.devicePixelRatio)) / Screen.devicePixelRatio

    implicitWidth: 16 * cell
    implicitHeight: PixelPictures.rows(name).length * cell
    Accessible.ignored: true

    Repeater {
        model: PixelPictures.runs(picture.name)

        Rectangle {
            required property var modelData

            x: modelData.x * picture.cell
            y: modelData.y * picture.cell
            width: modelData.n * picture.cell
            height: picture.cell
            color: Theme.accentText
            antialiasing: false
        }
    }
}
