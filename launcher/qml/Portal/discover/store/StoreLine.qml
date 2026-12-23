import QtQuick
import Portal

// Seven days of growth, one bar a day, the newest at the right: the proof of what is said beside it.
// Days from before it was counted are left out rather than drawn as days when nobody came.
Row {
    id: line

    property var days: []
    property color ink: Theme.accent
    property real barWidth: 5
    readonly property var counted: days ? days.slice(Math.max(0, days.findIndex(n => n > 0))) : []
    readonly property real peak: Math.max(1, ...counted)

    spacing: 3
    height: 26
    visible: counted.length > 1
    Accessible.ignored: true

    Repeater {
        model: line.counted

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
                color: Theme.alpha(line.ink, 0.45 + 0.55 * (parent.index + 1) / line.counted.length)
            }
        }
    }
}
