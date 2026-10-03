import QtQuick
import Portal

// "In game now 2", "Online 3", "Offline 5". Click to fold the section away.
Item {
    id: header

    property string title
    property int count: 0
    property bool folded: false
    property bool current: false
    property bool live: false

    signal toggled()

    implicitHeight: 40

    Accessible.role: Accessible.Button
    Accessible.name: qsTr("%1, %2").arg(title).arg(count)
    Accessible.description: folded ? qsTr("Collapsed") : qsTr("Expanded")

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        onTapped: header.toggled()
    }

    Row {
        id: row
        x: 10
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 9
        spacing: 8

        Icon {
            name: "chevron-down"
            size: 14
            color: hover.hovered ? Theme.text : Theme.textDim
            rotation: header.folded ? -90 : 0
            anchors.verticalCenter: parent.verticalCenter

            Behavior on rotation {
                NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }
        }
        Rectangle {
            visible: header.live
            width: 6
            height: 6
            radius: 3
            color: Theme.magenta
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            text: header.title
            role: "title"
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            text: header.count
            role: "small"
            tabular: true
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    Rectangle {
        anchors.left: row.right
        anchors.leftMargin: 14
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: row.verticalCenter
        height: 1
        color: Theme.line
    }

    FocusRing {
        anchors.fill: parent
        anchors.topMargin: 6
        anchors.bottomMargin: 2
        anchors.leftMargin: 3
        anchors.rightMargin: 3
        visible: header.current
    }
}
