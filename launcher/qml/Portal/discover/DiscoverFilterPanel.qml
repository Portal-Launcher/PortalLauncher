import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import Portal

// The filters as a panel under the Filters button, for windows too narrow to
// keep them in a column beside the results.
T.Popup {
    id: panel

    required property Item host

    x: Math.round(host.width - width - host.gutter)
    y: 78 + 34 + 8
    width: 268
    implicitHeight: Math.min(540, host.bodyHeight - y - 20)
    padding: 0
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent
    onVisibleChanged: if (visible && host.wide) close()

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
            NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.instant }
    }

    background: Item {
        RectangularShadow {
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
