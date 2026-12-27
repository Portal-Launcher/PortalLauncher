import QtQuick
import QtQuick.Effects
import Portal

// Where the figure on a stage stands: an amethyst cave far enough behind it to be out of focus, and under the feet the
// cave's own stone, which is a piece of the same picture. The stone is sharp where the figure stands and is gone where
// the dark of the cave begins, so there is no edge to it. It is as dark in the light look as in the dark one: it is a
// place, not a panel, and what sits on it is drawn for art.
Item {
    id: place

    // Where the figure stands in this item, how much larger than at first it is seen, and from how high up.
    property point feet: Qt.point(width / 2, height * 0.81)
    property real closer: 1
    property real pitch: 9

    // Flat stone in the picture, which is put under the feet and stays there, and how much of the picture's height the
    // ground is taken from.
    readonly property point shore: Qt.point(0.3, 0.875)
    readonly property real part: 0.7
    // It is as large as the figure's own ground would be, and never so small that it ends inside the stage.
    readonly property real tall: Math.max(height / part * closer, (height - feet.y) / (1 - shore.y),
                                          feet.x / shore.x * 9 / 16, (width - feet.x) / (1 - shore.x) * 9 / 16)
    // Ground seen from higher up is seen longer. The picture was taken from low, so from well above it says nothing
    // true any more and gives way to the dark.
    readonly property real longer: Math.max(0.7, Math.min(2, Math.sin(Math.max(1, pitch) * Math.PI / 180) / Math.sin(9 * Math.PI / 180)))
    readonly property real told: Math.max(0, Math.min(1, (44 - pitch) / 22))
    readonly property url picture: Scenes.picture(Scenes.names.indexOf("amethyst-cave"))

    clip: true

    Rectangle {
        anchors.fill: parent
        color: Theme.obsidian
    }
    // The cave: a small picture drawn large.
    Image {
        anchors.fill: parent
        source: place.picture
        sourceSize: Qt.size(320, 180)
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        smooth: true
        opacity: status === Image.Ready ? 0.6 : 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.slow }
        }
    }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, 0.65) }
            GradientStop { position: 0.22; color: Theme.alpha(Theme.obsidian, 0.1) }
            GradientStop { position: 0.5; color: Theme.alpha(Theme.obsidian, 0.2) }
            GradientStop { position: 0.72; color: Theme.alpha(Theme.obsidian, 0.75) }
        }
    }

    // The ground.
    Item {
        id: ground
        anchors.fill: parent
        visible: false
        layer.enabled: true

        Image {
            id: stone
            height: place.tall
            width: height * 16 / 9
            x: place.feet.x - width * place.shore.x
            y: place.feet.y - height * place.shore.y
            source: place.picture
            sourceSize: Qt.size(1600, 900)
            asynchronous: true
            smooth: true

            transform: Scale {
                origin.y: stone.height * place.shore.y
                yScale: place.longer
            }
        }
    }
    // It begins behind the feet and is all there just before them.
    Item {
        id: reach
        readonly property real most: place.height * Math.max(0.6, Math.min(1.6, place.closer)) * place.longer
        anchors.fill: parent
        visible: false
        layer.enabled: true

        Rectangle {
            y: place.feet.y - reach.most * 0.15
            width: parent.width
            height: reach.most * 0.18
            gradient: Gradient {
                GradientStop { position: 0; color: "transparent" }
                GradientStop { position: 1; color: "white" }
            }
        }
        Rectangle {
            y: place.feet.y + reach.most * 0.03
            width: parent.width
            height: Math.max(0, place.height - y)
            color: "white"
        }
    }
    MultiEffect {
        anchors.fill: parent
        source: ground
        maskEnabled: true
        maskSource: reach
        maskThresholdMin: 0.5
        maskSpreadAtMin: 1
        opacity: stone.status === Image.Ready ? place.told : 0

        Behavior on opacity {
            enabled: stone.status !== Image.Ready || place.told === 1
            NumberAnimation { duration: Theme.slow }
        }
    }
    // Darker where the poses are.
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.78; color: Theme.alpha(Theme.obsidian, 0) }
            GradientStop { position: 1; color: Theme.alpha(Theme.obsidian, 0.7) }
        }
    }
}
