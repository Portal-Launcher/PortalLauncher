import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// The small Play for an instance: the same violet piece as the big one, only square. Pressed it
// goes in and stays in: the portal rises in its place while the game starts, then it is Stop, and
// it comes out again when the game closes. It says for a moment when a start failed.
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
    readonly property bool sunk: launching || running
    readonly property int thickness: extent >= 40 ? Theme.depthLg : extent >= 34 ? Theme.depth : Theme.depthSm

    implicitWidth: extent
    implicitHeight: extent
    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    topPadding: sunk ? 2 : body.travel
    bottomPadding: sunk ? 1 : thickness - topPadding

    Accessible.role: Accessible.Button
    Accessible.name: running ? qsTr("Stop") : launching ? qsTr("Cancel launch") : qsTr("Play")
    Accessible.description: launch.sentence

    onClicked: Library.press(instance)

    background: Item {
        Groove {
            anchors.fill: parent
            visible: control.sunk
            floor: control.hovered ? (control.down ? Theme.pressed : Theme.raised) : Theme.groove

            // Too narrow to fill along, so it fills from the floor up, like water let in.
            Rectangle {
                visible: control.launching
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 1
                width: parent.width
                height: Math.max(3, Math.round((parent.height - 3) * control.launch.progress))
                bottomLeftRadius: Theme.radiusPiece
                bottomRightRadius: Theme.radiusPiece
                color: Theme.portal

                Behavior on height {
                    NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.standard }
                }
                Rectangle {
                    width: parent.width
                    height: 1
                    color: Theme.portalLit
                }
            }
        }
        Block {
            id: body
            anchors.fill: parent
            visible: !control.sunk
            depth: control.thickness
            down: control.down
            face: control.failed ? (control.down ? Theme.pieceDown : control.hovered ? Theme.pieceHover : Theme.piece)
                : control.down ? Theme.portalDown : control.hovered ? Theme.portalHover : Theme.portal
            lit: control.failed ? Theme.pieceLit : Theme.portalLit
            side: control.failed ? Theme.pieceSide : Theme.portalSide
        }
        FocusRing {
            visible: control.visualFocus
            ringRadius: Theme.radiusPiece
        }
    }

    contentItem: Item {
        PlayMark {
            anchors.centerIn: parent
            kind: control.running ? "stop" : control.launching ? "x" : control.failed ? (control.hovered ? "rotate-ccw" : "triangle-alert") : "play"
            size: control.extent >= 40 ? 16 : control.extent >= 34 ? 15 : 13
            color: control.running && control.hovered ? Theme.danger
                 : control.sunk ? Theme.text
                 : control.failed ? (control.hovered ? Theme.text : Theme.danger)
                 : Theme.portalInk
        }
    }

    Tip {
        text: control.running ? qsTr("Stop") : control.launching ? qsTr("%1. Cancel launch").arg(control.launch.stage)
            : control.failed ? control.launch.sentence : qsTr("Play")
        shown: control.hovered && !control.down
        side: "top"
    }
}
