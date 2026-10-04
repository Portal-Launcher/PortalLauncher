import QtQuick
import Portal

// What a server looks like in a list: the favicon it reported, or a pixel
// pattern made from its address, so the same server always looks the same and
// two servers do not look alike.
Item {
    id: mark

    property string address: ""
    property url icon
    property real radius: Theme.radius
    // Decoded size of the favicon; small marks need less.
    property size decodeSize: Qt.size(128, 128)
    readonly property bool hasIcon: String(icon).length > 0

    implicitWidth: 40
    implicitHeight: 40

    Loader {
        anchors.fill: parent
        active: mark.hasIcon
        sourceComponent: Cover {
            source: mark.icon
            radius: mark.radius
            decodeSize: mark.decodeSize
        }
    }
    Loader {
        anchors.fill: parent
        active: !mark.hasIcon
        sourceComponent: PixelGlyph {
            name: mark.address.toLowerCase()
            cornerRadius: mark.radius
        }
    }
}
