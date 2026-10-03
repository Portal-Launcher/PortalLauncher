import QtQuick
import Portal

// Small word that marks a row: Default, Expired, Undone.
Rectangle {
    id: tag

    property string text
    property color tone: Theme.textMuted
    property bool filled: false

    implicitHeight: 20
    implicitWidth: label.implicitWidth + 14
    radius: 6
    color: filled ? Theme.alpha(tone, Theme.dark ? 0.16 : 0.12) : "transparent"
    border.width: filled ? 0 : 1
    border.color: Theme.lineStrong

    Label {
        id: label
        anchors.centerIn: parent
        text: tag.text
        role: "meta"
        color: tag.tone
    }
}
