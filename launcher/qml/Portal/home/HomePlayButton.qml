import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// The big Play on the hero. While the game starts it says what is happening
// and how far along it is, and a click cancels. While the game runs it says so,
// and turns into Stop under the pointer. A start that fails says it for a moment.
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
    // The press that started a launch is not also the one that cancels it: a double
    // click, or a second click a moment later, counts as the first one.
    property double pressedAt: 0
    readonly property color ink: running ? (hot ? Theme.dangerInk : Theme.onArt) : launching || failed ? Theme.onArt : Theme.accentInk

    implicitWidth: 208
    implicitHeight: 48
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    scale: down ? Theme.pressScale : 1

    Accessible.role: Accessible.Button
    Accessible.name: running ? qsTr("Stop") : launching ? qsTr("Cancel launch") : qsTr("Play")
    Accessible.description: launch.sentence
    Accessible.onPressAction: clicked()

    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    onClicked: {
        if (!instance)
            return
        if (busy) {
            if (Date.now() - pressedAt > 600)
                Library.stop(instance)
            return
        }
        pressedAt = Date.now()
        Library.launch(instance)
    }
    Keys.onReturnPressed: event => {
        if (!event.isAutoRepeat)
            clicked()
    }
    Keys.onEnterPressed: event => {
        if (!event.isAutoRepeat)
            clicked()
    }

    background: Rectangle {
        radius: Theme.radius
        color: control.running ? (control.hot ? Theme.danger : Theme.artTag)
             : control.launching || control.failed ? Theme.artTag
             : control.down ? Theme.accentPressed : control.hovered ? Theme.accentHover : Theme.accent
        border.width: control.busy || control.failed ? 1 : 0
        border.color: control.failed ? Theme.danger : Theme.onArtLine

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        LaunchLine {
            x: 14
            y: parent.height - 9
            width: parent.width - 28
            height: 3
            instance: control.instance
        }

        FocusRing {
            visible: control.visualFocus
        }
    }

    contentItem: Item {
        Row {
            anchors.centerIn: parent
            visible: !control.launching || control.hot
            spacing: 9

            Rectangle {
                visible: control.running && !control.hot
                width: 8
                height: 8
                radius: 4
                color: Theme.positive
                anchors.verticalCenter: parent.verticalCenter
            }
            Icon {
                visible: !(control.running && !control.hot)
                name: control.running ? "square" : control.launching ? "x" : control.failed ? (control.hot ? "rotate-ccw" : "circle-alert") : control.launch.blocked ? "log-in" : "play"
                size: control.busy ? 15 : 18
                color: control.failed && !control.hot ? Theme.danger : control.ink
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
        Item {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            anchors.bottomMargin: 6
            visible: control.launching && !control.hot

            Label {
                anchors.left: parent.left
                anchors.right: percent.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                text: control.launch.stage
                role: "strong"
                color: Theme.onArt
            }
            Label {
                id: percent
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                text: control.launch.percent
                role: "small"
                tabular: true
                color: Theme.onArtMuted
            }
        }
    }

    Tip {
        text: control.failed || control.launch.blocked ? control.launch.sentence : ""
        shown: (control.hovered || control.visualFocus) && !control.down
        side: "top"
    }
}
