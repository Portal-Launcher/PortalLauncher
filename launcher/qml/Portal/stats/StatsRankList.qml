import QtQuick
import Portal
import "StatsWords.js" as Words

// The things counted most of one kind, biggest first: what it counts and how many in all, then the
// name, a bar for its share of the first, and the count, the first set larger. A mod's own things
// say which mod. "Show all" opens the whole list.
Item {
    id: list

    property string title
    property string iconName: ""
    // [{ id, name, space, n }]
    property var items: []
    property int rows: 5
    property var modNames: ({})
    property color tone: Theme.series[0]
    property bool canShowAll: items.length > 0
    property string emptyText: qsTr("Nothing yet")
    // How many in all, set under the title; left out when below zero.
    property real total: -1
    signal showAll()

    readonly property real most: items.length > 0 ? items[0].n : 0
    readonly property var shownItems: items.slice(0, rows)

    readonly property real headHeight: total >= 0 ? 58 : 28
    implicitHeight: headHeight + (shownItems.length > 0 ? 40 + (shownItems.length - 1) * 32 : 30)

    Accessible.role: Accessible.List
    Accessible.name: total >= 0 ? qsTr("%1, %2 in all").arg(title).arg(Words.count(total)) : title

    Item {
        id: head
        width: parent.width
        height: list.headHeight

        Row {
            id: titleRow
            spacing: 8
            y: 4

            Icon {
                visible: list.iconName.length > 0
                name: list.iconName
                size: 14
                color: Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: list.title
                role: list.total >= 0 ? "caption" : "strong"
                color: list.total >= 0 ? Theme.textMuted : Theme.text
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        Label {
            id: totalLabel
            visible: list.total >= 0
            y: 24
            text: Words.count(list.total)
            role: "heading"
            tabular: true
        }
        Button {
            visible: list.canShowAll
            anchors.right: parent.right
            anchors.rightMargin: -8
            // Beside what it opens the whole of, not beside the figure.
            anchors.verticalCenter: titleRow.verticalCenter
            variant: "ghost"
            size: "sm"
            objectName: "statsShowAll-" + list.iconName
            text: qsTr("Show all")
            Accessible.name: qsTr("Show all, %1").arg(list.title)
            // What a screen reader hears of the list from its one stop.
            Accessible.description: [list.total >= 0 ? qsTr("%1 in all").arg(Words.count(list.total)) : ""]
                                    .concat(list.shownItems.map(i => qsTr("%1, %2").arg(i.name).arg(Words.count(i.n))))
                                    .filter(t => t.length > 0).join(". ")
            onClicked: list.showAll()
        }
    }

    Label {
        visible: list.items.length === 0
        y: head.height + 6
        text: list.emptyText
        role: "small"
        color: Theme.textDim
    }

    Column {
        y: head.height
        width: parent.width

        Repeater {
            model: list.shownItems

            Item {
                id: row
                required property var modelData
                required property int index
                readonly property bool modded: modelData.space !== "minecraft"
                readonly property bool lead: index === 0
                width: parent.width
                height: lead ? 40 : 32

                Accessible.role: Accessible.ListItem
                Accessible.name: qsTr("%1, %2").arg(modelData.name).arg(Words.count(modelData.n))

                Label {
                    id: name
                    y: 5
                    width: Math.min(implicitWidth, parent.width - amount.implicitWidth - (row.modded ? mod.implicitWidth + 8 : 0) - 12)
                    text: row.modelData.name
                    role: row.lead ? "strong" : "small"
                    color: row.lead ? Theme.text : Theme.textMuted
                    elide: Text.ElideRight
                }
                Label {
                    id: mod
                    visible: row.modded
                    anchors.left: name.right
                    anchors.leftMargin: 6
                    anchors.baseline: name.baseline
                    text: Words.modName(row.modelData.space, list.modNames)
                    role: "caption"
                    color: Theme.textDim
                }
                Label {
                    id: amount
                    anchors.right: parent.right
                    anchors.baseline: name.baseline
                    text: Words.count(row.modelData.n)
                    role: row.lead ? "strong" : "small"
                    tabular: true
                    color: row.lead ? Theme.text : Theme.textMuted
                }
                Rectangle {
                    y: row.lead ? 27 : 23
                    width: parent.width
                    height: row.lead ? 6 : 4
                    radius: height / 2
                    color: Theme.alpha(Theme.text, Theme.dark ? 0.05 : 0.06)

                    Rectangle {
                        width: list.most > 0 ? Math.max(4, parent.width * row.modelData.n / list.most) : 0
                        height: parent.height
                        radius: parent.radius
                        color: row.lead ? list.tone : Theme.alpha(list.tone, 0.45)

                        Behavior on width {
                            NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                        }
                    }
                }
            }
        }
    }
}
