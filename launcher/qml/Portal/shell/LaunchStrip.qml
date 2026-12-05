import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// The launch, said in the top bar for as long as it lasts: what is starting and
// how far along it is, then that it is playing, or that it did not start. It
// sits in the message lane, under any message that comes, and opens the
// instance when clicked.
T.AbstractButton {
    id: strip

    signal openInstance(var instance)

    // The start under way, else a game that is up. Once neither is left, the last one
    // stays long enough to say how it ended.
    readonly property var live: {
        const list = Library.running
        for (let i = 0; i < list.length; i++) {
            if (list[i].launching)
                return list[i]
        }
        return list.length > 0 ? list[0] : null
    }
    property var held: null
    onLiveChanged: if (live !== null) held = live

    readonly property LaunchState launch: LaunchState {
        instance: strip.held
    }
    readonly property bool active: held !== null && launch.phase !== "idle"

    hoverEnabled: true
    focusPolicy: active ? Qt.StrongFocus : Qt.NoFocus
    enabled: active
    visible: opacity > 0
    opacity: active ? 1 : 0
    // What the words take, measured from their own sizes so nothing here depends on the row.
    readonly property real room: Math.min(width, 560) - 24 - 7 - word.implicitWidth - percent.implicitWidth - 40
    readonly property real used: 7 + word.implicitWidth + name.width + (tail.visible ? tail.width : 0) + (percent.visible ? percent.implicitWidth : 0) + 40

    Accessible.role: Accessible.Button
    Accessible.name: held ? qsTr("%1, %2").arg(held.name).arg(launch.word) : ""
    Accessible.description: launch.phase === "failed" ? launch.sentence : qsTr("Opens the instance")

    Behavior on opacity {
        NumberAnimation { duration: Theme.normal }
    }

    onClicked: if (held) strip.openInstance(held)

    background: Rectangle {
        width: Math.min(strip.width, strip.used + 24)
        radius: Theme.radius
        color: strip.down ? Theme.pressed : strip.hovered ? Theme.hover : "transparent"

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
        FocusRing {
            visible: strip.visualFocus
        }
    }

    contentItem: Item {
        HoverHandler {
            cursorShape: Qt.PointingHandCursor
        }

        Row {
            id: row
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

            Rectangle {
                width: 7
                height: 7
                radius: 3.5
                color: strip.launch.tone
                anchors.verticalCenter: parent.verticalCenter

                Behavior on color {
                    ColorAnimation { duration: Theme.fast }
                }
            }
            Label {
                id: word
                text: strip.launch.word
                role: "meta"
                color: strip.launch.phase === "failed" ? Theme.danger : strip.launch.phase === "running" ? Theme.positive : Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                id: name
                width: Math.min(implicitWidth, Math.max(60, strip.room * 0.5), Math.max(60, strip.room - tail.implicitWidth))
                text: strip.held ? strip.held.name : ""
                role: "strong"
                font.weight: Font.DemiBold
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                id: tail
                readonly property string said: strip.launch.phase === "starting" ? strip.launch.stage
                                              : strip.launch.phase === "failed" ? strip.launch.reason : ""
                visible: said.length > 0
                width: Math.min(implicitWidth, Math.max(0, strip.room - name.width))
                text: said
                role: "small"
                color: Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                id: percent
                visible: text.length > 0
                text: strip.launch.percent
                role: "meta"
                tabular: true
                color: Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        LaunchLine {
            x: 12
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 6
            width: Math.min(strip.width, strip.used + 24) - 24
            height: 2
            instance: strip.held
        }
    }
}
