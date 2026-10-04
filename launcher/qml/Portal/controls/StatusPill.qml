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
            id: dot

            // Two seconds around in eighteen steps. The dot only changes when the step
            // does, so the window draws ten times a second for it, not every refresh.
            property int beat: 0

            visible: pill.pulsing
            width: 6
            height: 6
            radius: 3
            color: pill.tone
            opacity: 0.35 + 0.65 * (0.5 + 0.5 * Math.cos(beat / 18 * 2 * Math.PI))
            anchors.verticalCenter: parent.verticalCenter

            NumberAnimation on beat {
                running: pill.pulsing && pill.visible && !Theme.reduceMotion && !Pace.asleep
                from: 0
                to: 18
                duration: 1800
                loops: Animation.Infinite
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
