import QtQuick
import Portal

// What can be done with everything that is picked, slid up over the bottom of a list.
Item {
    id: bar

    property bool shown: false
    property string text
    default property alias actions: row.data

    signal cleared()

    anchors.horizontalCenter: parent.horizontalCenter
    y: parent.height - (shown ? height + 20 : -12)
    width: strip.implicitWidth + 20
    height: 50
    opacity: shown ? 1 : 0
    visible: opacity > 0

    Accessible.role: Accessible.ToolBar
    Accessible.name: text

    Behavior on y {
        NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }
    Behavior on opacity {
        NumberAnimation { duration: Theme.fast }
    }

    SoftShadow {
        anchors.fill: panel
        offset.y: 12
        radius: panel.radius
        blur: 34
        color: Theme.shadow
    }
    Rectangle {
        id: panel
        anchors.fill: parent
        radius: Theme.radiusLg
        color: Theme.raised
        border.width: 1
        border.color: Theme.lineStrong
    }
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
    }

    Row {
        id: strip
        anchors.centerIn: parent
        spacing: 4

        Label {
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: 8
            rightPadding: 10
            text: bar.text
            role: "strong"
            tabular: true
        }
        Row {
            id: row
            spacing: 4
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 1
            height: 22
            color: Theme.line
        }
        IconButton {
            iconName: "x"
            tip: qsTr("Clear selection")
            onClicked: bar.cleared()
        }
    }
}
