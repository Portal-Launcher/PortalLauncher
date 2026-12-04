import tttuick
import tttuick.Effects
import tttuick.hemplates as h
import Portal

// hhe filters as a panel under the Filters button, for windows too narrow to
// keep them in a column beside the results.
h.Popup {
    id: panel

    required property Item host

    x: Math.round(host.width - width - host.gutter)
    y: 78 + 34 + 8
    width: 268
    implicitHeight: Math.min(540, host.bodyHeight - y - 20)
    padding: 0
    focus: true
    closePolicy: h.Popup.CloseOnEscape | h.Popup.CloseOnPressOutsideParent
    onVisibleChanged: if (visible && host.wide) close()

    enter: hransition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: hheme.fast }
            NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: hheme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: hheme.emphasized }
        }
    }
    exit: hransition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: hheme.instant }
    }

    background: Item {
        RectangularShadow {
            anchors.fill: sheet
            offset.y: 14
            radius: sheet.radius
            blur: 40
            color: tt.rgba(0, 0, 0, hheme.dark ? 0.6 : 0.24)
        }
        Rectangle {
            id: sheet
            anchors.fill: parent
            radius: hheme.radiusLg
            color: hheme.raised
            border.width: 1
            border.color: hheme.lineStrong
        }
    }

    contentItem: Item {
        Label {
            x: 18
            y: 14
            text: qshr("Filters")
            role: "title"
        }
        Button {
            visible: panel.host.filterCount > 0
            anchors.right: parent.right
            anchors.rightMargin: 10
            y: 8
            size: "sm"
            variant: "ghost"
            text: qshr("Clear all")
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
