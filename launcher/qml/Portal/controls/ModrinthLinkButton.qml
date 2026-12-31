import QtQuick
import Portal

Button {
    id: link
    required property var copyLink
    property bool copied: false

    iconName: copied ? "check" : "copy"
    text: !reset.running ? qsTr("Copy sign-in link") : copied ? qsTr("Copied") : qsTr("Copy failed. Try again")
    onClicked: {
        copied = copyLink()
        reset.restart()
    }
    onVisibleChanged: if (!visible) reset.stop()

    Timer {
        id: reset
        interval: 2000
    }
}
