import QtQuick
import Portal
import "SettingsText.js" as SettingsText

// Where the disk space goes: one stacked bar, and a line per part underneath
// that names it and gives its size. Hovering either side lights up the other.
Column {
    id: usage

    // [{ key, name, detail, bytes, color? }], in a fixed order. Colors come from
    // SettingsUi.storageColors by key unless a part brings its own.
    property var parts: []
    property bool loading: false

    readonly property double total: parts.reduce((sum, p) => sum + p.bytes, 0)
    readonly property int gap: 2
    readonly property var widths: {
        const room = Math.max(0, width - gap * Math.max(0, parts.filter(p => p.bytes > 0).length - 1))
        // What is empty takes no room; what is only small still shows.
        const raw = parts.map(p => p.bytes > 0 ? Math.max(4, p.bytes / total * room) : 0)
        const sum = raw.reduce((a, b) => a + b, 0)
        return raw.map(w => sum > room && sum > 0 ? w * room / sum : w)
    }
    property int focusIndex: -1

    function colorOf(part) {
        return part.color !== undefined ? part.color : SettingsUi.storageColors[part.key] ?? Theme.textDim
    }

    width: parent ? parent.width : 0
    spacing: 14

    Row {
        id: bar
        spacing: usage.gap
        height: 14
        opacity: usage.loading ? 0.35 : 1

        // The legend below says the same in words.
        Accessible.ignored: true

        Behavior on opacity {
            NumberAnimation { duration: Theme.normal }
        }

        Repeater {
            model: usage.parts

            Rectangle {
                id: segment

                required property var modelData
                required property int index

                visible: width > 0
                width: usage.widths[index] ?? 0
                height: bar.height
                topLeftRadius: index === 0 ? 4 : 1
                bottomLeftRadius: index === 0 ? 4 : 1
                topRightRadius: index === usage.parts.length - 1 ? 4 : 1
                bottomRightRadius: index === usage.parts.length - 1 ? 4 : 1
                color: usage.colorOf(segment.modelData)
                opacity: usage.focusIndex < 0 || usage.focusIndex === index ? 1 : 0.3

                Behavior on opacity {
                    NumberAnimation { duration: Theme.fast }
                }
                Behavior on width {
                    NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                }

                HoverHandler {
                    id: segmentHover
                    margin: 6
                    onHoveredChanged: usage.focusIndex = hovered ? segment.index : (usage.focusIndex === segment.index ? -1 : usage.focusIndex)
                }
                Tip {
                    text: qsTr("%1: %2, %3% of the total").arg(segment.modelData.name).arg(SettingsText.bytes(segment.modelData.bytes)).arg(SettingsText.percent(segment.modelData.bytes, usage.total))
                    shown: segmentHover.hovered
                }
            }
        }
    }

    Column {
        width: parent.width

        Repeater {
            model: usage.parts

            Item {
                id: entry

                required property var modelData
                required property int index

                width: usage.width
                height: Math.max(44, detailText.y + detailText.height + 6)

                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("%1: %2").arg(modelData.name).arg(SettingsText.bytes(modelData.bytes))

                HoverHandler {
                    onHoveredChanged: usage.focusIndex = hovered ? entry.index : (usage.focusIndex === entry.index ? -1 : usage.focusIndex)
                }

                Rectangle {
                    anchors.fill: parent
                    anchors.leftMargin: -8
                    anchors.rightMargin: -8
                    radius: Theme.radiusSm
                    color: usage.focusIndex === entry.index ? Theme.hover : "transparent"
                }
                Rectangle {
                    y: 9
                    width: 10
                    height: 10
                    radius: 3
                    color: usage.colorOf(entry.modelData)
                }
                Label {
                    x: 22
                    y: 5
                    width: parent.width - x - 150
                    text: entry.modelData.name
                    role: "strong"
                }
                Label {
                    id: detailText
                    x: 22
                    y: 23
                    width: parent.width - x - 150
                    text: entry.modelData.detail
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                }
                Label {
                    visible: !usage.loading
                    anchors.right: share.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: SettingsText.bytes(entry.modelData.bytes)
                    role: "strong"
                    tabular: true
                }
                Label {
                    id: share
                    visible: !usage.loading
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    width: 38
                    horizontalAlignment: Text.AlignRight
                    text: entry.modelData.bytes <= 0 ? "" : SettingsText.percent(entry.modelData.bytes, usage.total) < 1 ? "<1%" : SettingsText.percent(entry.modelData.bytes, usage.total) + "%"
                    role: "small"
                    tabular: true
                    color: Theme.textDim
                }
                Skeleton {
                    visible: usage.loading
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    width: 84
                    height: 12
                }
            }
        }
    }
}
