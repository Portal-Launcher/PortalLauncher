import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import Portal
import Portal.Backend

// Drops down from the Add friend button.
T.Popup {
    id: popup

    width: 380
    implicitHeight: body.implicitHeight + 32
    padding: 16
    margins: 8
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent
    transformOrigin: T.Popup.TopRight

    onOpened: form.focusField()
    onClosed: form.reset()

    // Puts a name in the field, for a link that names someone.
    function fill(name) {
        form.fill(name)
    }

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
            offset.y: 12
            radius: panel.radius
            blur: 36
            color: Theme.alpha(Theme.obsidian, Theme.dark ? 0.55 : 0.22)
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
        implicitHeight: body.implicitHeight

        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Add a friend")

        Column {
            id: body
            width: parent.width
            spacing: 12

            Label {
                text: qsTr("Add a friend")
                role: "title"
            }
            AddFriendForm {
                id: form
                width: parent.width
            }
            Label {
                width: parent.width
                text: qsTr("They get a friend request on Modrinth. It works whether they use Portal or the Modrinth App.")
                role: "small"
                color: Theme.textDim
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.25
            }
        }
    }
}
