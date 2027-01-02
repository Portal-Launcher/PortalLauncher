import QtQuick
import QtQuick.Templates as T
import Portal

// The filters as a panel under the Filters button, for where they have no column
// beside the results: a narrow window, and the front page.
T.Popup {
    id: panel

    required property Item host

    // It belongs to the button: a press anywhere else closes it, and one on the button is the button's.
    x: parent ? Math.round(parent.width - width) : 0
    y: parent ? parent.height + 8 : 0
    width: 268
    implicitHeight: Math.min(540, host.bodyHeight - (parent ? parent.y : 0) - y - 20)
    padding: 0
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent
    // The first filter picked on the front page opens the results, and those may have the column.
    readonly property bool beside: host.filtersBeside
    onBesideChanged: if (beside) close()

    enter: PopupEnter {}
    exit: PopupExit {}

    background: Item {
        SoftShadow {
            anchors.fill: sheet
            offset.y: 14
            radius: sheet.radius
            blur: 40
            color: Theme.alpha(Theme.obsidian, Theme.dark ? 0.6 : 0.24)
        }
        Rectangle {
            id: sheet
            anchors.fill: parent
            radius: Theme.radiusLg
            color: Theme.raised
            border.width: 1
            border.color: Theme.lineStrong
        }
    }

    contentItem: Item {
        Label {
            x: 18
            y: 14
            text: qsTr("Filters")
            role: "title"
        }
        Button {
            visible: panel.host.filterCount > 0
            anchors.right: parent.right
            anchors.rightMargin: 10
            y: 8
            size: "sm"
            variant: "ghost"
            text: qsTr("Clear all")
            onClicked: panel.host.clearFilters()
        }
        DiscoverFilters {
            x: 18
            y: 46
            width: parent.width - 22
            height: parent.height - y - 8
            host: panel.host
        }
    }
}
