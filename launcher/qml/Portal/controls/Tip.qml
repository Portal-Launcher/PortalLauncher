import QtQuick
import QtQuick.Templates as T
import Portal

// Tooltip. Give it text and bind `shown` to the owner's hovered state.
T.ToolTip {
    id: tip

    property bool shown: false
    property string shortcut: ""

    visible: shown && text.length > 0
    delay: 450
    timeout: 8000
    margins: 8
    padding: 0
    leftPadding: 9
    rightPadding: 9
    topPadding: 6
    bottomPadding: 6
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: parent ? parent.height + 8 : 0
    implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent | T.Popup.CloseOnReleaseOutsideParent

    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.instant }
    }

    contentItem: Row {
        spacing: 8
        Label {
            text: tip.text
            role: "small"
            color: Theme.text
        }
        Label {
            visible: tip.shortcut.length > 0
            text: tip.shortcut
            role: "meta"
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    background: Rectangle {
        color: Theme.pressed
        radius: Theme.radiusSm
        border.width: 1
        border.color: Theme.lineStrong
    }
}
