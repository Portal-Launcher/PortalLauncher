import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "Social.js" as Social

// Play together. One click starts the pack a friend is in and connects to
// the same server; when you only have an invite it installs the pack first.
// The button reports the whole way there: installing, starting, playing.
T.Button {
    id: button

    property var instance: null         // your copy of the pack, if you have it
    property var invite: null           // or your invite to it
    property string friendName
    property string packName
    property string server              // where they are playing, "" when single player or unknown
    // Only the best Join on a screen is violet; the others use the quiet style.
    property bool primary: true

    readonly property color ink: primary ? Theme.accentInk : Theme.text
    readonly property bool installing: invite !== null && invite.state === "installing"
    readonly property LaunchState launch: LaunchState {
        instance: button.instance
    }
    readonly property bool launching: launch.starting
    readonly property bool running: launch.running
    readonly property bool failed: launch.phase === "failed"
    readonly property bool working: installing || launching
    readonly property real progress: installing ? invite.progress : launching ? launch.progress : 0

    text: running ? qsTr("Playing") : launching ? qsTr("Starting") : installing ? qsTr("Installing") : failed ? qsTr("Didn't start") : instance === null ? qsTr("Install and join") : qsTr("Join")
    implicitHeight: 30
    implicitWidth: Math.max(64, row.implicitWidth + 24)
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    scale: down && !working && !running ? Theme.pressScale : 1

    Accessible.role: Accessible.Button
    Accessible.name: working ? qsTr("%1, %2 percent").arg(text).arg(Math.round(progress * 100)) : qsTr("%1 %2").arg(text).arg(friendName)

    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }
    Behavior on implicitWidth {
        NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }

    contentItem: Item {
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 6

            Icon {
                visible: !button.working && !button.running
                name: button.failed ? "circle-alert" : button.instance === null ? "download" : "play"
                size: 14
                color: button.failed ? Theme.danger : button.ink
                anchors.verticalCenter: parent.verticalCenter
            }
            Rectangle {
                visible: button.running
                width: 6
                height: 6
                radius: 3
                color: Theme.positive
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: button.text
                role: "strong"
                font.weight: Font.DemiBold
                color: button.running ? Theme.positive : button.working || button.failed ? Theme.text : button.ink
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                visible: button.working
                text: Math.round(button.progress * 100) + "%"
                role: "small"
                tabular: true
                color: Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }

    background: Rectangle {
        radius: Theme.radius
        color: button.running ? Theme.alpha(Theme.positive, 0.12)
             : button.working || button.failed ? Theme.raised
             : button.primary ? (button.down ? Theme.accentPressed : button.hovered ? Theme.accentHover : Theme.accent)
             : (button.down ? Theme.pressed : button.hovered ? Theme.hover : Theme.raised)
        border.width: button.working || button.failed || !button.primary ? 1 : 0
        border.color: button.failed ? Theme.danger : Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        Rectangle {
            visible: button.working
            width: Math.max(parent.radius * 2, parent.width * button.progress)
            height: parent.height
            radius: parent.radius
            color: Theme.alpha(Theme.accent, 0.28)

            Behavior on width {
                NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.standard }
            }
        }

        FocusRing {
            visible: button.visualFocus
        }
    }

    Tip {
        text: button.running ? qsTr("You are in %1").arg(button.packName)
            : button.working ? (button.installing && button.invite ? button.invite.stage : button.launch.stage)
            : button.failed ? button.launch.sentence
            : button.instance === null && button.invite ? (button.server.length > 0
                ? qsTr("Installs %1, starts it and connects to %2").arg(button.packName).arg(button.server)
                : qsTr("Installs %1, then starts it").arg(button.packName))
            : button.server.length > 0 ? qsTr("Starts %1 and connects to %2").arg(button.packName).arg(button.server)
            : qsTr("Starts %1").arg(button.packName)
        shown: button.hovered && !button.down
    }
}
