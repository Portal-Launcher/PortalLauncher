import QtQuick
import Portal

// Title line of a Home section. Anything put inside lands on the right.
Item {
    id: section

    property string title
    property string detail: ""
    default property alias actions: actionRow.data

    implicitHeight: 40

    Label {
        id: titleLabel
        y: 2
        text: section.title
        role: "heading"
    }
    Label {
        anchors.left: titleLabel.right
        anchors.leftMargin: 10
        anchors.baseline: titleLabel.baseline
        visible: section.detail.length > 0
        text: section.detail
        role: "small"
        tabular: true
        color: Theme.textDim
    }
    Row {
        id: actionRow
        anchors.right: parent.right
        anchors.verticalCenter: titleLabel.verticalCenter
        spacing: 4
    }
}
