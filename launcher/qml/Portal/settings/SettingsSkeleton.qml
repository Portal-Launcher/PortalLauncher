import QtQuick
import Portal

// Stands in for a section that is still being built: its real name set the
// way the section sets it, then quiet blocks on the same flat grounds the
// groups will have, so nothing changes size or tone when the rows arrive.
Item {
    id: skeleton

    property string title

    Label {
        id: heading
        width: parent.width
        text: skeleton.title
        role: "hero"
        font.pixelSize: 46
        fontSizeMode: Text.HorizontalFit
        minimumPixelSize: 28
        color: Theme.textDisabled
    }

    Skeleton {
        y: heading.height + 14
        width: parent.width * 0.5
        height: 12
    }

    Rectangle {
        y: heading.height + 58
        width: parent.width
        height: Math.max(0, skeleton.height - y)
        radius: Theme.radiusLg
        color: Theme.surface
        clip: true

        Repeater {
            model: Math.min(7, Math.floor(parent.height / 62))

            Item {
                required property int index

                y: 18 + index * 62
                width: parent.width

                Skeleton {
                    x: 16
                    width: 150 + (index * 53) % 110
                    height: 12
                }
                Skeleton {
                    x: 16
                    y: 20
                    width: parent.width * (0.5 + (index * 37 % 30) / 100)
                    height: 10
                }
            }
        }
    }
}
