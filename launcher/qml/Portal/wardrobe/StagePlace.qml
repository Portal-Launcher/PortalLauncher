import QtQuick
import QtQuick.Effects
import Portal

// Where the figure on a stage stands: an amethyst cave far enough behind it to be out of focus, and under the feet the
// cave's own stone, which is a piece of the same picture. The stone is sharp where the figure stands and is gone where
// the dark of the cave begins, so there is no edge to it. It is as dark in the light look as in the dark one: it is a
// place, not a panel, and what sits on it is drawn for art.
Item {
    id: place

    // Where the feet are, in this item, and the point the figure grows from when it is brought closer.
    property real feet: height * 0.81
    property real middle: height * 0.44
    property real closer: 1

    // Flat stone in the picture, and how much of the picture's height the ground is taken from.
    readonly property point shore: Qt.point(0.3, 0.862)
    readonly property real part: 0.78
    readonly property real tall: Math.max(height / part, width / 2 / shore.x * 9 / 16)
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
            x: Math.min(0, Math.max(place.width - width, place.width / 2 - width * place.shore.x))
            y: Math.min(0, Math.max(place.height - height, place.feet - height * place.shore.y))
            source: place.picture
            sourceSize: Qt.size(1600, 900)
            asynchronous: true
            smooth: true

            // It comes along while the feet are in sight.
            transform: Scale {
                origin.x: place.width / 2 - stone.x
                origin.y: place.middle - stone.y
                xScale: Math.max(1, place.closer)
                yScale: xScale
            }
        }
    }
    Item {
        id: reach
        anchors.fill: parent
        visible: false
        layer.enabled: true

        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.66; color: "transparent" }
                GradientStop { position: 0.84; color: "white" }
            }
        }
    }
    MultiEffect {
        anchors.fill: parent
        source: ground
        maskEnabled: true
        maskSource: reach
        maskThresholdMin: 0.5
        maskSpreadAtMin: 1
        opacity: stone.status === Image.Ready ? 1 : 0

        Behavior on opacity {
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
