import QtQuick
import Portal

// A line of status under a setting: an icon, a sentence, and sometimes one
// thing to do about it. tone: plain, info, good, warning, danger
Item {
    id: note

    property string text
    property string iconName: tone === "good" ? "check" : tone === "warning" ? "triangle-alert" : tone === "danger" ? "circle-alert" : "info"
    property string tone: "plain"
    property string actionText: ""
    property string actionIcon: ""
    property bool actionPrimary: false
    property bool busy: false
    property alias actionName: action.objectName

    signal triggered()

    readonly property color ink: tone === "good" ? Theme.positive : tone === "warning" ? Theme.warning : tone === "danger" ? Theme.danger : tone === "info" ? Theme.accentText : Theme.textDim

    width: parent ? parent.width : 0
    implicitHeight: Math.max(body.height, action.visible ? action.height : 0)

    Accessible.role: Accessible.StaticText
    Accessible.name: text

    Spinner {
        visible: note.busy
        running: note.busy
        // It may stand here for minutes, while somebody signs in in their browser.
        calm: true
        y: body.lineCount > 1 ? 1 : Math.round((parent.height - height) / 2) - 2
        size: 14
        color: Theme.accentText
    }
    Icon {
        visible: !note.busy
        // The words stand a little above the middle of their line.
        y: body.lineCount > 1 ? 1 : Math.round((parent.height - height) / 2) - 2
        name: note.iconName
        size: 14
        color: note.ink
    }
    Label {
        id: body
        x: 22
        width: parent.width - x - (action.visible ? action.width + 12 : 0)
        anchors.verticalCenter: lineCount > 1 ? undefined : parent.verticalCenter
        text: note.text
        role: "small"
        color: note.tone === "plain" || note.tone === "info" || note.tone === "good" ? Theme.textMuted : Theme.text
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        lineHeight: 1.3
    }
    Button {
        id: action
        visible: note.actionText.length > 0
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        size: "sm"
        variant: note.actionPrimary ? "primary" : "secondary"
        iconName: note.actionIcon
        text: note.actionText
        onClicked: note.triggered()
    }
}
