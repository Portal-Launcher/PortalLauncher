import QtQuick
import Portal

// Thin bar for "how full is it". value is 0 to 1.
Item {
    id: meter

    property real value: 0
    property color tone: Theme.textDim

    implicitHeight: 4
    implicitWidth: 120

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: Theme.hover
    }
    Rectangle {
        width: Math.max(height, Math.min(1, Math.max(0, meter.value)) * parent.width)
        height: parent.height
        radius: height / 2
        color: meter.tone
    }
}
