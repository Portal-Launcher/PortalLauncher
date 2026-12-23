import QtQuick
import Portal

// One plain sentence on a friend's profile about something that is not as it
// should be: the account is gone, Minecraft cannot be reached, the history file
// had to be set aside. A tone, words, and at most one thing to do about it.
Rectangle {
    id: notice

    property string tone: "info"     // "info", "warning" or "danger"
    property string iconName: "info"
    property string title
    property string detail
    property string actionText: ""
    property string actionName: ""
    property bool busy: false        // at it: the button stays, and with it the keyboard's place

    signal acted()

    readonly property color ink: tone === "danger" ? Theme.danger : tone === "warning" ? Theme.warning : Theme.accentText

    width: parent ? parent.width : 400
    height: words.implicitHeight + 24
    radius: Theme.radiusLg
    color: Theme.alpha(ink, Theme.dark ? 0.09 : 0.07)
    border.width: 1
    border.color: Theme.alpha(ink, 0.32)

    Accessible.role: Accessible.AlertMessage
    Accessible.name: title
    Accessible.description: detail

    Icon {
        x: 14
        y: 13
        name: notice.iconName
        size: 16
        color: notice.ink
    }

    Column {
        id: words
        x: 42
        y: 12
        width: parent.width - x - 14 - (action.visible ? action.width + 12 : 0)
        spacing: 2

        Label {
            width: parent.width
            text: notice.title
            role: "strong"
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        Label {
            visible: notice.detail.length > 0
            width: parent.width
            text: notice.detail
            role: "small"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.2
        }
    }

    Button {
        id: action
        objectName: notice.actionName
        visible: notice.actionText.length > 0
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        size: "sm"
        text: notice.actionText
        busy: notice.busy
        onClicked: notice.acted()
    }
}
