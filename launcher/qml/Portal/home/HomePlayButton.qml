import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// The big Play on the hero. While the game starts it says what is happening
// and how far along it is, and a click cancels. While the game runs it is Stop.
T.Button {
    id: control

    property var instance: null

    readonly property bool launching: instance !== null && instance.launching
    readonly property bool running: instance !== null && instance.running
    readonly property bool busy: launching || running
    readonly property bool hot: hovered || visualFocus
    readonly property color plate: Qt.rgba(0, 0, 0, 0.66)
    readonly property color ink: running ? (hot ? "#000000" : "#ffffff") : launching ? "#ffffff" : Theme.accentInk

    implicitWidth: 208
    implicitHeight: 48
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    scale: down ? 0.98 : 1

    Accessible.role: Accessible.Button
    Accessible.name: running ? qsTr("Stop") : launching ? qsTr("Cancel launch") : qsTr("Play")
    Accessible.description: launching && instance ? instance.stage : ""
    Accessible.onPressAction: clicked()

    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    onClicked: {
        if (!instance)
            return
        if (busy)
            Library.stop(instance)
        else
            Library.launch(instance)
    }
    Keys.onReturnPressed: clicked()
    Keys.onEnterPressed: clicked()

    background: Rectangle {
        radius: Theme.radius
        color: control.running ? (control.hot ? Theme.danger : control.plate)
             : control.launching ? control.plate
             : control.down ? Theme.accentPressed : control.hovered ? Theme.accentHover : Theme.accent
        border.width: control.busy ? 1 : 0
        border.color: Qt.rgba(1, 1, 1, 0.18)

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        Rectangle {
            visible: control.launching
            x: 14
            y: parent.height - 9
            width: parent.width - 28
            height: 3
            radius: 1.5
            color: Qt.rgba(1, 1, 1, 0.16)

            Rectangle {
                width: parent.width * (control.instance ? Math.max(0, Math.min(1, control.instance.progress)) : 0)
                height: parent.height
                radius: 1.5
                color: Theme.accent

                Behavior on width {
                    NumberAnimation { duration: Theme.fast }
                }
            }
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

            Icon {
                name: control.running ? "square" : control.launching ? "x" : "play"
                size: control.busy ? 15 : 18
                color: control.ink
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: control.running ? qsTr("Stop") : control.launching ? qsTr("Cancel") : qsTr("Play")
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
                text: control.instance ? control.instance.stage : ""
                role: "strong"
                color: "#ffffff"
            }
            Label {
                id: percent
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("%1%").arg(Math.round((control.instance ? control.instance.progress : 0) * 100))
                role: "small"
                tabular: true
                color: Qt.rgba(1, 1, 1, 0.7)
            }
        }
    }
}
