import QtQuick
import Portal

// Where the figure on a stage stands: the amethyst cave, moved so that the flat stone of its shore is right
// under the feet. The picture brings the ground, so the figure's own shadow is all that is laid on it. It is as
// dark in the light look as in the dark one: it is a place, not a panel, and what sits on it is drawn for art.
Item {
    id: place

    // Where the feet are, in this item, and the point the figure grows from when it is brought closer.
    property real feet: height * 0.81
    property real middle: height * 0.44
    property real closer: 1

    // Flat stone in the picture, and how much of the picture's height is shown.
    readonly property point shore: Qt.point(0.3, 0.862)
    readonly property real part: 0.78
    readonly property real tall: Math.max(height / part, width / 2 / shore.x * 9 / 16)

    clip: true

    Rectangle {
        anchors.fill: parent
        color: Theme.accentInk
    }
    Image {
        id: scenery
        height: place.tall
        width: height * 16 / 9
        x: Math.min(0, Math.max(place.width - width, place.width / 2 - width * place.shore.x))
        y: Math.min(0, Math.max(place.height - height, place.feet - height * place.shore.y))
        source: Scenes.picture(Scenes.names.indexOf("amethyst-cave"))
        sourceSize: Qt.size(1600, 900)
        asynchronous: true
        smooth: true
        opacity: status === Image.Ready ? 1 : 0

        // The ground comes along while the feet are in sight. Closer than that only the face and the cave behind
        // it are left, and what is further away grows slower.
        transform: Scale {
            readonly property real by: Math.max(1, place.closer)
            origin.x: place.width / 2 - scenery.x
            origin.y: place.middle - scenery.y
            xScale: by <= 1.5 ? by : 1.5 * Math.pow(by / 1.5, 0.35)
            yScale: xScale
        }

        Behavior on opacity {
            NumberAnimation { duration: Theme.slow }
        }
    }
    // Quieter than the figure, and darker where the tools at the top and the poses at the bottom are.
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, 0.6) }
            GradientStop { position: 0.2; color: Theme.alpha(Theme.obsidian, 0.3) }
            GradientStop { position: 0.75; color: Theme.alpha(Theme.obsidian, 0.15) }
            GradientStop { position: 1; color: Theme.alpha(Theme.obsidian, 0.75) }
        }
    }
}
