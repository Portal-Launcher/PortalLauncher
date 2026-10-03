import QtQuick
import QtQuick.Shapes
import QtQuick.Templates as T
import Portal
import Portal.Backend

// Round play control for an instance. Shows launch progress as a ring and
// turns into Stop while the game is running.
T.Button {
    id: control

    property var instance: null
    property int extent: 40
    // True when the button sits on top of cover art rather than on a surface.
    property bool onArt: false

    readonly property bool launching: instance !== null && instance.launching
    readonly property bool running: instance !== null && instance.running

    implicitWidth: extent
    implicitHeight: extent
    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    scale: down ? 0.92 : hovered ? 1.06 : 1

    Accessible.role: Accessible.Button
    Accessible.name: running ? qsTr("Stop") : launching ? qsTr("Launching") : qsTr("Play")

    Behavior on scale {
        NumberAnimation { duration: Theme.fast; easing.type: Easing.OutBack; easing.overshoot: 2 }
    }

    onClicked: {
        if (!instance)
            return
        if (running || launching)
            Library.stop(instance)
        else
            Library.launch(instance)
    }

    background: Rectangle {
        radius: width / 2
        // On artwork the dark disc reads in both themes; on a plain light surface it would be a hole.
        readonly property color idle: control.onArt || Theme.dark ? Qt.rgba(0.03, 0.02, 0.06, 0.82) : Theme.pressed
        color: control.running ? (control.hovered ? Theme.danger : idle) : control.launching ? idle : control.hovered ? Theme.accentHover : Theme.accent

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
    }

    contentItem: Item {
        Icon {
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: control.running || control.launching ? 0 : 1
            name: control.running ? "square" : control.launching ? "x" : "play"
            size: control.running || control.launching ? 14 : 17
            color: control.running ? (control.hovered ? "#1a0509" : Theme.positive) : control.launching ? (control.onArt || Theme.dark ? "#ffffff" : Theme.text) : Theme.accentInk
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
                    sweepAngle: 360 * (control.instance ? control.instance.progress : 0)
                }
            }
        }
    }

    Tip {
        text: control.running ? qsTr("Stop") : control.launching ? qsTr("Cancel launch") : qsTr("Play")
        shown: control.hovered && !control.down
        side: "top"
    }
}
