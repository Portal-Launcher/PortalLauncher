import QtQuick
import Portal

// The place a setup step stands in: one of Portal's own scenes behind the whole window, sunk into the
// ground on the side the step's words are on. It changes from step to step, never while one is read.
Item {
    id: backdrop

    // The name of a scene, or nothing for the plain ground.
    property string scene: ""
    // A step as wide as the window's column has its panels across the picture: it is clear above them, beside the
    // title, and sinks into the ground from there down.
    property bool wide: false
    // Two pictures take turns, so one is never pulled away before the next is there.
    property bool second: false

    property string placed: ""
    readonly property bool landed: (second ? other : first).status === Image.Ready

    onSceneChanged: turn()
    Component.onCompleted: turn()

    function turn() {
        if (scene.length === 0 || scene === placed)
            return
        placed = scene
        const next = second ? first : other
        next.source = Scenes.picture(Scenes.names.indexOf(scene))
        second = !second
    }

    component View: Image {
        property bool current: false
        readonly property bool shown: backdrop.scene.length > 0 && status === Image.Ready && (current || !backdrop.landed)

        anchors.fill: parent
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        cache: false
        sourceSize: Qt.size(1600, 900)
        visible: opacity > 0
        opacity: shown ? 1 : 0
        // The picture of a step that is over is let go once it has faded.
        onOpacityChanged: if (opacity === 0 && !current) source = ""

        Behavior on opacity {
            NumberAnimation { duration: Theme.slow * 2 }
        }
    }

    View {
        id: first
        current: !backdrop.second
    }
    View {
        id: other
        current: backdrop.second
    }

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Theme.alpha(Theme.sunken, 0.95) }
            GradientStop { position: 0.54; color: Theme.alpha(Theme.sunken, 0.86) }
            GradientStop { position: 1; color: Theme.alpha(Theme.sunken, 0.12) }
        }
    }
    // The strip at the top and the buttons at the foot stand on the ground too.
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.alpha(Theme.sunken, 0.9) }
            GradientStop { position: 0.16; color: Theme.alpha(Theme.sunken, 0) }
            GradientStop { position: backdrop.wide ? 0.32 : 0.72; color: Theme.alpha(Theme.sunken, 0) }
            GradientStop { position: backdrop.wide ? 0.62 : 0.86; color: Theme.alpha(Theme.sunken, backdrop.wide ? 0.72 : 0.47) }
            GradientStop { position: 1; color: Theme.alpha(Theme.sunken, 0.94) }
        }
    }
}
