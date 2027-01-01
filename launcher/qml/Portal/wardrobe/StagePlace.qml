import QtQuick
import Portal

// What is behind the figure on a stage: an amethyst cave, far enough away to be out of focus. It stays where it is when
// the figure is turned. It is as dark in the light look as in the dark one: it is a place, not a panel, and what sits on
// it is drawn for art.
Item {
    id: place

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

    // Darker where the poses are.
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.78; color: Theme.alpha(Theme.obsidian, 0) }
            GradientStop { position: 1; color: Theme.alpha(Theme.obsidian, 0.7) }
        }
    }
}
