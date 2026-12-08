import QtQuick
import Portal

// One row of the list at the top of the overview: something that stands in the way of the next
// launch, or something waiting for the player. What is true, one line of why, and the action that
// settles it. The rows share one panel, so each but the first draws the hairline above itself.
Item {
    id: row

    property string iconName
    property color tone: Theme.textMuted
    property string title
    property string detail
    property bool first: false
    // The row's buttons: on the right of the words, or under them once they would squeeze the words.
    property alias actions: actionRow.data
    // What belongs to the row under its words: the updates themselves, a bar, the set to go back to.
    default property alias extra: extraColumn.data

    readonly property real textX: 30
    readonly property bool stacked: actionRow.implicitWidth > (width - textX) * 0.42

    implicitHeight: top.height + (extraColumn.implicitHeight > 0 ? extraColumn.implicitHeight + 14 : 0)

    Accessible.role: Accessible.ListItem
    Accessible.name: title
    Accessible.description: detail

    Rectangle {
        visible: !row.first
        width: parent.width
        height: 1
        color: Theme.line
    }

    Item {
        id: top
        width: parent.width
        height: words.height + 28 + (row.stacked && actionRow.implicitWidth > 0 ? actionRow.height + 10 : 0)

        Icon {
            y: 15
            name: row.iconName
            size: 17
            color: row.tone
        }
        Column {
            id: words
            x: row.textX
            y: 14
            width: row.stacked || actionRow.implicitWidth === 0 ? parent.width - x : parent.width - x - actionRow.implicitWidth - 16
            spacing: 2

            Label {
                width: parent.width
                text: row.title
                role: "strong"
                // A pack or a mod can have a long name; the title gets a second line before it is cut.
                wrapMode: Text.WordWrap
                maximumLineCount: 2
            }
            Label {
                visible: text.length > 0
                width: parent.width
                text: row.detail
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                lineHeight: 1.25
            }
        }
        Row {
            id: actionRow
            x: row.stacked ? row.textX : parent.width - width
            y: row.stacked ? words.y + words.height + 10 : words.y + Math.round((words.height - height) / 2)
            spacing: 6
        }
    }

    Column {
        id: extraColumn
        x: row.textX
        y: top.height - 2
        width: parent.width - x
        spacing: 0
    }
}
