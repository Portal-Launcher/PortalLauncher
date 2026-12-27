import QtQuick
import Portal

// One part of a profile: its name, what goes beside the name, and what it says.
Column {
    id: section

    property string title
    // Off where the tab above already says it; it is still read out.
    property bool named: true
    property string note: ""
    // The badge this part is about, beside its name.
    property string badge: ""
    // The way to all of it, at the right of the name.
    property string action: ""
    signal acted()
    default property alias body: content.data

    width: parent ? parent.width : 0
    spacing: 0

    Accessible.role: Accessible.Grouping
    Accessible.name: title
    Accessible.description: note

    Item {
        visible: section.named
        width: parent.width
        height: 34

        Label {
            id: heading
            width: Math.min(implicitWidth, parent.width)
            text: section.title
            role: "heading"
            font.pixelSize: 21
            Accessible.role: Accessible.Heading
        }
        BadgeMark {
            id: sign
            visible: section.badge !== ""
            badge: section.badge
            size: 20
            anchors.left: heading.right
            anchors.leftMargin: 9
            anchors.verticalCenter: heading.verticalCenter
        }
        Label {
            anchors.left: sign.visible ? sign.right : heading.right
            anchors.leftMargin: 12
            anchors.right: way.visible ? way.left : parent.right
            anchors.baseline: heading.baseline
            text: section.note
            color: Theme.textDim
        }
        Button {
            id: way
            visible: section.action.length > 0
            anchors.right: parent.right
            anchors.rightMargin: -rightPadding
            anchors.verticalCenter: heading.verticalCenter
            variant: "ghost"
            size: "sm"
            text: section.action
            trailingIconName: "arrow-right"
            onClicked: section.acted()
        }
    }
    Column {
        id: content
        width: parent.width
        topPadding: 10
        spacing: 0
    }
}
