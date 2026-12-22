import QtQuick
import QtQuick.Shapes
import QtQuick.Templates as T
import Portal
import Portal.Backend

// Round play control for an instance. Shows launch progress as a ring, turns
// into Stop while the game is running, and says for a moment when a start failed.
T.Button {
    id: control

    property var instance: null
    property int extent: 40
    // True when the button sits on top of cover art rather than on a surface.
    property bool onArt: false

    readonly property LaunchState launch: LaunchState {
        instance: control.instance
    }
    readonly property bool launching: launch.starting
    readonly property bool running: launch.running
    readonly property bool failed: launch.phase === "failed"
    // The press that started a launch is not also the one that cancels it.
    property double pressedAt: 0

    implicitWidth: extent
    implicitHeight: extent
    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    scale: down ? Theme.pressScaleSmall : 1

    Accessible.role: Accessible.Button
    Accessible.name: running ? qsTr("Stop") : launching ? qsTr("Cancel launch") : qsTr("Play")
    Accessible.description: launch.sentence

    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    onClicked: {
        if (!instance)
            return
        if (running || launching) {
            if (Date.now() - pressedAt > 600)
                Library.stop(instance)
            return
        }
        pressedAt = Date.now()
        Library.launch(instance)
    }

    background: Rectangle {
        radius: width / 2
        // A dark disc on artwork, a plate that shows on the page elsewhere.
        readonly property color idle: control.onArt ? Theme.artTag : Theme.pressed
        color: control.running ? (control.hovered ? Theme.danger : idle)
             : control.launching || (control.failed && !control.hovered) ? idle
             : control.down ? Theme.accentPressed : control.hovered ? Theme.accentHover : Theme.accent
        border.width: control.failed && !control.hovered ? 1.5 : 0
        border.color: Theme.danger

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
    }

    contentItem: Item {
        // Stop is a solid square, so it is never taken for a box to tick.
        Rectangle {
            anchors.centerIn: parent
            visible: control.running
            width: 12
            height: 12
            radius: 2.5
            color: control.hovered ? Theme.dangerInk : control.onArt ? Theme.onArt : Theme.text
        }
        Icon {
            anchors.centerIn: parent
            visible: !control.running
            anchors.horizontalCenterOffset: control.running || control.launching || control.failed ? 0 : 1
            name: control.launching ? "x" : control.failed ? (control.hovered ? "rotate-ccw" : "triangle-alert") : "play"
            size: control.running || control.launching || control.failed ? 14 : 17
            color: control.launching ? (control.onArt || Theme.dark ? Theme.onArt : Theme.text)
                 : control.failed && !control.hovered ? Theme.danger
                 : Theme.accentInk
        }

        Shape {
            anchors.fill: parent
            visible: control.launching
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                strokeColor: Theme.accent
                strokeWidth: 3
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap

                PathAngleArc {
                    centerX: control.extent / 2
                    centerY: control.extent / 2
                    radiusX: control.extent / 2 - 1.5
                    radiusY: radiusX
                    startAngle: -90
                    // Before anything is measured a short arc stands for "under way".
                    sweepAngle: Math.max(18, 360 * control.launch.progress)
                }
            }
        }
    }

    Tip {
        text: control.running ? qsTr("Stop") : control.launching ? qsTr("%1. Cancel launch").arg(control.launch.stage)
            : control.failed ? control.launch.sentence : qsTr("Play")
        shown: control.hovered && !control.down
        side: "top"
    }
}
