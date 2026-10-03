import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../Format.js" as Format

// The list of changes made to an instance's content, newest first, each with
// an Undo. Nothing the launcher does to a mods folder is a one way street.
T.Popup {
    id: popup

    property var content: null
    signal undoRequested(string changeId)

    width: 360
    implicitHeight: body.implicitHeight + 12
    padding: 6
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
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

    contentItem: Column {
        id: body

        Accessible.role: Accessible.List
        Accessible.name: qsTr("History")

        Item {
            width: parent.width
            height: 40

            Label {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("History")
                role: "title"
            }
            Label {
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Every change can be undone")
                role: "small"
                color: Theme.textDim
            }
        }

        Repeater {
            model: popup.content ? popup.content.history.slice(0, 8) : []

            Item {
                id: entry

                required property var modelData
                required property int index

                width: body.width
                height: 50

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radiusSm
                    color: entryHover.hovered ? Theme.hover : "transparent"
                }
                HoverHandler {
                    id: entryHover
                }
                Column {
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 20 - undo.width - 8
                    spacing: 2

                    Label {
                        width: parent.width
                        text: entry.modelData.title
                        role: "strong"
                    }
                    Label {
                        width: parent.width
                        text: Format.ago(entry.modelData.when) + (entry.modelData.detail.length > 0 ? "  /  " + entry.modelData.detail : "")
                        role: "small"
                        color: Theme.textDim
                    }
                }
                Button {
                    id: undo
                    objectName: "undo-" + entry.index
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    iconName: "undo-2"
                    text: qsTr("Undo")
                    onClicked: popup.undoRequested(entry.modelData.changeId)
                }
            }
        }

        Label {
            visible: popup.content !== null && popup.content.history.length === 0
            width: parent.width
            leftPadding: 10
            rightPadding: 10
            bottomPadding: 14
            text: qsTr("Nothing has changed yet. Updates, removals and loadout switches will be listed here.")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
    }
}
