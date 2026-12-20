import QtQuick
import Portal
import "StatsWords.js" as Words

// Getting around: each way of moving with its distance and a bar for its share of the farthest, the
// five farthest and the rest put together. One hue and a bar each, so nothing has to be matched by color.
Item {
    id: moves

    // [{ way, cm }], biggest first
    property var ways: []
    property var modNames: ({})

    readonly property real total: ways.reduce((s, w) => s + w.cm, 0)
    readonly property var shown: {
        const out = ways.slice(0, 5).map(w => ({ way: w.way, cm: w.cm, label: Words.wayLabel(w.way, modNames), icon: Words.wayIcon(w.way) }))
        const rest = ways.slice(5).reduce((s, w) => s + w.cm, 0)
        if (rest > 0)
            out.push({ way: "", cm: rest, label: qsTr("Other ways"), icon: "route" })
        return out
    }
    readonly property real most: shown.reduce((m, w) => Math.max(m, w.cm), 0)
    readonly property int columns: width >= 620 ? 2 : 1
    readonly property real columnGap: 40
    // The names in a column as wide as the longest of them needs, so the bars start together close by.
    readonly property real nameWidth: Math.min(150, Math.max(90, shown.reduce((m, w) => Math.max(m, w.label.length), 0) * 7.5))

    implicitHeight: total > 0 ? Math.ceil(shown.length / columns) * 32 : 0

    Accessible.role: Accessible.List
    Accessible.name: qsTr("Distance by way of moving")
    Accessible.description: shown.map(w => qsTr("%1 %2").arg(w.label).arg(Words.distance(w.cm))).join(", ")

    Grid {
        width: parent.width
        columnSpacing: moves.columnGap
        // Down each column first, so the farthest are read top to bottom; the rows set the columns.
        flow: Grid.TopToBottom
        rows: Math.max(1, Math.ceil(moves.shown.length / moves.columns))

        Repeater {
            model: moves.shown

            Item {
                required property var modelData
                required property int index
                width: (moves.width - (moves.columns - 1) * moves.columnGap) / moves.columns
                height: 32

                Icon {
                    id: icon
                    anchors.verticalCenter: parent.verticalCenter
                    name: modelData.icon
                    size: 14
                    color: Theme.textDim
                }
                Label {
                    id: name
                    anchors.left: icon.right
                    anchors.leftMargin: 10
                    width: moves.nameWidth
                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData.label
                    role: "small"
                    elide: Text.ElideRight
                }
                Rectangle {
                    id: track
                    anchors.left: parent.left
                    anchors.leftMargin: 24 + moves.nameWidth + 16
                    anchors.right: far.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    height: 6
                    radius: 3
                    color: Theme.alpha(Theme.text, Theme.dark ? 0.06 : 0.07)

                    Rectangle {
                        width: Math.max(height, parent.width * modelData.cm / Math.max(1, moves.most))
                        height: parent.height
                        radius: 3
                        color: modelData.way.length > 0 ? Theme.accent : Theme.alpha(Theme.textDim, 0.7)
                    }
                }
                Label {
                    id: far
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    width: 64
                    horizontalAlignment: Text.AlignRight
                    text: Words.distance(modelData.cm)
                    role: "small"
                    tabular: true
                    color: Theme.textMuted
                }
            }
        }
    }
}
