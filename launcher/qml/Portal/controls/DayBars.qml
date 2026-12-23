import QtQuick
import Portal

// The last days as small bars, one a day, the newest at the right: the proof of what is said beside it.
Row {
    id: line

    property var days: []
    property color ink: Theme.accent
    property real barWidth: 5
    readonly property real peak: days && days.length > 0 ? Math.max(1, ...days) : 1

    spacing: 3
    height: 26
    visible: days !== undefined && days !== null && days.length > 1
    Accessible.ignored: true

    Repeater {
        model: line.visible ? line.days : []

        Item {
            required property var modelData
            required property int index
            width: line.barWidth
            height: line.height

            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: Math.max(3, Math.round(parent.height * parent.modelData / line.peak))
                radius: 1.5
                color: Theme.alpha(line.ink, 0.45 + 0.55 * (parent.index + 1) / line.days.length)
            }
        }
    }
}
