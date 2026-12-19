import QtQuick
import Portal
import "StatsWords.js" as Words

// The things counted most of one kind, biggest first: the name, a bar for its share of the
// first, and the count. A mod's own things say which mod. "Show all" opens the whole list.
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
    signal showAll()

    readonly property real most: items.length > 0 ? items[0].n : 0
    readonly property var shownItems: items.slice(0, rows)

    implicitHeight: 28 + Math.max(1, shownItems.length) * 34

    Accessible.role: Accessible.List
    Accessible.name: title

    Item {
        id: head
        width: parent.width
        height: 28

        Row {
            spacing: 8
            anchors.verticalCenter: parent.verticalCenter

            Icon {
                visible: list.iconName.length > 0
                name: list.iconName
                size: 14
                color: Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: list.title
                role: "strong"
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        Button {
            visible: list.canShowAll
            anchors.right: parent.right
            anchors.rightMargin: -8
            anchors.verticalCenter: parent.verticalCenter
            variant: "ghost"
            size: "sm"
            text: qsTr("Show all")
            Accessible.name: qsTr("Show all, %1").arg(list.title)
            onClicked: list.showAll()
        }
    }

    Label {
        visible: list.items.length === 0
        y: head.height + 8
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
                width: parent.width
                height: 34

                Accessible.role: Accessible.ListItem
                Accessible.name: qsTr("%1, %2").arg(modelData.name).arg(Words.count(modelData.n))

                Label {
                    id: name
                    y: 5
                    width: Math.min(implicitWidth, parent.width - amount.implicitWidth - (row.modded ? mod.implicitWidth + 8 : 0) - 12)
                    text: row.modelData.name
                    role: "small"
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
                    role: "small"
                    tabular: true
                    color: Theme.textMuted
                }
                Rectangle {
                    y: 24
                    width: parent.width
                    height: 4
                    radius: 2
                    color: Theme.alpha(Theme.text, Theme.dark ? 0.05 : 0.06)

                    Rectangle {
                        width: list.most > 0 ? Math.max(4, parent.width * row.modelData.n / list.most) : 0
                        height: parent.height
                        radius: 2
                        color: row.index === 0 ? list.tone : Theme.alpha(list.tone, 0.6)

                        Behavior on width {
                            NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                        }
                    }
                }
            }
        }
    }
}
