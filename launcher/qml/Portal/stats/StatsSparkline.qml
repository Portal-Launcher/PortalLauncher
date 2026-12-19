import QtQuick
import Portal

// The last few weeks of play in a strip a few pixels high: a tick for each day played, taller for
// more. Days not played are left out, so a quiet instance shows a quiet strip.
Item {
    id: spark

    // Seconds a day, oldest first.
    property var values: []
    property color tone: Theme.series[0]
    property real gap: 1

    readonly property real peak: values.reduce((m, s) => Math.max(m, s), 0)
    readonly property real step: values.length > 0 ? width / values.length : 0
    readonly property bool any: peak >= 60

    implicitHeight: 14
    implicitWidth: values.length * 3

    Accessible.ignored: true

    Rectangle {
        visible: spark.any
        y: parent.height - 1
        width: parent.width
        height: 1
        color: Theme.alpha(spark.tone, 0.25)
    }

    Repeater {
        model: spark.any ? spark.values.length : 0

        Rectangle {
            required property int index
            readonly property real seconds: spark.values[index]
            visible: seconds >= 60
            x: Math.round(index * spark.step)
            width: Math.max(1, Math.round(spark.step - spark.gap))
            height: Math.max(2, Math.round(spark.height * Math.sqrt(seconds / spark.peak)))
            y: spark.height - height
            radius: Math.min(1, width / 2)
            color: index === spark.values.length - 1 ? spark.tone : Theme.alpha(spark.tone, 0.7)
        }
    }
}
