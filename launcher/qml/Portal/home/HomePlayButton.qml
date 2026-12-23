import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// The big Play on the hero: a piece cut from the portal. Pressed it goes into the page and stays in,
// and the portal fills the place it went into while the game starts; it says what is happening and
// how far along it is, and a press cancels. While the game runs it is still in, says so, and offers
// Stop. When the game closes it comes back out. A start that fails says it for a moment.
T.Button {
    id: control

    property var instance: null

    readonly property LaunchState launch: LaunchState {
        instance: control.instance
    }
    readonly property bool launching: launch.starting
    readonly property bool running: launch.running
    readonly property bool busy: launch.busy
    readonly property bool failed: launch.phase === "failed"
    readonly property bool hot: hovered || visualFocus
    // In the page, not standing out of it.
    readonly property bool sunk: busy
    readonly property color ink: running && hot ? Theme.danger : sunk ? Theme.text : failed ? (hot ? Theme.text : Theme.danger) : Theme.portalInk

    // What its words need, for a language with longer ones.
    readonly property real needed: Math.ceil(says.implicitWidth) + 48

    implicitWidth: Math.max(208, needed)
    implicitHeight: 48
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    topPadding: sunk ? 2 : body.travel
    bottomPadding: sunk ? 1 : Theme.depthLg - topPadding

    Accessible.role: Accessible.Button
    Accessible.name: running ? qsTr("Stop") : launching ? qsTr("Cancel launch") : qsTr("Play")
    Accessible.description: launch.sentence
    Accessible.onPressAction: clicked()

    onClicked: Library.press(instance)
    Keys.onReturnPressed: event => {
        if (!event.isAutoRepeat)
            clicked()
    }
    Keys.onEnterPressed: event => {
        if (!event.isAutoRepeat)
            clicked()
    }

    background: Item {
        Groove {
            anchors.fill: parent
            visible: control.sunk
            floor: control.hot ? (control.down ? Theme.pressed : Theme.raised) : Theme.groove
            fill: control.launching && !control.hot ? control.launch.progress : 0
        }
        Block {
            id: body
            anchors.fill: parent
            visible: !control.sunk
            depth: Theme.depthLg
            down: control.down
            face: control.failed ? (control.down ? Theme.pieceDown : control.hovered ? Theme.pieceHover : Theme.piece)
                : control.down ? Theme.portalDown : control.hovered ? Theme.portalHover : Theme.portal
            lit: control.failed ? Theme.pieceLit : Theme.portalLit
            side: control.failed ? Theme.pieceSide : Theme.portalSide
        }
        // Before there is anything to measure a short piece runs along the floor of the groove.
        LaunchLine {
            visible: control.launching && !control.launch.measured
            x: 1
            y: parent.height - 4
            width: parent.width - 2
            height: 3
            instance: control.instance
        }
        FocusRing {
            visible: control.visualFocus
            ringRadius: Theme.radiusPiece
        }
    }

    contentItem: Item {
        Row {
            id: says
            anchors.centerIn: parent
            visible: !control.launching || control.hot
            spacing: 10

            PlayMark {
                visible: !(control.running && !control.hot)
                kind: control.running ? "stop" : control.launching ? "x" : control.failed ? (control.hot ? "rotate-ccw" : "triangle-alert") : control.launch.blocked ? "log-in" : "play"
                size: 16
                color: control.ink
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: control.running ? (control.hot ? qsTr("Stop") : qsTr("Playing"))
                    : control.launching ? qsTr("Cancel")
                    : control.failed ? (control.hot ? qsTr("Try again") : qsTr("Didn't start"))
                    : control.launch.word
                role: "title"
                color: control.ink
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        // What the launch is doing, until the pointer or focus asks for Cancel.
        LaunchWords {
            anchors.fill: parent
            visible: control.launching && !control.hot
            launch: control.launch
            filled: control.launch.progress > 0 ? width * control.launch.progress : 0
        }
    }

    Tip {
        text: control.failed || control.launch.blocked ? control.launch.sentence : ""
        shown: (control.hovered || control.visualFocus) && !control.down
        side: "top"
    }
}
