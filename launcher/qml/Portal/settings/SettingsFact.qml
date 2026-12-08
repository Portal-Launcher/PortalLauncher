import QtQuick
import Portal

// One true thing about this PC at the head of a pane: its name, the
// value set large, and a line under it. Something real can sit beside the
// value in `art` (a face, a swatch). An empty value hides the fact, so a
// reading that failed leaves no hole with a dash in it.
Item {
    id: fact

    property string label
    property string value
    property string detail: ""
    // A path under the value: one line, cut in the middle, in the mono face.
    property bool detailIsPath: false
    // The value in Anton when it is a number or a short name; long text reads better in Inter.
    property bool display: true
    property color valueColor: Theme.text
    property alias art: artSlot.data
    // Under the words, across the cell: a bar of real proportions.
    property alias meter: meterSlot.data
    readonly property bool present: value.length > 0

    visible: present
    implicitHeight: words.y + words.height + (meterSlot.children.length > 0 ? meterSlot.height + 12 : 0) + 16

    Accessible.role: Accessible.StaticText
    Accessible.name: label + ": " + value + (detail.length > 0 ? ". " + detail : "")

    // The rule between this fact and the one before it, on the same line or above.
    Rectangle {
        visible: fact.x > 0
        y: 14
        width: 1
        height: parent.height - 28
        color: Theme.line
    }
    Rectangle {
        visible: fact.y > 0 && fact.x === 0
        x: 18
        width: (fact.parent ? fact.parent.width : fact.width) - 36
        height: 1
        color: Theme.line
    }

    Item {
        id: artSlot
        x: 18
        y: words.y + valueText.y + Math.round((valueText.height - height) / 2)
        width: childrenRect.width
        height: childrenRect.height
    }

    Column {
        id: words
        x: 18 + (artSlot.width > 0 ? artSlot.width + 12 : 0)
        y: 15
        width: fact.width - x - 18
        spacing: 5

        Label {
            width: parent.width
            text: fact.label
            // Sentence case, like the names over groups.
            role: "group"
            color: Theme.textDim
        }
        Label {
            id: valueText
            width: parent.width
            text: fact.value
            role: fact.display ? "display" : "title"
            font.pixelSize: fact.display ? 26 : 15
            color: fact.valueColor
        }
        Label {
            visible: fact.detail.length > 0
            width: parent.width
            text: fact.detail
            role: "small"
            font.family: fact.detailIsPath ? Theme.fontMono : Theme.fontUi
            font.pixelSize: fact.detailIsPath ? 11 : 12
            color: Theme.textMuted
            wrapMode: fact.detailIsPath ? Text.NoWrap : Text.WordWrap
            elide: fact.detailIsPath ? Text.ElideMiddle : Text.ElideRight
            maximumLineCount: 2
            lineHeight: 1.25
        }
    }

    Item {
        id: meterSlot
        x: 18
        y: words.y + words.height + 12
        width: fact.width - 36
        height: childrenRect.height
    }
}
