import QtQuick
import Portal

// A section's name, the line that says why these things are in it, and what is at its right.
Item {
    id: heading

    property string title: ""
    property string reason: ""
    property bool more: false
    // A row that is longer than the page: the two arrows, and whether each goes anywhere.
    property bool paged: false
    property bool canBack: false
    property bool canOn: false
    signal moreRequested()
    signal turned(int by)

    height: 46

    Column {
        width: parent.width - tools.width - 16
        spacing: 3

        Label {
            width: parent.width
            text: heading.title
            role: "heading"
            Accessible.role: Accessible.Heading
            Accessible.name: heading.title
            Accessible.description: heading.reason
        }
        Label {
            width: parent.width
            text: heading.reason
            role: "body"
            color: Theme.textMuted
        }
    }
    Row {
        id: tools
        anchors.right: parent.right
        y: 4
        spacing: 4

        Button {
            visible: heading.more
            variant: "ghost"
            text: qsTr("See all")
            trailingIconName: "arrow-right"
            Accessible.name: qsTr("See all: %1").arg(heading.title)
            onClicked: heading.moreRequested()
        }
        IconButton {
            visible: heading.paged
            iconName: "chevron-left"
            tip: qsTr("Previous")
            enabled: heading.canBack
            focusPolicy: Qt.NoFocus
            onClicked: heading.turned(-1)
        }
        IconButton {
            visible: heading.paged
            iconName: "chevron-right"
            tip: qsTr("Next")
            enabled: heading.canOn
            focusPolicy: Qt.NoFocus
            onClicked: heading.turned(1)
        }
    }
}
