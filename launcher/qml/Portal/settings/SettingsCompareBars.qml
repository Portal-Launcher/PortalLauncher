import QtQuick
import Portal
import "SettingsText.js" as SettingsText

// Benchmark results as pairs of bars: without the boost and with it, one small
// chart per measure, each on its own scale. Numbers are whatever was measured;
// a measure that got worse is shown the same plain way as one that got better.
Grid {
    id: bars

    // { before: { startup, fps, low, memoryMb }, after: { ... } }
    property var result: null

    readonly property var measures: result ? [
        { key: "startup", title: qsTr("Time to the title screen"), before: result.before.startup, after: result.after.startup, lowerIsBetter: true,
          show: v => qsTr("%1 s").arg(SettingsText.number(v, 1)), better: qsTr("%1% quicker"), worse: qsTr("%1% slower") },
        { key: "fps", title: qsTr("Average frames per second"), before: result.before.fps, after: result.after.fps, lowerIsBetter: false,
          show: v => SettingsText.number(v, 0), better: qsTr("%1% more"), worse: qsTr("%1% fewer") },
        { key: "low", title: qsTr("Frames per second in the worst moments"), before: result.before.low, after: result.after.low, lowerIsBetter: false,
          show: v => SettingsText.number(v, 0), better: qsTr("%1% more"), worse: qsTr("%1% fewer") },
        { key: "memory", title: qsTr("Memory in use"), before: result.before.memoryMb, after: result.after.memoryMb, lowerIsBetter: true,
          show: v => SettingsText.memory(v), better: qsTr("%1% less"), worse: qsTr("%1% more") }
    ] : []

    width: parent ? parent.width : 0
    columns: width >= 520 ? 2 : 1
    columnSpacing: 28
    rowSpacing: 18

    Repeater {
        model: bars.measures

        Column {
            id: measure

            required property var modelData

            readonly property real peak: Math.max(modelData.before, modelData.after)
            readonly property real change: modelData.before > 0 ? Math.abs(modelData.after - modelData.before) / modelData.before * 100 : 0
            readonly property bool improved: modelData.lowerIsBetter ? modelData.after < modelData.before : modelData.after > modelData.before
            readonly property string verdict: change < 0.5 ? qsTr("No real difference") : (improved ? modelData.better : modelData.worse).arg(SettingsText.number(change, 0))

            width: Math.floor((bars.width - (bars.columns - 1) * bars.columnSpacing) / bars.columns)
            spacing: 7

            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("%1: %2 without the boost, %3 with it. %4.").arg(modelData.title).arg(modelData.show(modelData.before)).arg(modelData.show(modelData.after)).arg(verdict)

            Item {
                width: parent.width
                height: 18

                Label {
                    width: parent.width - verdictLabel.width - 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: measure.modelData.title
                    role: "strong"
                }
                Label {
                    id: verdictLabel
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    text: measure.verdict
                    role: "small"
                    font.weight: Font.Medium
                    color: measure.improved && measure.change >= 0.5 ? Theme.text : Theme.textMuted
                }
            }

            Repeater {
                model: [
                    { name: qsTr("Without boost"), value: measure.modelData.before, boosted: false },
                    { name: qsTr("With boost"), value: measure.modelData.after, boosted: true }
                ]

                Item {
                    id: line

                    required property var modelData

                    width: measure.width
                    height: 16

                    Label {
                        id: lineName
                        width: 92
                        anchors.verticalCenter: parent.verticalCenter
                        text: line.modelData.name
                        role: "small"
                        color: Theme.textMuted
                    }
                    Rectangle {
                        id: bar
                        x: lineName.width
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.max(4, (parent.width - lineName.width - 64) * (measure.peak > 0 ? line.modelData.value / measure.peak : 0))
                        height: 8
                        topLeftRadius: 1
                        bottomLeftRadius: 1
                        topRightRadius: 4
                        bottomRightRadius: 4
                        color: line.modelData.boosted ? Theme.accent : Theme.textDim

                        Behavior on width {
                            NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                        }
                    }
                    Label {
                        anchors.left: bar.right
                        anchors.leftMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: measure.modelData.show(line.modelData.value)
                        role: "small"
                        tabular: true
                        font.weight: line.modelData.boosted ? Font.Medium : Font.Normal
                        color: line.modelData.boosted ? Theme.text : Theme.textMuted
                    }
                }
            }
        }
    }
}
