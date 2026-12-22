import QtQuick
import Portal

// In place of a page that could not be loaded, which happens to a PC that has run out of memory. The rest of the
// window goes on working, and the page is asked for anew.
Rectangle {
    id: trouble

    signal againRequested()

    color: Theme.window

    function takeFocus() {
        again.forceActiveFocus()
    }

    EmptyState {
        anchors.fill: parent
        iconName: "circle-alert"
        title: qsTr("This page did not open")
        detail: qsTr("Your PC may be out of memory. Close something you are not using, then try again. Your instances and worlds are not affected.")

        Button {
            id: again
            objectName: "pageAgain"
            variant: "primary"
            iconName: "refresh-cw"
            text: qsTr("Try again")
            onClicked: trouble.againRequested()
        }
    }
}
