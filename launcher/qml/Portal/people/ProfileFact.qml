import QtQuick
import Portal

// One thing about the two of you: what it is, and what it says.
Column {
    id: fact

    property string label
    property string value
    property string detail: ""

    width: parent ? (parent.width - (parent.columns - 1) * parent.columnSpacing) / parent.columns : 0
    spacing: 2

    Accessible.role: Accessible.StaticText
    Accessible.name: label + ": " + value + (detail.length > 0 ? ". " + detail : "")

    Label {
        width: parent.width
        text: fact.label
        role: "small"
        color: Theme.textDim
    }
    Label {
        width: parent.width
        text: fact.value
        role: "title"
        tabular: true
    }
    Label {
        width: parent.width
        visible: fact.detail.length > 0
        text: fact.detail
        role: "small"
        color: Theme.textDim
    }
}
