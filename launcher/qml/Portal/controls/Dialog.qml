import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import Portal

// Centered modal. Put the body in the default slot and buttons in `actions`.
T.Popup {
    id: dialog

    property string title
    property string subtitle
    property alias actions: actionRow.data
    default property alias body: bodyColumn.data
    property bool dismissable: true

    parent: T.Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: Math.round((parent.height - height) / 2)
    width: Math.min(480, parent.width - 48)
    implicitHeight: Math.min(layout.implicitHeight, parent.height - 48)
    modal: true
    focus: true
    padding: 0
    closePolicy: dismissable ? T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside : T.Popup.NoAutoClose

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
            NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }
    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.fast }
            NumberAnimation { property: "scale"; from: 1; to: 0.98; duration: Theme.fast }
        }
    }

    T.Overlay.modal: Rectangle {
        color: Theme.scrim

        Behavior on opacity {
            NumberAnimation { duration: Theme.normal }
        }
    }

    background: Item {
        RectangularShadow {
            anchors.fill: panel
            offset.y: 24
            radius: panel.radius
            blur: 60
            color: Qt.rgba(0, 0, 0, Theme.dark ? 0.6 : 0.25)
        }
        Rectangle {
            id: panel
            anchors.fill: parent
            radius: Theme.radiusXl
            color: Theme.surface
            border.width: 1
            border.color: Theme.lineStrong
        }
    }

    contentItem: Item {
        implicitHeight: layout.implicitHeight

        Accessible.role: Accessible.Dialog
        Accessible.name: dialog.title

        Column {
            id: layout
            width: parent.width
            topPadding: 22
            bottomPadding: 18

            // The room the body has once the title and the buttons are in place.
            readonly property real bodyRoom: Math.max(120, dialog.parent.height - 48 - topPadding - bottomPadding - titleBlock.height - bodyGap.height - actionGap.height - actionRow.height)

            Item {
                id: titleBlock
                width: parent.width
                height: titleColumn.height

                Column {
                    id: titleColumn
                    x: 24
                    width: parent.width - 48 - (dialog.dismissable ? 28 : 0)
                    spacing: 4

                    Label {
                        width: parent.width
                        text: dialog.title
                        role: "heading"
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                    Label {
                        visible: dialog.subtitle.length > 0
                        width: parent.width
                        text: dialog.subtitle
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        lineHeight: 1.3
                    }
                }
                IconButton {
                    visible: dialog.dismissable
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    y: -6
                    iconName: "x"
                    tip: qsTr("Close")
                    onClicked: dialog.close()
                }
            }

            Item {
                id: bodyGap
                width: 1
                height: bodyColumn.children.length > 0 ? 18 : 0
            }

            // A body taller than the window scrolls; the title and the buttons stay put.
            Flickable {
                id: bodyFlick
                width: parent.width
                height: Math.min(bodyColumn.height, layout.bodyRoom)
                contentWidth: width
                contentHeight: bodyColumn.height
                clip: height < bodyColumn.height
                interactive: bodyColumn.height > height
                boundsBehavior: Flickable.StopAtBounds

                ScrollBar.vertical: ScrollBar {}
                SmoothWheel {
                    flickable: bodyFlick
                }

                Column {
                    id: bodyColumn
                    x: 24
                    width: bodyFlick.width - 48
                    spacing: 12
                }
            }

            Item {
                id: actionGap
                width: 1
                height: actionRow.children.length > 0 ? 22 : 0
            }

            Row {
                id: actionRow
                anchors.right: parent.right
                anchors.rightMargin: 24
                spacing: 8
                layoutDirection: Qt.LeftToRight
            }
        }
    }
}
