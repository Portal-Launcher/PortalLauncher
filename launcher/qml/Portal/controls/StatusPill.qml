import QtQuick
import Portal

// Small label that sits on top of artwork: Playing, 3 updates, Shared.
Rectangle {
    id: pill

    property string text
    property color tone: Theme.text
    property string iconName: ""
    property bool pulsing: false

    implicitHeight: 22
    implicitWidth: text.length > 0 ? row.implicitWidth + 16 : 24
    radius: 6
    color: Qt.rgba(0.03, 0.02, 0.06, 0.78)

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 5

        Rectangle {
            visible: pill.pulsing
            width: 6
            height: 6
            radius: 3
            color: pill.tone
            anchors.verticalCenter: parent.verticalCenter

            SequentialAnimation on opacity {
                running: pill.pulsing && pill.visible && !Theme.reduceMotion && !Pace.asleep
                loops: Animation.Infinite
                OpacityAnimator { from: 1; to: 0.35; duration: 900; easing.type: Easing.InOutSine }
                OpacityAnimator { from: 0.35; to: 1; duration: 900; easing.type: Easing.InOutSine }
            }
        }
        Icon {
            visible: pill.iconName.length > 0
            name: pill.iconName
            size: 11
            color: pill.tone
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            visible: pill.text.length > 0
            text: pill.text
            role: "meta"
            color: pill.tone
            anchors.verticalCenter: parent.verticalCenter
        }
    }
}
