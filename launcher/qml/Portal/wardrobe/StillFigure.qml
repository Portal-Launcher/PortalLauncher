import QtQuick
import Portal
import Portal.Skin

// A skin as a picture, drawn once by the same renderer the stage uses, instead
// of a live 3D view of its own. A flat figure fills in until the picture is
// ready. Turning it (on hover) fades through a few more pictures of the same
// figure at other angles; those are only asked for the first time it is needed.
Item {
    id: still

    property url file
    property url cape
    property bool slim: false
    property bool shadow: true
    property real yaw: 24
    property real pitch: 7
    property real turnedYaw: yaw      // where turning ends; the same as yaw means it does not turn
    property bool turned: false
    property int steps: 5             // pictures after the first, up to the turned one
    property color shadowColor: Qt.rgba(0, 0, 0, Theme.dark ? 0.55 : 0.3)
    property color mannequin: Theme.hover

    readonly property int pixelWidth: Math.round(width)
    readonly property int pixelHeight: Math.round(height)
    readonly property bool sized: pixelWidth > 0 && pixelHeight > 0
    readonly property bool ready: rest.status === Image.Ready
    property real turn: turned ? 1 : 0
    property bool wanted: false

    onTurnedChanged: {
        if (turned)
            wanted = true
    }

    Behavior on turn {
        NumberAnimation { duration: Theme.slow * 1.6; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }

    function pictureAt(step) {
        return SkinStills.url({
            file: still.file,
            cape: still.cape,
            slim: still.slim,
            width: still.pixelWidth,
            height: still.pixelHeight,
            yaw: still.yaw + (still.turnedYaw - still.yaw) * step / Math.max(1, still.steps),
            pitch: still.pitch,
            shadow: still.shadow,
            shadowColor: still.shadowColor
        })
    }

    Image {
        anchors.fill: parent
        visible: rest.opacity < 1
        asynchronous: true
        sourceSize: Qt.size(still.pixelWidth, still.pixelHeight)
        source: still.sized ? SkinStills.url({
                                  mannequin: still.mannequin,
                                  slim: still.slim,
                                  width: still.pixelWidth,
                                  height: still.pixelHeight,
                                  yaw: still.yaw,
                                  pitch: still.pitch,
                                  shadow: still.shadow,
                                  shadowColor: still.shadowColor
                              }) : ""
    }

    Image {
        id: rest
        anchors.fill: parent
        asynchronous: true
        sourceSize: Qt.size(still.pixelWidth, still.pixelHeight)
        source: still.sized && still.file.toString().length > 0 ? still.pictureAt(0) : ""
        opacity: status === Image.Ready ? 1 : 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.fast }
        }
    }

    Loader {
        anchors.fill: parent
        active: still.wanted && still.sized && still.turnedYaw !== still.yaw
        sourceComponent: Item {
            Repeater {
                model: still.steps

                Image {
                    required property int index

                    anchors.fill: parent
                    asynchronous: true
                    sourceSize: Qt.size(still.pixelWidth, still.pixelHeight)
                    source: still.file.toString().length > 0 ? still.pictureAt(index + 1) : ""
                    // Each picture fades in over the one before it, so the figure seems to turn.
                    opacity: Math.max(0, Math.min(1, still.turn * still.steps - index))
                    visible: opacity > 0 && status === Image.Ready
                }
            }
        }
    }
}
