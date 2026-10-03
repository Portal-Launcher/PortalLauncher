import QtQuick
import Portal

// Stands in for a section that is still being built: its real title, then
// quiet blocks where the cards will be.
Item {
    id: skeleton

    property string title

    Label {
        id: heading
        width: parent.width
        text: skeleton.title
        role: "heading"
    }

    Rectangle {
        y: heading.height + 54
        width: parent.width
        height: Math.max(0, skeleton.height - y)
        radius: Theme.radiusLg
        color: Theme.surface
        border.width: 1
        border.color: Theme.line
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

    Skeleton {
        y: heading.height + 12
        width: parent.width * 0.5
        height: 12
    }
}
