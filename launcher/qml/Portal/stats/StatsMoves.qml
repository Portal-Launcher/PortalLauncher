import QtQuick
import Portal
import "StatsWords.js" as Words

// Getting around: one bar split by the ways of moving, then each way with its distance.
Item {
    id: moves

    // [{ way, cm }], biggest first
    property var ways: []
    property var modNames: ({})

    readonly property real total: ways.reduce((s, w) => s + w.cm, 0)
    // The five biggest in one hue, lighter as they get smaller, the rest put together: the series colors
    // stand for instances on the statistics page, so ways of moving do not borrow them.
    readonly property var shown: {
        const tones = [1, 0.74, 0.54, 0.38, 0.26]
        const out = ways.slice(0, 5).map((w, i) => ({ way: w.way, cm: w.cm, color: Theme.alpha(Theme.accent, tones[i]), label: Words.wayLabel(w.way, modNames), icon: Words.wayIcon(w.way) }))
        const rest = ways.slice(5).reduce((s, w) => s + w.cm, 0)
        if (rest > 0)
            out.push({ way: "", cm: rest, color: Theme.alpha(Theme.textDim, 0.6), label: qsTr("Other ways"), icon: "route" })
        return out
    }
    readonly property int columns: width >= 520 ? 2 : 1

    implicitHeight: total > 0 ? bar.height + 16 + Math.ceil(shown.length / columns) * 30 : 0

    Accessible.role: Accessible.Chart
    Accessible.name: qsTr("Distance by way of moving")
    Accessible.description: shown.map(w => qsTr("%1 %2").arg(w.label).arg(Words.distance(w.cm))).join(", ")

    Row {
        id: bar
        width: parent.width
        height: 10
        spacing: 2

        Repeater {
            model: moves.shown

            Rectangle {
                required property var modelData
                required property int index
                width: Math.max(2, (bar.width - (moves.shown.length - 1) * 2) * modelData.cm / Math.max(1, moves.total))
                height: bar.height
                color: modelData.color
                topLeftRadius: index === 0 ? 5 : 0
                bottomLeftRadius: index === 0 ? 5 : 0
                topRightRadius: index === moves.shown.length - 1 ? 5 : 0
                bottomRightRadius: index === moves.shown.length - 1 ? 5 : 0
            }
        }
    }

    Grid {
        y: bar.height + 16
        width: parent.width
        columns: moves.columns
        columnSpacing: 24

        Repeater {
            model: moves.shown

            Item {
                required property var modelData
                width: (moves.width - (moves.columns - 1) * 24) / moves.columns
                height: 30

                Rectangle {
                    id: dot
                    width: 8
                    height: 8
                    radius: 4
                    color: modelData.color
                    anchors.verticalCenter: parent.verticalCenter
                }
                Icon {
                    id: icon
                    anchors.left: dot.right
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    name: modelData.icon
                    size: 14
                    color: Theme.textDim
                }
                Label {
                    anchors.left: icon.right
                    anchors.leftMargin: 8
                    anchors.right: far.left
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData.label
                    role: "small"
                    elide: Text.ElideRight
                }
                Label {
                    id: far
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    text: Words.distance(modelData.cm)
                    role: "small"
                    tabular: true
                    color: Theme.textMuted
                }
            }
        }
    }
}
