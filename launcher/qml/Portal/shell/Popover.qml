import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import Portal

// A small panel that hangs under a top bar button. Escape or a press anywhere
// else closes it; the button that owns it toggles it.
T.Popup {
    id: pop

    property string title
    default property alias content: slot.data

    x: parent ? parent.width - width + 8 : 0
    y: parent ? parent.height + 6 : 0
    width: 344
    implicitHeight: head.height + slot.height + 8
    margins: 12
    padding: 0
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent
    transformOrigin: T.Popup.TopRight

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
            NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.instant }
    }

    background: Item {
        RectangularShadow {
            anchors.fill: panel
            offset.y: 10
            radius: panel.radius
            blur: 32
            color: Qt.rgba(0, 0, 0, Theme.dark ? 0.55 : 0.22)
        }
        Rectangle {
            id: panel
            anchors.fill: parent
            radius: Theme.radiusLg
            color: Theme.raised
            border.width: 1
            border.color: Theme.lineStrong
        }
    }

    contentItem: Item {
        Accessible.role: Accessible.Pane
        Accessible.name: pop.title

        Item {
            id: head
            width: parent.width
            height: 44

            Label {
                x: 16
                anchors.verticalCenter: parent.verticalCenter
                text: pop.title
                role: "title"
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
            }
        }
        Item {
            id: slot
            y: head.height
            width: parent.width
            height: childrenRect.height
        }
    }
}
