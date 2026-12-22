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
    readonly property bool level: display || (parent && parent.parent && parent.parent.large !== undefined ? parent.parent.large : true)

    visible: present
    // What the name and the value need to be read whole; the band gives fewer facts a line when one needs more.
    readonly property real needed: Math.ceil(Math.max(labelText.implicitWidth, valueText.x + valueText.implicitWidth)) + gap
    // Space to the next fact on the line; the grid gives the last one the same, past the column's edge.
    readonly property int gap: 28

    implicitHeight: words.y + words.height + (meterSlot.children.length > 0 ? meterSlot.height + 12 : 0) + 4

    Accessible.role: Accessible.StaticText
    Accessible.name: label + ": " + value + (detail.length > 0 ? ". " + detail : "")

    Item {
        id: artSlot
        y: words.y + valueText.y + valueText.height - height - 5
        width: childrenRect.width
        height: childrenRect.height
    }

    Column {
        id: words
        // A second line of facts keeps clear of the first.
        y: fact.y > 0 ? 20 : 0
        width: fact.width - fact.gap
        spacing: 5

        Label {
            id: labelText
            width: parent.width
            text: fact.label
            // Sentence case, like the names over groups.
            role: "group"
            color: Theme.textDim
        }
        Label {
            id: valueText
            x: artSlot.width > 0 ? artSlot.width + 12 : 0
            width: parent.width - x
            // Large or small, the values of a line stand on one line; where all are small they stay with their names.
            height: fact.level ? 40 : 22
            verticalAlignment: Text.AlignBottom
            bottomPadding: fact.display || !fact.level ? 0 : 5
            text: fact.value
            role: fact.display ? "display" : "title"
            font.pixelSize: fact.display ? 30 : 16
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
            maximumLineCount: 3
            lineHeight: 1.25
        }
    }

    Item {
        id: meterSlot
        y: words.y + words.height + 12
        width: fact.width - fact.gap
        height: childrenRect.height
    }
}
