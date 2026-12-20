import QtQuick
import Portal
import "StatsWords.js" as Words

// Advancements as a line through time, the newest at the top: the game's title for each, and under
// it when and what it asked (or its tab when the game's own words are not on this PC).
Item {
    id: line

    // [{ id, name, about, group, at }], newest first
    property var items: []
    property var modNames: ({})
    property int rows: 6
    property bool expanded: false

    // Folded only when that hides at least three.
    readonly property bool folds: items.length > rows + 2
    readonly property var shownItems: expanded || !folds ? items : items.slice(0, rows)
    readonly property real weekAgo: Date.now() - 7 * 86400000

    implicitHeight: column.height + (more.visible ? more.height + 4 : 0)

    Accessible.role: Accessible.List
    Accessible.name: qsTr("Advancements")

    // The thread the dots sit on.
    Rectangle {
        visible: line.shownItems.length > 1
        x: 11
        y: 18
        width: 2
        height: Math.max(0, column.height - 36)
        radius: 1
        color: Theme.line
    }

    Column {
        id: column
        width: parent.width

        Repeater {
            model: line.shownItems

            Item {
                id: row
                required property var modelData
                readonly property bool fresh: modelData.at >= line.weekAgo
                width: column.width
                height: 40

                Accessible.role: Accessible.ListItem
                readonly property string about: modelData.about && modelData.about.length > 0 ? modelData.about : Words.groupLabel(modelData.group, line.modNames)
                Accessible.name: qsTr("%1, %2, %3").arg(modelData.name).arg(about).arg(Words.date(modelData.at))

                Rectangle {
                    x: 0
                    anchors.verticalCenter: parent.verticalCenter
                    width: 24
                    height: 24
                    radius: 12
                    color: row.fresh ? Theme.accentWash : Theme.raised
                    border.width: 1
                    border.color: row.fresh ? Theme.accentLine : Theme.line

                    Icon {
                        anchors.centerIn: parent
                        name: Words.groupIcon(row.modelData.group)
                        size: 12
                        color: row.fresh ? Theme.text : Theme.textMuted
                    }
                }
                Label {
                    id: title
                    x: 38
                    y: 4
                    width: parent.width - x - 12
                    text: row.modelData.name
                    role: "small"
                    elide: Text.ElideRight
                }
                Label {
                    x: 38
                    width: parent.width - x - 12
                    anchors.top: title.bottom
                    anchors.topMargin: 1
                    // The day first, by the name, so the eye does not cross the card for it.
                    textFormat: Text.StyledText
                    text: "<font color=\"" + (row.fresh ? Theme.accentText : Theme.textMuted) + "\">" + Words.date(row.modelData.at) + "</font>"
                          + "&nbsp;&nbsp;·&nbsp;&nbsp;" + row.about.replace(/&/g, "&amp;").replace(/</g, "&lt;")
                    role: "caption"
                    color: Theme.textDim
                    elide: Text.ElideRight
                }
            }
        }
    }

    Button {
        id: more
        visible: line.folds
        anchors.top: column.bottom
        anchors.topMargin: 4
        x: -8
        variant: "ghost"
        size: "sm"
        text: line.expanded ? qsTr("Show fewer") : qsTr("Show all %1").arg(line.items.length)
        trailingIconName: line.expanded ? "chevron-up" : "chevron-down"
        onClicked: line.expanded = !line.expanded
    }
}
