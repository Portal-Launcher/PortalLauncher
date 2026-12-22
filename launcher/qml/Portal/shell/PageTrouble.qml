import QtQuick
import Portal

// In place of a page that could not be loaded, which happens to a PC that has run out of memory. The rest of the
// window goes on working, and the page is asked for anew.
Rectangle {
    id: trouble

    // It was tried again already, and no page has come since.
    property bool again: false

    signal againRequested()

    color: Theme.window

    function takeFocus() {
        (again ? restart : retry).forceActiveFocus()
    }

    EmptyState {
        anchors.fill: parent
        iconName: "circle-alert"
        title: qsTr("This page did not open")
        detail: trouble.again ? qsTr("Restarting Portal usually helps. Your instances and worlds are not affected.")
                              : qsTr("Your PC may be out of memory. Close something you are not using, then try again. Your instances and worlds are not affected.")

        Button {
            id: restart
            objectName: "pageRestart"
            visible: trouble.again
            variant: "primary"
            iconName: "rotate-cw"
            text: qsTr("Restart now")
            onClicked: Settings.restart()
        }
        Button {
            id: retry
            objectName: "pageAgain"
            variant: trouble.again ? "secondary" : "primary"
            // Beside "Restart now" it would be the same arrow twice.
            iconName: trouble.again ? "" : "refresh-cw"
            text: qsTr("Try again")
            onClicked: trouble.againRequested()
        }
    }
}
