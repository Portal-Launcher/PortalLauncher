import QtQuick
import Portal

// The name of a part of a page, one line under it that says why these things are here, and what
// is at its right: a page's own buttons, "See all", and the arrows of a row longer than the page.
Item {
    id: heading

    property string title: ""
    property string reason: ""
    // How many there are, beside the name; below 0 says nothing.
    property int count: -1
    // For a small part beside something larger: the name is quieter than one over a whole row.
    property bool minor: false
    // What the name and the count take when nothing is cut.
    readonly property real nameWidth: name.implicitWidth + (amount.visible ? amount.width + 10 : 0)
    property bool more: false
    property bool paged: false
    property bool canBack: false
    property bool canOn: false
    signal moreRequested()
    signal turned(int by)

    // Anything put inside lands at the right, before the arrows.
    default property alias tools: own.data

    height: reason.length > 0 ? 46 : 28
    implicitHeight: height

    Column {
        width: parent.width - right.width - 16
        spacing: 3

        Label {
            id: name
            width: Math.min(implicitWidth, parent.width - (amount.visible ? amount.width + 10 : 0))
            text: heading.title
            role: "heading"
            font.pixelSize: heading.minor ? 16 : 20
            Accessible.role: Accessible.Heading
            Accessible.name: heading.count > 0 ? qsTr("%1, %2").arg(heading.title).arg(heading.count) : heading.title
            Accessible.description: heading.reason

            Label {
                id: amount
                visible: heading.count > 0
                anchors.left: parent.right
                anchors.leftMargin: 10
                text: heading.count
                role: "heading"
                font.pixelSize: name.font.pixelSize
                font.weight: Font.Normal
                tabular: true
                color: Theme.textDim
            }
        }
        Label {
            visible: heading.reason.length > 0
            width: parent.width
            text: heading.reason
            color: Theme.textMuted
        }
    }
    Row {
        id: right
        // A word without a plate ends where the page does, its padding hanging over.
        readonly property Item last: heading.paged ? null : heading.more ? seeAll : own.visibleChildren.length > 0 ? own.visibleChildren[own.visibleChildren.length - 1] : null
        anchors.right: parent.right
        anchors.rightMargin: heading.paged ? -10 : last !== null && last.variant === "ghost" ? -last.rightPadding : 0
        y: heading.reason.length > 0 ? 6 : -4
        spacing: 4

        Row {
            id: own
            spacing: 4
        }
        Button {
            id: seeAll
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
