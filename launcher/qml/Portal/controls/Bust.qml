import QtQuick
import Portal
import Portal.Skin

// A person's head and shoulders, drawn once from their skin by the wardrobe's
// renderer and kept as a picture. It stands free, cut off at the chest, with
// nothing behind it. Until the picture is there (or when there is no skin)
// `ready` is false and the caller keeps showing what it showed before.
Item {
    id: bust

    property url file
    property bool slim: false
    property real size: 34
    // Which way the figure faces: toward the right of the window by default.
    property real yaw: 26

    readonly property bool ready: picture.status === Image.Ready
    readonly property int pixels: Math.round(size)

    width: size
    height: size

    Image {
        id: picture
        anchors.fill: parent
        asynchronous: true
        sourceSize: Qt.size(bust.pixels, bust.pixels)
        source: bust.file.toString().length > 0 && bust.pixels > 0
                ? SkinStills.url({ file: bust.file, slim: bust.slim, width: bust.pixels, height: bust.pixels, bust: true, shadow: false, yaw: bust.yaw, pitch: 4 })
                : ""
        opacity: bust.ready ? 1 : 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.fast }
        }
    }
}
